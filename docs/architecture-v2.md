# InkSlip v2 架构蓝图

[项目首页](../README.md) | [术语表](../GLOSSARY.md) | [ADR 索引](adr/README.md) | [开发与验证](development.md) | [实机验证](hardware-validation.md)

本文定义 v2 的模块边界、运行时不变量、资源预算与交付状态。详细决策与取舍见 [ADR 索引](adr/README.md)，构建目标以 [platformio.ini](../firmware/platformio.ini) 为准。

## 平台与模块边界

ESP8266 为基线目标。`firmware/lib/` 全量采用纯 C++17，**零动态堆分配**（含间接分配），不包含 Arduino/芯片/网络头文件与板级引脚宏；ESP32 系列通过 Capability Profile 扩展视口与特性，不为基线引入额外开销。嵌入式基于 PlatformIO + Arduino Core，主机测试与模拟器复用同一 `AppRuntime`（[ADR-0001](adr/0001-dual-track-zero-heap-core.md)、[ADR-0005](adr/0005-unified-arduino-core-hal.md)）。

| 模块 | 职责与边界 |
| --- | --- |
| [src/main.cpp](../firmware/src/main.cpp) | 依赖装配、应用注册、外设初始化与主循环；原生分支提供模拟存储/面板与脚本入口 |
| [src/boards](../firmware/src/boards/)、[src/platform](../firmware/src/platform/) | 板型能力（BoardCaps）、引脚、视口、时钟、电源、遥测与 OTA 平台钩子 |
| [src/drivers](../firmware/src/drivers/)、[src/panels](../firmware/src/panels/) | `BusManager`/HSPI/Soft-I2C/ADC 仲裁、LittleFS、多分区 MicroSD、自研 IL3820 驱动 |
| [src/net](../firmware/src/net/) | `WifiManager`（AP/STA）、`TransferServer`（核心分发 + `transfer_routes_{config,fs,media}.cpp`）与 AP 强制门户 DNS；按传书会话分配的对象须单独测堆 |
| [lib/apps](../firmware/lib/apps/) | 各 Screen 实现（`launcher_screen`、`files_screen`、`reader_{screen,render,menu}`、`clock_screen`、`weather_screen`、`transfer_screen`、`settings_screen`）、`apps_registry` 与 StandbyScreen 绘制 |
| [lib/runtime](../firmware/lib/runtime/) | `AppRuntime`（导航栈、命令队列、协作任务、WorkArena、配置与运行时状态），通过钩子请求平台副作用 |
| [lib/compositor](../firmware/lib/compositor/)、[lib/uikit](../firmware/lib/uikit/)、[lib/gfx](../firmware/lib/gfx/) | 图层合成、RefreshScheduler、通用对话框/控件、Canvas、字体渲染、二维码与 Lucide 图标 |
| [lib/reader](../firmware/lib/reader/)、[lib/vfs](../firmware/lib/vfs/) | `Document`、排版分页、`BookIdentity`/`BookRepository`/`BookState`/`PageIndex`；路径规整、挂载表、分区表、RecordStore 与 FileBrowser |
| [lib/input](../firmware/lib/input/)、[lib/services](../firmware/lib/services/) | 消抖状态机与 Keymap；ConfigStore、i18n、Auth/RequestPolicy、API 编解码、遥测、天气、ReadingRun 与电源策略 |
| [lib/core](../firmware/lib/core/) | 基础类型、状态/错误码、`CommandQueue`、`TaskRunner`、资源预算及 `IPanel`/`IVfsBackend`/`IReadStream` 接口 |

依赖严格无环：应用通过 `ScreenContext` 接收依赖并用语义 `Action` 与命令交互，核心不反向依赖平台层。

## 事件流、容量与错误模型

1. `InputDriver` 采样物理按键 -> `KeyStateMachine` 消抖分时 -> `Keymap` 映射为语义 `Action`。
2. `AppRuntime::dispatchEvent()` 先过滤过期对话结果；模态 Overlay 优先消费输入，其次处理 Home、快捷键与栈顶 Screen。
3. `processCommands()` 消费 `CommandQueue<8>`，集中执行导航、开书、配置、传书、休眠与 StorageClear；`tick()` 推进协作任务并分发时钟/空闲策略。
4. `Compositor::commit()` 轮询面板完成并按合并脏区重绘提交。网络启停延迟到嵌入式 `loop()` 顶层，避免在 Screen 回调栈内启动 Wi-Fi。

| 有界对象 | 容量与溢出策略 |
| --- | --- |
| `AppRegistry` | 最多 10 个 `AppModuleDescriptor`；空 Screen 或满载时注册失败 |
| Screen 栈 | 深度 6；满栈拒绝压入，底层不可弹出；重入已存在单例时回退至该层 |
| `CommandQueue<8>` | 满队计溢出；关键命令可淘汰最旧的可丢弃项（如 Toast/全刷），仍满则返回 `false` |
| `TaskRunner` | 2 槽、按世代取消；单次预算 4,096 单位（8 ms 提示值） |
| `OverlaySlot` | 单对象复用槽（<= 512 B），编译期校验尺寸与对齐 |

错误模型采用 4 B `core::Status` 与内联 `Result<T>`，将机器错误码与严重级别（可恢复 / 需用户干预 / 致命）和 UI 文案分离；诊断计数与最近错误驻留 RAM（[ADR-0015](adr/0015-zero-heap-error-and-fault-recovery.md)、[ADR-0016](adr/0016-cooperative-bounded-tasks.md)）。

## 生命周期与互斥 WorkArena

`AppRuntime` 在状态切换前校验目标并按需调用 `persistBeforeModeChange()`（保存失败时保留可重试状态），切换时取消旧任务、关闭浮层、递增世代并拒绝过期 `targetScreenGen` 回调（[ADR-0012](adr/0012-mode-scoped-work-arena.md)、[ADR-0014](adr/0014-screen-lifecycle-and-arena-ownership.md)）。

| 转换 | 原界面 | 目标界面 |
| --- | --- | --- |
| 压入 / 弹出 / 替换 | `onSuspend` / `onExit` / `onExit` | `onEnter` / `onResume`（重建缓存）/ `onEnter` |
| 回首页 | 栈顶逐层 `onExit`（传书先退 TransferMode） | 首页 `onResume` |
| 普通 Overlay | 保持下层 Screen 与工作区存活 | 关闭后结果交回原世代接收者 |
| TransferMode | 保存后挂起并释放工作区 | `TransferScreen` 独占工作区，退出后恢复原界面 |

`WorkArena` 由 `ReaderWorkspace`、`FilesWorkspace`（48 项）与 `TransferWorkspace`（2,048 B I/O 缓冲 + 16 项）**互斥共享**；释放前须停止借用任务并析构旧对象，再经 placement new 构造新对象，`ArenaHandle<T>` 按模式与世代防悬垂。

## 显示合成与异步面板

`Canvas` 持有单一 1-bit 帧缓冲，所有绘制基于逻辑视口 `Rect` 且无导航/持久化副作用。图层按 **L0 Screen -> L1 SystemBar（Reader 隐藏）-> L2 Overlay -> L3 Toast** 顺序在脏区裁剪下合成；同一状态与时间下局刷须与全绘逐字节一致（[ADR-0006](adr/0006-single-frame-viewport-canvas.md)、[ADR-0008](adr/0008-zero-buffer-zorder-compositor.md)、[ADR-0022](adr/0022-eink-ui-design-system-and-interaction.md)）。

`RefreshScheduler` 决策 `kPartialRect` / `kPartialFull` / `kFullClean`。自研 `PanelIl3820` 封装旋转、8 px 对齐、边框波形（`0x3C`：浅色 `0x33` / 深色 `0x30`）与双 RAM 同步：发出激活命令后立即释放 SPI，`Compositor` 通过 `pollComplete()` 异步完成第二 RAM 同步或在超时/失败时恢复待刷脏区（[ADR-0003](adr/0003-in-house-mit-panel-drivers.md)）。

## 存储、阅读与字库

### FHS VFS 与多分区边界

`MountTable` 统一内部 LittleFS（`/`）与外部 MicroSD 分区（`/mnt/mmcblk0pN`），路径规整拒绝 `..`、反斜杠、控制字符与跨分区移动，正常挂载失败不自动格式化（[ADR-0009](adr/0009-linux-fhs-vfs-layout.md)）。

| 路径 | 用途与恢复语义 |
| --- | --- |
| `/etc/config.cfg` | `ConfigStore` 逐行流式读写 + 临时文件与 `.bak` 回退 |
| `/usr/fonts/fusion12.rfnt` | 默认系统 External Font，经资源镜像或 `/api/fonts/system` 校验后原子发布 |
| `/var/state/{books,weather,memo,wifi}` | 持久记录，`RecordStore` 主/备（`.old` + `.bak`）防断电损坏；壁纸为独立裸帧 `wallpaper.bin` |
| `/var/cache/idx/` | 可重建 `PageIndex`，损坏时独立丢弃 |
| `/books/`、`/fonts/`、`/mnt/mmcblk0pN/` | 仅此三类对 `FileBrowser` 与 `/api/fs` 开放；阅读期 MicroSD 严格只读 |

MicroSD 支持 MBR 主分区、扩展/EBR 逻辑分区与 superfloppy（仅 FAT12/16/32，拒绝 GPT/exFAT），按 Linux 分区号保留空缺，最多挂载 4 分区、2 卷 LRU 缓存（上传写流固定卷），旧路径 `/mnt/sd` 已移除。

### 阅读管线与双字库链

- **文档与身份**：`BookRepository` 通过 `IDocument` 打开 `TxtDocument`（UTF-8 / UTF-16 LE/BE）；`BookIdentity` 结合文件长度与头/中/尾各最多 256 B（64 B 分块读取）采样，支持移动后按内容键复用 `BookState`（v4，字节偏移按编码边界对齐，[ADR-0017](adr/0017-book-identity-and-cache-invalidation.md)、[ADR-0021](adr/0021-book-middle-sample.md)）。
- **分页与章节**：`TextPaginator` 按排版参数生成 `PageIndex`（RAM 保留 128 页窗口，跳页按 Tick 逐页补建并支持取消）；章节扫描单片最多 512 B，上限 64 章。
- **双字库链**：界面（`uiFontPath`，`AppRuntime` 常驻 8 槽缓存）与阅读（`readingFontPath`，位于 `ReaderWorkspace`）分离，同时最多 2 个字库流；空路径均默认尝试 `/usr/fonts/fusion12.rfnt`，缺失或损坏时回退内嵌 ~14 KB `Emergency Font`（[ADR-0018](adr/0018-resource-delivery-and-offline-recovery.md)、[ADR-0024](adr/0024-ui-and-reading-font-split.md)、[ADR-0025](adr/0025-default-ui-external-font.md)）。

## 传书、配置与硬件电源

- **配置与时间**：Schema v5 由 `tools/gen_schema.py` 单源生成（[ADR-0007](adr/0007-single-source-schema-codegen.md)、[ADR-0027](adr/0027-config-naming-settings-ia.md)）。RTC、软件时钟、SNTP 与 API 全程使用 UTC，仅显示层应用时区规则；SNTP 仅在传书 STA 连通且启用时尝试一次（20 秒超时）。
- **传书会话**：`WifiHistory` 最多保存 4 个网络（[ADR-0028](adr/0028-wifi-history.md)）；AP 模式启用通配 DNS 强制门户重定向至内嵌离线 Preact Web 控制台（gzip < 60 KB，`enqueue()` 串行请求），`/api` 保持 JSON 与 PIN -> AuthToken 校验（[ADR-0026](adr/0026-ap-captive-portal.md)）。
- **总线与深睡**：ESP8266 的 HSPI、Soft-I2C 与 ADC 全经 RAII `BusGuard` 仲裁，错误退出也须归还 `kIdle`（保护共享 GPIO0/5/12/13/14）。电源状态机（`kActive` -> `kIdle` -> `kTransfer` -> `kPreparingSleep` -> `kDeepSleep`）在深睡前保存进度、停网、等刷屏完成、绘制 StandbyScreen 并使面板休眠；唤醒完全从 LittleFS 与 RTC 重建，不依赖 RAM 留存（[ADR-0019](adr/0019-power-state-machine-and-diagnostics.md)）。

## 资源预算

定义见 [resource_budget.h](../firmware/lib/core/resource_budget.h)，检查脚本为 [check_budget.py](../tools/check_budget.py)（单位：B）：

| Capability Profile | 目标 | BIN 上限 / 槽位参考 | 静态 RAM 上限 / 总量 | 单帧缓冲 |
| --- | --- | ---: | ---: | ---: |
| `kBaseline8266` | `esp8266`（296×128） | 678,900 / 1,044,464 | 53,248 / 81,920 | 4,736 |
| `kCompactEsp32` | `esp32c3`（296×128） | 1,055,130 / 1,507,328 | 114,688 / 327,680 | 4,736 |
| `kLargeEsp32` | `esp32`、`esp32s3`（400×300） | 1,055,130 / 1,507,328 | 114,688 / 327,680 | 15,000 |

- **共享与固定结构**：`WorkArena` <= 8,704 B（按最大独占成员含对齐仅计一次）、`OverlaySlot` <= 512 B、`CommandQueue<8>` <= 1,280 B；常驻 UI 字库缓存计入 `AppRuntime`。
- **ESP8266 栈与段布局**：4 KiB 栈下单个局部缓冲 <= 256 B；只读表进 `PROGMEM`，> 128 B 静态缓冲零初始化进 `.bss`（预算脚本同时检查 > 1,024 B 的 `.data` 对象）。运行期堆/最大块/栈余量须通过 `IResourceTelemetry` 实机实测（[ADR-0013](adr/0013-resource-budget-and-telemetry.md)）。

## 阶段与验收

| 阶段 | 已交付证据 | 待完成验收 |
| --- | --- | --- |
| M0 – M2.0 基础 | 目录分层、代码生成、核心运行时、生命周期、预算与故障注入全入主机测试/CI | 随改动持续回归 |
| M2.1 – M2.3 应用与硬件 | 7 个 Screen、双视口模拟器回归、ESP8266 单板基础实测 | HW-01 至 HW-09 未测项与驱动修复后复测 |
| M3 无线传书 | 30 条 API、强制门户、Wi-Fi 历史、离线字库恢复与内嵌 Web 控制台（ESP8266 OTA 禁用） | HW-10 至 HW-12 端到端实机联调与峰值测量 |
| M4 发布准备 | 四芯片目标构建与静态预算检查通过 | 两代 ESP8266 回归、24 h 稳定性（HW-13）、ESP32 具体板卡引脚适配 |

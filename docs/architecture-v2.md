# InkSlip v2 架构蓝图

[项目首页](../README.md) | [术语表](../GLOSSARY.md) | [ADR-0001 至 ADR-0027](adr/README.md) | [开发与验证](development.md) | [实机记录](hardware-validation.md)

本文描述 v2 的模块边界、运行时约束和当前实现。设计依据保存在 ADR 中，构建目标以 [platformio.ini](../firmware/platformio.ini) 为准。已选定的设计可能分阶段落地，文末列出尚待交付或验证的部分。

## 平台与依赖方向

ESP8266 是基线目标。共享逻辑使用纯 C++17，在 `firmware/lib/` 内禁止直接或间接动态堆分配、Arduino 和芯片头文件、网络库与板级引脚宏。ESP32 系列通过 Capability Profile 和板型能力扩展显示等特性，不给基线目标增加不使用的缓冲。嵌入式使用 PlatformIO + Arduino Core，模拟器复用同一 `AppRuntime`。见 [ADR-0001](adr/0001-dual-track-zero-heap-core.md) 和 [ADR-0005](adr/0005-unified-arduino-core-hal.md)。

| 位置 | 职责与边界 |
| --- | --- |
| [src/main.cpp](../firmware/src/main.cpp) | 组装依赖、注册应用、初始化外设、运行事件循环。原生分支提供模拟存储、面板和脚本入口 |
| [src/boards](../firmware/src/boards/)、[src/platform](../firmware/src/platform/) | 板型能力、引脚、显示尺寸、时钟、复位、功耗、遥测和 OTA 平台钩子 |
| [src/drivers](../firmware/src/drivers/)、[src/panels](../firmware/src/panels/) | 实现总线仲裁、采样、LittleFS、MicroSD 和 IL3820 面板协议 |
| [src/net](../firmware/src/net/) | `WifiManager` 管理 AP / STA，`TransferServer` 注册路由、处理 HTTP、上传回调与 AP 强制门户 DNS |
| [lib/apps](../firmware/lib/apps/) | 首页、文件、阅读、时钟、天气、传书、设置的 Screen 实例，以及待机画面绘制 |
| [lib/runtime](../firmware/lib/runtime/) | `AppRuntime` 负责导航、命令处理、任务、工作区、配置和运行时状态。通过钩子请求平台副作用 |
| [lib/compositor](../firmware/lib/compositor/)、[lib/uikit](../firmware/lib/uikit/)、[lib/gfx](../firmware/lib/gfx/) | 图层合成、刷新调度、控件、对话框、Canvas、字体、二维码与 Lucide 图标 |
| [lib/reader](../firmware/lib/reader/)、[lib/vfs](../firmware/lib/vfs/) | 前者负责 Document、排版、书籍身份、BookRepository、BookState 和 PageIndex。后者负责路径、挂载、流、RecordStore 与 FileBrowser |
| [lib/input](../firmware/lib/input/)、[lib/services](../firmware/lib/services/) | 输入消抖与语义映射，配置、文案、认证策略、编解码、遥测、天气、阅读计时和电源策略 |
| [lib/core](../firmware/lib/core/) | 共享类型、命令队列、任务约定、资源预算和 `IPanel`、`IVfsBackend`、`IReadStream` 等接口 |

依赖保持无环。应用通过 `ScreenContext` 接收依赖，用语义事件和命令交互。核心不反向包含平台实现。网络服务可在 `src/` 内按传书会话分配对象，其运行期堆必须单独测量。

## 一次交互如何执行

1. `InputDriver` 采样按键并探测右键引脚，`KeyStateMachine` 消抖并按时长分类，[Keymap](../firmware/lib/input/keymap.cpp) 转成 `Action`。双键对应关系见[设备指南](user-guide.md#用两颗键操作)。
2. `AppRuntime::dispatchEvent` 首先处理过期对话结果。模态 Overlay 优先消费动作，没有模态层时才处理 Home、快捷键和当前 Screen 输入。
3. `processCommands()` 消费定长命令队列，集中处理导航、开书、配置、传书、休眠和收纳清屏。`tick()` 调用模块后台钩子，推进一次协作任务，再向栈顶分发 Tick，处理新命令和空闲策略。
4. `Compositor::commit()` 检查面板完成状态，必要时按脏区重绘并提交。主循环根据电源计划调整频率和采样间隔。网络启停在嵌入式 `loop()` 顶层处理，避免在 Screen 回调栈内启动 Wi-Fi。

[应用注册表](../firmware/lib/runtime/app_registry.h)保存 `AppModuleDescriptor`，包括 ID、标题、图标、所需能力、首页可见性、借用的 Screen 指针和可选模块回调。[应用组装](../firmware/lib/apps/apps_registry.cpp)持有长期存活的具体实例。首页根据能力筛选，Reader 通过开书或续读进入。休眠策略由 `IScreen::sleepPolicy()` 提供。

### 有界容量与错误

| 对象 | 容量与处理 |
| --- | --- |
| `AppRegistry` | 最多 10 个描述符。空 Screen 或容量不足时注册失败 |
| Screen 栈 | 深度 6。满栈拒绝新增，底层不可弹出。再次进入已在栈中的单例时退回该层 |
| `CommandQueue<8>` | 满队记录溢出。关键命令可淘汰最旧的可丢弃项，如 Toast 或全刷请求。无法腾出空间时 `push()` 返回 `false`，调用者需处理失败 |
| `TaskRunner` | 2 个槽，按世代取消。每次轮转一个任务，预算 4,096 单位，8 ms 是提示值，实际耗时受介质影响 |
| `OverlaySlot` | 一次构造一个通用对话框，尺寸和对齐受编译期约束 |

`core::Status` 为 4 B，`Result<T>` 使用内联存储。[错误模型](../firmware/lib/core/status.h)将机器可读错误码与可恢复、需用户干预、致命三类严重程度分开。UI 负责选择本地化提示。诊断计数、最近错误、任务峰值和刷新统计保存在 RAM。见 [ADR-0015](adr/0015-zero-heap-error-and-fault-recovery.md)、[ADR-0016](adr/0016-cooperative-bounded-tasks.md)。

## Screen 生命周期与工作区

[AppRuntime](../firmware/lib/runtime/app_runtime.cpp) 持有栈和 [WorkArena](../firmware/lib/runtime/work_arena.h)。转换前先验证目标并按需调用 `persistBeforeModeChange()`。保存失败时保留当前可重试状态。切换接收者时取消旧任务、关闭浮层、改变世代并更新图层绑定。过期的非零 `targetScreenGen` 对话结果会被丢弃和计数。

| 操作 | 原界面 | 目标界面 |
| --- | --- | --- |
| 压入新 Screen | `onSuspend`，保留恢复所需的局部状态 | `onEnter` |
| 弹出 | `onExit` | 下层 `onResume`，重建可丢弃缓存 |
| 替换 | 栈顶 `onExit` | 新栈顶 `onEnter`，例如时钟与天气互切 |
| 回首页 | 从栈顶逐个退出，传书时先退出 TransferMode | 首页 `onResume` |
| 打开普通 Overlay | 保持当前工作区和 Screen 存活 | 关闭后将结果交给原世代接收者 |
| 进入 TransferMode | 保存后挂起，释放互斥工作区 | TransferScreen 获取工作区，返回时恢复原界面 |

`ReaderWorkspace` 包含文档、字库缓存、章节表、当前 BookState 和分页窗口。`FilesWorkspace` 容纳 48 个目录项。`TransferWorkspace` 使用 2,048 B I/O 缓冲、16 个目录项及配对、书籍查询状态。三者共享一块对齐存储，同时最多一个所有者。释放前先停止借用任务，再析构旧对象。新对象用 placement new 构造，`ArenaHandle<T>` 通过模式和世代验证，旧句柄不能访问或释放新对象。详见 [ADR-0012](adr/0012-mode-scoped-work-arena.md) 和 [ADR-0014](adr/0014-screen-lifecycle-and-arena-ownership.md)。

## 显示与面板完成

[Canvas](../firmware/lib/gfx/canvas.h) 使用单个 1-bit 帧缓冲。布局基于逻辑视口 `Rect`。界面渲染不做导航或持久化。下表按图层合成顺序排列。

| 顺序 | 图层 | 约束 |
| --- | --- | --- |
| L0 | Screen | 阅读界面自行绘制底部 ReaderStatusBar，由 `readerStatusBarEnabled` 控制显隐 |
| L1 | SystemBar | 全局状态栏，Reader 禁用该层。与阅读底栏、菜单及待机标题共用 BatteryIndicator |
| L2 | Overlay | `AppRuntime` 的 OverlaySlot 托管通用对话框，阅读菜单由 ReaderScreen 持有，通过当前工作区句柄绘制摘要。保留画面模式先提交菜单关闭后的重绘，再请求手动休眠。合成器借用当前图层 |
| L3 | Toast | 非阻塞提示，到期后标脏原区域 |

通用对话框包括 `ConfirmDialog`、`ActionSheet`、`OptionPicker`、`StepperDialog` 和 `MessageBox`。界面焦点移动和浮层消失需同时考虑旧、新边界。合成器合并脏区，在裁剪区内自底向上重绘相交图层。相同状态和时间下，局部重绘须与完整重绘逐字节一致。视觉与交互约定见 [ADR-0022](adr/0022-eink-ui-design-system-and-interaction.md)。

`RefreshScheduler` 选择 `kPartialRect`、`kPartialFull` 或 `kFullClean`。`IPanel::flush()` 成功表示接受提交。IL3820 发出激活命令后释放 SPI，面板忙时缓冲仍由本次传输占用。即使没有新增脏区，合成器也要调用 `pollComplete()` 以完成第二 RAM 同步或接收超时。提交失败或异步失败要恢复待刷区域和调度状态。[面板驱动](../firmware/src/panels/panel_il3820.cpp)负责旋转、物理窗口 8 px 对齐、边框波形（寄存器 `0x3C`，浅色 `0x33`、深色 `0x30`，待实测）和双 RAM 同步。每次提交锁定反色状态，变更极性时全刷。见 [ADR-0003](adr/0003-in-house-mit-panel-drivers.md)、[ADR-0006](adr/0006-single-frame-viewport-canvas.md)、[ADR-0008](adr/0008-zero-buffer-zorder-compositor.md)。

## 存储与阅读

### VFS 路径和写入边界

[路径定义](../firmware/lib/vfs/fhs_paths.h)与[挂载表](../firmware/lib/vfs/mount_table.cpp)统一内部 LittleFS 和外部 MicroSD 各分区。绝对路径规整时合并重复分隔符、去除 `.`，拒绝 `..`、反斜杠、控制字符和溢出。移动时检查两端并拒绝跨分区。SD 离线时禁止落到内部同名目录。正常挂载失败不自动格式化。

| 路径 | 所有者与恢复语义 |
| --- | --- |
| `/etc/config.cfg` | ConfigStore 逐行读写，使用临时文件与 `.bak`。校验失败时尝试备份，再用默认值 |
| `/usr/fonts/fusion12.rfnt` | 系统默认 External Font，经独立资源镜像或专用接口安装 |
| `/var/state/books/` | 每本书的持久 BookState。RecordStore 用主文件、替换过程中的 `.old` 和 `.bak` 提供回退 |
| `/var/state/weather.bin`、`memo.bin`、`wallpaper.bin` | 天气与 MemoSlip 使用记录存储，壁纸为独立裸帧文件 |
| `/var/state/wifi.bin` | 最多 4 个已保存 Wi-Fi 网络，双副本记录存储；当前选择的 SSID 同步到 `/etc/config.cfg` |
| `/var/cache/idx/` | 可清理和重建的 PageIndex，损坏时独立丢弃 |
| `/books/`、`/fonts/` | 内部用户书籍与字库 |
| `/mnt/mmcblk0pN/` | 外部 MicroSD 分区，阅读时只读，传书时才开放写入。FAT 替换需同时容纳新旧文件，断电恢复需检查 `.old` 和 `.part` |

FileBrowser 和通用文件接口只暴露最后两行的用户区。`/etc`、`/usr`、`/var` 对通用操作隐藏。见 [ADR-0009](adr/0009-linux-fhs-vfs-layout.md) 和 [ADR-0020](adr/0020-esp8266-flash-and-recovery.md)。

**多分区挂载**　[ADR-0009 修订](adr/0009-linux-fhs-vfs-layout.md#microsd-多分区挂载)已实现为 [partition_table.cpp](../firmware/lib/vfs/partition_table.cpp) 和 [VfsSd](../firmware/src/drivers/vfs_sd.cpp)：解析 MBR 主分区、扩展/EBR 逻辑分区和默认 superfloppy，保留 Linux 分区号空缺；仅支持 FAT12/16/32，GPT 与 exFAT 明确拒绝。最多保留前 4 个受支持分区，按起始 LBA 排序展示，最多并行缓存 2 个 FAT 卷并在访问第三卷时按 LRU 切换（上传写流固定卷且禁止淘汰）。`/mnt/sd` 旧路径失效，不设别名；`/mnt` 本身不开放通用读写。文件管理器提供目录/简易模式和容量摘要，`/api/system` 返回分区状态与容量，`/api/fs` 按挂载表逐卷授权。相关配置为 `sdEnabled`、`sdMaxFrequency` 和 `fileManagerMode`；硬件验证项 HW-05 仍待实机完成。

### 从 TXT 到 Book Page

1. `BookRepository` 打开 `TxtDocument`，检测 UTF-8 或 UTF-16 LE / BE。`IDocument` 隔离具体格式，后续格式需另行实现。读取、解码和排版均有界。
2. `BookIdentity` 结合长度与头、尾和可选中段样本。每段最多 256 B，分 64 B 读取，总采样最多 768 B。短读拒绝建立身份。文件移动后可按内容键查找，旧路径键回退仍需校验身份。未采样变更和散列碰撞可能漏检。
3. BookState 与 PageIndex 当前为 v4，文件名分别为 `c<contentKey>_<fileSize>.state` 和对应的 `.ridx`。进度按源文件字节偏移保存。恢复时对齐 UTF-8 首字节或 UTF-16 码元与代理对边界。v3 格式未迁移。见 [ADR-0017](adr/0017-book-identity-and-cache-invalidation.md) 及修订 [ADR-0021](adr/0021-book-middle-sample.md)。
4. `TextPaginator` 根据视口、方向、字号、行距、边距、标点禁则和英文换行设置排版。缓存校验书籍身份、编码、字体、布局输入、排版规则与版本、索引版本和偏移内容。当前字体标识取路径散列，同路径换字库后可手动清除索引。
5. 章节扫描每个任务片最多 512 B，最多保留 64 个章节。PageIndex 在 RAM 中保留 128 个偏移的窗口。达到章节上限后提示截断。深处续读和跳页按 Tick 补建一页，目标早于窗口时从头重建。命中目标页前保留原阅读位置，允许取消。书签和进度由 BookState 保存，清理索引不删除它们。

### 字体与资源

Emergency Font 随固件提供可打印 ASCII 和界面所需字符。界面使用 `uiFontPath`，阅读正文使用 `readingFontPath`；两者为空时均先尝试 `/usr/fonts/fusion12.rfnt`，缺卡、缺字、文件损坏或读取失败时回退 Emergency Font。界面字库由 `AppRuntime` 内常驻的 8 槽轻量流缓存持有，阅读字库仍在 `ReaderWorkspace` 中，同时最多打开两个字库流；阅读分页只使用阅读字库路径散列。完整 CJK 字库单独交付。字库来源、生成参数和大小见[字体说明](../tools/fonts/fusion-pixel/README.md)。[ADR-0018](adr/0018-resource-delivery-and-offline-recovery.md) 定义的空间预检和完整性检查能力与具体接口启用的检查需分别核对，[ADR-0024](adr/0024-ui-and-reading-font-split.md) 记录双字库与内存边界。

## 传书与配置

[Schema](../schema/) 和 [locales](../locales/) 生成 C++ 与 TypeScript 绑定，[开发指南](development.md#生成文件和契约)说明更新步骤。配置 Schema v5 统一字段与枚举命名并定义固定分组，旧配置文件由 `ConfigStore` 映射迁移，见 [ADR-0027](adr/0027-config-naming-settings-ia.md)。`ConfigStore` 负责文件持久化，`api_codecs.h` 负责 HTTP 数据转换。API 时间使用 UTC Unix 秒，内部 RTC 与软件时钟按 UTC 计算，仅显示时应用固定偏移或精简区域规则。手调 UTC 走命令队列。TransferServer 只在 STA 连通且用户启用时发起 SNTP，单次传书会话最多一次，20 秒超时，退出前停止。HTTP 与 SNTP 共用时间范围检查和 UTC 写入钩子。

AppRuntime 按 [ADR-0023](adr/0023-clock-and-resume.md) 延迟保存上次功能，启动时先进入首页再按能力和资源恢复。自动翻页只持久化间隔，运行计时与停止状态留在内存。ClockScreen 按 UTC 分钟调度全刷，离开时恢复常规刷新策略。

传书会话由 `src/net/` 管理。`WifiHistory` 保存最多 4 个网络并自动迁移旧的 `wifiSsid`/`wifiPassword`；`wifiAutoConnectEnabled` 开启时尝试当前选择，STA 超时后回退到 AP，关闭时直接启用热点。仅 AP 会话启用通配 DNS 和强制门户重定向：热点下非 `/api` 的导航与门户探测请求跳转到设备根地址，由现有 Web 控制台配对页完成 Pin 认证，API 请求保持 JSON 响应语义。六位 Pairing PIN 换取 AuthToken，退出时停止 HTTP 与 DNS 服务并清理会话。请求策略、文件路径限制、离线资源安装和当前 OTA 平台差异见 [API 指南](api.md)。管理台是自包含的 Preact 单文件应用，gzip 小于 60 KB，由 `GET /` 提供，不嵌入完整字库，不加载外部脚本或样式，设备请求经 `enqueue()` 串行发送。

## 硬件与休眠

ESP8266 的 HSPI、Soft-I2C 和 ADC 访问都通过 [BusManager 与 BusGuard](../firmware/src/drivers/bus_manager.h)。GPIO0 共享中键和面板 DC，GPIO5 共享旧版右键和 SD CS，GPIO12、13、14 在总线与传感器之间复用。错误退出也要回到 `kIdle`。板型差异和验证步骤见[硬件检查表](hardware-validation.md)。

电源状态包括 `kActive`、`kIdle`、`kTransfer`、`kPreparingSleep`、`kDeepSleep`。应用决定空闲策略，后台任务与自动翻页影响降频和休眠。[ADR-0019](adr/0019-power-state-machine-and-diagnostics.md)规定以下收尾顺序：

1. 普通休眠与 StorageClear 先保存进度，失败时中止。取消任务，挂起界面并释放工作区。
2. 平台关闭活动读取和网络，取消传输，限时等待共享按键释放及待处理刷新结束。
3. 绘制 StandbyScreen 或收纳白屏，提交全刷并等待面板休眠。成功后卸载卡、归还总线并进入深睡。
4. 普通收尾失败时退出传书、恢复可操作界面并提示重试。低电量走有界紧急路径。唤醒后重新读取 LittleFS 与 RTC，不能依赖普通 RAM 或 RTC 用户内存留存。

## 资源预算

下表为上限，单位为 B。定义见 [resource_budget.h](../firmware/lib/core/resource_budget.h)，链接检查见 [check_budget.py](../tools/check_budget.py)。每个目标均需单独验证。

| Capability Profile | 目标 | BIN 上限 / 分区参考值 | 静态 RAM 上限 / 总量 | 单帧上限 |
| --- | --- | ---: | ---: | ---: |
| `kBaseline8266` | `esp8266`，296×128 | 678,900 / 1,044,464 | 53,248 / 81,920 | 4,736 |
| `kCompactEsp32` | `esp32c3`，296×128 | 1,055,130 / 1,507,328 | 114,688 / 327,680 | 4,736 |
| `kLargeEsp32` | `esp32`、`esp32s3`，400×300 | 1,055,130 / 1,507,328 | 114,688 / 327,680 | 15,000 |

- WorkArena 上限 8,704 B，按最大同时存活集合含对齐计一次。OverlaySlot 上限 512 B，命令队列上限 1,280 B。常驻界面字库源由 `AppRuntime` 持有并计入运行时总量，不进入 WorkArena。
- ESP8266 栈为 4 KiB，单个局部缓冲上限 256 B，还要检查嵌套调用和库函数累积开销。只读表与资源通过可移植边界放入 PROGMEM。超过 128 B 的静态缓冲应零初始化放入 `.bss`，预算脚本另查 `.data` 中超过 1,024 B 的对象。
- Flash、静态 RAM、运行期堆与栈分别报告。`IResourceTelemetry` 提供分阶段采样。主机对象大小和静态余量均无法代替板上的最低空闲堆、最大连续块和栈余量。见 [ADR-0013](adr/0013-resource-budget-and-telemetry.md)。

## 阶段与验收

| 阶段 | 当前证据 | 后续验收 |
| --- | --- | --- |
| M0、M1、M2.0 基础 | 目录、生成器、核心组件、生命周期、预算与故障注入已进入主机测试或 CI | 持续运行契约、驱动和原生测试 |
| M2.1 至 M2.3 应用与硬件 | 具备七个 Screen、双视口脚本回归和 ESP8266 单板记录 | HW-01 至 HW-09 的未测项目及驱动修复后复测 |
| M3 无线传书 | 已有 HTTP 服务、认证与编解码、生成绑定、外置字库恢复路径和离线单文件 Web 管理台。ESP8266 OTA 禁用 | 管理台端到端联调、离线资源恢复、传输峰值、断线和升级验证，见 HW-10 至 HW-12 |
| M4 发布准备 | 四个嵌入式目标具备编译和预算检查 | 两代 ESP8266 板型回归、长期稳定性 HW-13、发版打包。ESP32 通用目标尚需具体板卡适配 |

执行命令和输出位置见[开发与验证](development.md)。设备结果保留构建标识与测量条件，按[实机记录](hardware-validation.md)分项判定。

# InkSlip v2 架构蓝图

> 术语规范见 [GLOSSARY.md](../GLOSSARY.md)，全部关键权衡见 [docs/adr/](./adr/)（ADR-0001 至 ADR-0019），实机硬件验证方案见 [hardware-validation.md](./hardware-validation.md)。
> 本文是 InkSlip v2 全新架构的唯一总设计蓝图，用于在动手实现前统一接口边界、内存约束、目录规范与里程碑验收标准。

---

## 1. 架构目标与核心原则

1. **双轨零堆核心（[ADR-0001](adr/0001-dual-track-zero-heap-core.md)）**：`firmware/lib/` 为纯 C++17、零动态堆分配、零芯片头文件核心，同时以 ESP8266 为一等实机目标、以 ESP32 / C3 / S3 为扩展目标，通过编译期能力档位（Capability Profile）按芯片解锁大屏与高阶格式。
2. **解除 Flash 死锁（[ADR-0002](adr/0002-external-full-cjk-font.md)、[ADR-0003](adr/0003-in-house-mit-panel-drivers.md)）**：全量 12 px 中文字库外置到 `/usr/fonts/`，固件仅内嵌约 14 KB 的 `Emergency Font`；移除 `GxEPD2` / `Adafruit_GFX`，改为自研 MIT 许可轻量 `IPanel` 驱动，整体释放约 450–500 KB 程序区并消除 GPLv3 传染。
3. **类 Linux 分层与解耦（[ADR-0008](adr/0008-zero-buffer-zorder-compositor.md)–[ADR-0010](adr/0010-evdev-input-and-app-registry.md)）**：统一 `VFS` 与精简 FHS 目录、零额外显存 4 层 `Compositor`、视口自适应 `uikit` 组件与集中 `OverlaySlot` 弹窗、`evdev` 语义 `Action` 输入管线、静态 `AppRegistry` 模块注册表。
4. **单源契约与同构验证（[ADR-0004](adr/0004-screen-stack-and-command-runtime.md)、[ADR-0007](adr/0007-single-source-schema-codegen.md)）**：单一声明式 Schema 生成 C++ 与 TypeScript 配置契约；`native_sim` 运行与真机完全一致的 `AppRuntime` 并覆盖双分辨率视口。
5. **不承担 v0.1 兼容性包袱**：配置格式、存储路径与 REST API 全部一次性理顺，仅精准迁入 v0.1 已实机验证的硬件时序常量（GPIO5 防短地仲裁、BL8025T/SHT30 寄存器、SD 阶梯降频、IL3820 `0x3C=0x33`）与底层纯算法测试集。

---

## 2. 总体分层与依赖方向

```text
+-----------------------------------------------------------------------+
|  应用层 firmware/lib/apps/                                            |
|    launcher / reader / files / clock / weather / transfer / settings  |
+-----------------------------------------------------------------------+
|  运行时与界面框架                                                      |
|    runtime/ (AppRuntime, ScreenStack, AppRegistry, WorkArena)         |
|    uikit/   (ListView, TileGrid, ProgressBar, QrCard, 5 类 Dialog)     |
|    compositor/ (4-Layer Z-Order, DamageRect, OverlaySlot, Scheduler)  |
+-----------------------------------------------------------------------+
|  领域子系统                                                            |
|    reader/   (IDocument, TxtDocument, Paginator, PageIndex, BookState)|
|    vfs/      (MountTable, FHS Paths, FileBrowser, BookRepository)     |
|    services/ (Schema Config, Telemetry, Lunar, Weather, MemoSlip)     |
|    gfx/      (Viewport Canvas, FontRenderer, Emergency/RFNT, QR/Icons)|
|    input/    (KeyStateMachine, Board Keymap -> Semantic Action)       |
+-----------------------------------------------------------------------+
|  纯抽象核心 firmware/lib/core/                                         |
|    IPanel, IVfs, IRecordStore, IClock, ISensor, Event, CommandQueue   |
+-----------------------------------+-----------------------------------+
|  硬件适配 firmware/src/           |  网络传书 firmware/src/net/        |
|    platform/ (Arduino+IDF薄HAL)   |    wifi_manager / auth / router   |
|    boards/   (类DeviceTree描述)   |    handlers/{system,config,fs,    |
|    panels/   (自研MIT屏驱)        |      books,fonts,standby,ota}     |
|    drivers/  (BusGuard/传感器/FS) |                                   |
+-----------------------------------+-----------------------------------+
```

**依赖铁律**：依赖严格自上而下无环；`firmware/lib/` 内禁止出现 `<Arduino.h>`、`ESP8266*`、`WiFi*`、`WebServer*` 或任何板级引脚宏。

---

## 3. 仓库与目录结构

```text
InkSlip/
├── GLOSSARY.md                     # 领域术语表
├── docs/
│   ├── architecture-v2.md          # 本文（总架构蓝图）
│   ├── hardware-validation.md      # 实机硬件验证步骤与观测记录表
│   └── adr/                        # 0001–0019 架构决策记录
├── schema/
│   ├── config.json                 # 单源配置 Schema（类型、默认值、范围、枚举、访问级别）
│   └── api.json                    # REST API v2 路由与契约清单（供校验与前端 Mock 使用）
├── locales/                        # 界面多语言文案（沿用 gen_i18n.py 生成流）
├── tools/
│   ├── gen_schema.py               # 从 schema/ 生成 C++ Config 与 TS 类型/校验
│   ├── gen_builtin_fonts.py        # 生成 ~14 KB 应急字库 + 预置 12 px 全量 .rfnt
│   ├── gen_rfnt.py / gen_i18n.py   # 外置字库与本地化生成工具
│   ├── sim_server.py / check_sim.py# 双分辨率交互模拟器与黄金帧回归
│   ├── check_budget.py             # Flash / 静态 RAM / .bss 回归检查门禁
│   └── check_web.mjs               # 单文件 SPA 体积、零外链与 Schema 契约门禁
├── firmware/
│   ├── platformio.ini              # esp8266 / esp32 / esp32c3 / esp32s3 / native_test / native_sim
│   ├── lib/
│   │   ├── core/
│   │   ├── vfs/
│   │   ├── gfx/
│   │   ├── compositor/
│   │   ├── uikit/
│   │   ├── input/
│   │   ├── reader/
│   │   ├── services/
│   │   ├── runtime/
│   │   └── apps/
│   ├── src/
│   │   ├── platform/               # platform_hal.h + esp8266 / esp32 / arduino_common
│   │   ├── boards/                 # board_esp8266_gdem029a01.h / esp32*_generic.h / native_sim_*.h
│   │   ├── panels/                 # panel_il3820.cpp（首期，后续按 IC 一文件扩展）
│   │   ├── drivers/                # bus_manager (+ RAII BusGuard), sensor_driver, vfs_littlefs, vfs_sd
│   │   ├── net/                    # wifi_manager, auth_service, http_server, handlers/*
│   │   └── main.cpp                # 极薄组装入口（< 150 行）
│   └── test/                       # Unity 单元测试（按模块分套件）
└── web/                            # 离线单文件 Preact + TypeScript + Vite SPA（< 50 KB gzip）
```

---

## 4. 核心子系统设计边界

### 4.1 统一运行时（`runtime/`）、生命周期与 `AppRegistry`
- **`AppRuntime`**：持有 `ScreenStack`（定长深度 6）、`Compositor`、`CommandQueue`（定长环形队列，满队时关键命令淘汰可丢弃提示命令）、`TaskRunner`（定长 2 槽位协作分片任务调度器）、`AppState`（只读快照）与 `WorkArena`。主循环固定为：
  1. 采样硬件/网络事件 → 翻译为 `Event`（`ActionEvent` / `TickEvent` / `DialogResultEvent` / `NetEvent`）
  2. 分发给当前最顶层活跃接收者（`Overlay` 优先于 `Screen`；过期 `targetScreenGen` 事件自动丢弃）
  3. 消费 `CommandQueue` 执行状态变更（切屏、替换、弹 Dialog、开书、改配置、进出 `TransferMode`、休眠、`StorageClear`）
  4. 在 `tick()` 中推进单步有界协作任务（[ADR-0016](adr/0016-cooperative-bounded-tasks.md)）
  5. 调用 `Compositor::commit()` 完成脏区重绘与原子刷屏（面板忙时让出、刷屏失败保留脏区）
  6. 依据 `PowerState`（`Active` / `Idle` / `Transfer` / `PreparingSleep` / `DeepSleep`）与 `IAppModule` 休眠策略调节 CPU 频点或进入深睡（[ADR-0019](adr/0019-power-state-machine-and-diagnostics.md)）
- **四阶段页面生命周期与所有权（[ADR-0014](adr/0014-screen-lifecycle-and-arena-ownership.md)）**：`IScreen` 明确区分 `onEnter`、`onSuspend`、`onResume`、`onExit` 及 `persistBeforeModeChange`；打开普通 `Overlay` 不挂起底层 `Screen`、不释放 `WorkArena`；进入 `TransferMode` 或常规休眠前强制落盘阅读状态，落盘失败中止切换并保留可恢复状态。常规休眠或 StorageClear 在外设收尾失败时恢复界面并提示重试，低电量采用有界紧急休眠。
- **`IAppModule` 静态注册表**：每个顶层应用声明 `{id, title, icon24Pgm, requiredCaps, showInLauncher, screen, onActivate, onDeactivate, onBackgroundTick}`。`LauncherScreen` 动态遍历已注册且满足当前板型能力的模块生成网格；新增功能无需修改主循环或首页代码。
- **`WorkArena` 互斥工作区（[ADR-0012](adr/0012-mode-scoped-work-arena.md)、[ADR-0014](adr/0014-screen-lifecycle-and-arena-ownership.md)）**：阅读缓存（章节表 + 外置字库 LRU）、文件浏览目录项表与传书流式读写缓冲按模式互斥激活，通过带世代号 `ArenaHandle<T>` 访问，切出前显式析构旧对象并递增世代，阻断野指针与越权释放。
- **核心零堆错误处理（[ADR-0015](adr/0015-zero-heap-error-and-fault-recovery.md)）**：`core::Status`（4 B）与 `core::Result<T>` 覆盖 11 类错误码与三类严重度，与界面本地化文案严格解耦，不依赖 C++ 异常。

### 4.2 零额外显存 4 层合成器（`compositor/`）与 `uikit/`
- **唯一帧缓冲**：`Canvas` 大小由板型编译期常量 `board::kDisplayWidth` × `board::kDisplayHeight` 决定（[ADR-0006](adr/0006-single-frame-viewport-canvas.md)），不分配离屏 Surface。
- **4 层 Z-Order**：
  - `L0 Screen`：主业务界面
  - `L1 SystemBar`：统一托管的全局状态栏（可由阅读页配置隐藏）
  - `L2 Overlay`：由 `Compositor` 集中持有的单个静态 `OverlaySlot`（大小等于最大单个 Dialog，约 300–500 B）
  - `L3 Toast`：非阻塞短提示条，到期自动隐藏并标脏下方区域
- **Damage Tracking + Atomic Commit**：图层通过 `invalidate(Rect)` 上报脏区；`Compositor` 合并脏区矩形并设置裁剪区（Clip Rect），自底向上仅重绘相交图层，再由 `RefreshScheduler` 决定 `kPartialRect` / `kPartialFull` / `kFullClean` 并一次性提交 `IPanel::flush()`。关闭 `Overlay`/`Toast` 时自动以原占用矩形作为脏区重绘下层 `Screen`。
- **预封装 `uikit/`**：
  - **基础组件**：`ListView`（自动滚动条 + 焦点切换仅标脏旧/新两行）、`TileGrid`（按视口宽高动态排布行列）、`ProgressBar`（4×4 Bayer 半色调底纹）、`QrCard`、`KeyHintBar`、`TextBlock`。
  - **5 类标准 Dialog**：`ConfirmDialog`、`ActionSheet`、`OptionPicker`、`StepperDialog`、`MessageBox`，关闭后投递带 `requestId` 的 `DialogResultEvent`。

### 4.3 自研 MIT 轻量面板驱动（`panels/`）
- `core::IPanel` 提供极简接口：`init()`、`flush(fb, w, h, orientation, mode, dirty)`、`setInverted(bool)`、`powerOff()`、`hibernate()`。
- 物理坐标旋转（如 180° 竖屏 / 270° 横屏）、8 px 对齐映射、边框波形命令（IL3820 `0x3C=0x33`）与控制器双 RAM 同步全部封装在具体 `panel_*.cpp` 内，彻底移出 `core/`。
- 所有 SPI 传输必须在 `BusGuard(bus, BusMode::kSpiEpd)` 作用域内执行。

### 4.4 类 `evdev` 语义输入管线（`input/`）
- 底层 `InputDriver` 负责 25 ms 消抖、三段时长判定与 V2.3x/V2.41+ 右键引脚自动探测，产生硬件 `RawKeyEvent`。
- 板级 `Keymap` 将硬件事件翻译为语义 `Action`：`kPrev`、`kNext`、`kConfirm`、`kBack`、`kHome`、`kQuick`（并为未来板型预留 `kPagePrev`、`kPageNext`、`kTap`）。所有 `Screen` 与 `uikit` 组件仅依赖 `Action`。

### 4.5 类 Linux 虚拟文件系统（`vfs/`）与 FHS 目录规范
内部 LittleFS 挂载在 `/`，外部 MicroSD 挂载在 `/mnt/sd`（阅读期间严格只读）：

| 路径 | 用途 | 读写与暴露策略 |
|---|---|---|
| `/etc/config.cfg`（+ `.bak`） | 系统与设备配置 | 仅 `ConfigStore` / `/api/config` 读写；对常规文件浏览隐藏 |
| `/usr/fonts/` | 系统预置默认 12 px 外置全量字库 | 随资源镜像交付或网页一键补全；只读语义，对常规 `/api/fs` 隐藏 |
| `/var/state/` | 持久状态（`books/<hash>.state`、`weather.bin`、`memo.bin`、`wallpaper.bin`） | 双副本 `RecordStore` 原子替换；对常规 `/api/fs` 隐藏 |
| `/var/cache/` | 可安全删除重建缓存（`idx/<hash>.ridx`） | 可经设置或 `/api/system/cache/clear` 一键清空 |
| `/books/` | 内部闪存用户书籍 | 用户可读可写；`FileBrowser` 与 `/api/fs` 可见 |
| `/fonts/` | 内部闪存用户自定义 `.rfnt` 字库 | 用户可读可写；`FileBrowser` 与 `/api/fs` 可见 |
| `/mnt/sd/` | 外部 MicroSD 挂载点（`/mnt/sd/books/`、`/mnt/sd/fonts/` 等） | 阅读期只读；`TransferMode` 允许 `/api/fs` 管理，上传先写临时文件，校验后替换并保留回滚路径 |

ESP8266 使用标准 4m2m 映射。正常挂载失败时保留文件系统，禁用自动格式化。SD 缺席时保留挂载路径，禁止回落到内部存储。当前提供串口安装与整片恢复，见[部署指南](deployment.md)。下列 Web 路径为 M3 设计。

**资源交付与离线恢复（[ADR-0018](adr/0018-resource-delivery-and-offline-recovery.md)）**：支持（1）固件 + 独立 LittleFS 资源镜像完整安装包、（2）Web 管理台离线上传 `.rfnt` 恢复（`POST /api/fonts/system`，经 `ResourcePackageValidator` 预检空间、流式校验魔数/版本/边界/CRC 后原子激活）、（3）可选浏览器侧联网获取后上传（SPA 自身零外链、不内嵌完整中文字库）。空机状态下固件内嵌的 ~8.2 KB `Emergency Font` 保证开机菜单、错误提示、配对码与恢复流程完全可读。

### 4.6 文档与阅读管线（`reader/`）
- `IDocument` 隔离具体格式（首期实现 `TxtDocument`，保留 256 B 滑窗 UTF-8 / UTF-16 LE/BE 流式解码与跨界代理对安全；未来 ESP32 Profile 可平滑扩展 `EpubDocument` / `MdDocument`）。
- `Paginator` 按当前视口尺寸、字号、页边距、方向、标点避头尾与英文整词换行排版；章节扫描通过 `TaskRunner` 分片协作执行，不再阻塞主循环。
- `BookRepository` 按长度和头、中、尾采样校验书籍身份，最多读取 768 B。采样外变化和散列碰撞仍可漏检。恢复前对齐 UTF-8/UTF-16 边界，`PageIndex` 校验布局和偏移内容，损坏时独立于 `BookState` 丢弃。见 [ADR-0021](adr/0021-book-middle-sample.md)。
- 切换、返回、回首页和睡眠前先保存进度。失败时保留当前工作区和待保存内容，允许重试。章节扫描每步最多 512 B，恢复深处进度时按页补建索引。

---

## 5. 单源 Schema 与 REST API v2

### 5.1 单源配置 Schema（`schema/config.json`）
- 统一配置字段命名与极性（彻底消除 `showStatusBar` vs `hideStatusBar` 等历史分裂），由 `tools/gen_schema.py` 在构建前自动生成：
  - C++：`Config` 结构体、只读 `PROGMEM` 字段元数据表、流式逐行读写/校验器；
  - TypeScript：`Config` 接口、默认值、校验范围与表单选项，供 `web/` 与 Mock Server 共用。

### 5.2 正交 REST API v2（~14 个资源端点）
- **安全约定**：进入 `TransferMode` 生成 6 位 `Pairing PIN`，经 `POST /api/auth` 换取 `X-Reader-Token`（失败指数退避）；所有非 GET 请求必须带 `X-Reader: 1`；响应带 `Cache-Control: no-store`；前端 `api.ts` 继续经单连接串行队列 `enqueue()` 发起请求。
- **端点清单**：
  - 鉴权：`POST /api/auth`
  - 系统：`GET /api/system`、`POST /api/system/time`、`POST /api/system/action`、`POST /api/system/cache/clear`、`GET /api/system/screen`
  - 配置：`GET /api/config`、`PATCH /api/config`、`POST /api/config/reset`
  - 统一 VFS 文件（限定用户区 `/books`、`/fonts`、`/mnt/sd`）：`GET /api/fs?path=...`、`GET /api/fs/file?path=...`、`POST /api/fs/upload?path=...`、`POST /api/fs/mkdir`、`POST /api/fs/move`、`DELETE /api/fs?path=...&soft=1`
  - 书籍状态与字库：`GET /api/books/state?path=...`、`DELETE /api/books/state?path=...`、`GET /api/fonts`、`PUT /api/fonts/active`
  - 待机/天气/配网/OTA：`PUT /api/weather`、`GET/PUT /api/standby/memo`、`PUT/DELETE /api/standby/wallpaper`、`GET /api/wifi/scan`、`POST /api/ota`
- **固件端拆分**：`src/net/` 按职责拆为 `wifi_manager`、`auth_service`、`http_router`（共享单份 `ChunkedJsonWriter` 与 `MemberCallback`）以及 6 个独立子域 Handler，消除 2,360 行巨型类。

---

## 6. 嵌入式资源预算与安全铁律（[ADR-0013](adr/0013-resource-budget-and-telemetry.md)）

### 6.1 按 Capability Profile 分层预算

| Capability Profile | 目标板型 | Flash 上限 | 静态 RAM 上限 | 单帧缓冲 | `WorkArena`（互斥单次计量） | `OverlaySlot` | `CommandQueue<8>` | 单局部栈缓冲 |
|---|---|---|---|---|---|---|---|---|
| `kBaseline8266` | ESP8266 2.9" (296×128) | <= 65%（678,900 / 1,044,464 B） | <= 65%（53,248 / 81,920 B） | 4,736 B | <= 8,704 B | <= 512 B | <= 1,280 B | <= 256 B（4 KB 栈） |
| `kCompactEsp32` | ESP32-C3 2.9" (296×128) | <= 70%（1,055,130 / 1,507,328 B） | <= 35%（114,688 / 327,680 B） | 4,736 B | <= 8,704 B | <= 512 B | <= 1,280 B | <= 256 B |
| `kLargeEsp32` | ESP32 / S3 4.2" (400×300) | <= 70%（1,055,130 / 1,507,328 B） | <= 35%（114,688 / 327,680 B） | 15,000 B | <= 8,704 B | <= 512 B | <= 1,280 B | <= 256 B |

> 注：`WorkArena` 内部互斥共享 `ReaderWorkspace`（含 `StreamRfntFont` LRU、`PageIndex`、`ChapterScanner`、`TxtDocument`）、`FilesWorkspace` 与 `TransferWorkspace`，总静态 RAM 仅按三者最大值计入一次；运行期各阶段（`Boot` / `Idle` / `Reading` / `Files` / `Transfer` / `Ota`）真实堆与栈余量经 `core::IResourceTelemetry` 采集，启动、空闲及阅读的实测水位见[硬件记录](hardware-validation.md)，传输和 OTA 仍待标定。

### 6.2 工程安全铁律

| 约束维度 | 硬性指标 / 规则 |
|---|---|
| **ESP8266 栈安全** | 4 KB 系统栈上禁止分配 > 256 B 的局部数组；`ConfigStore`、资源校验与解码必须流式执行 |
| **`.bss` 零 Flash 浪费** | 所有 > 128 B 的静态缓冲与运行时对象（含 `gRuntime`、`gFb`）必须零初始化落入 `.bss`，CI `check_budget.py` 强制禁止 ESP8266 `.data` 出现 > 1,024 B 对象 |
| **共享总线安全** | 所有 SPI / Soft-I2C / ADC 访问必须通过 RAII `BusGuard` 获取并在作用域结束自动释放回 `kIdle` |
| **Web SPA 体积** | 单文件离线 gzip < 60 KB（目标维持 ~45–50 KB），零外链，图标严格仅用 `lucide-preact`，不内嵌完整中文字库 |

---

## 7. 验证与四层 CI 门禁

1. **`native_test`**：覆盖 `core`（`Status`/`Result`、队列溢出保护、协作任务）、`vfs`（挂载与系统目录隔离）、`compositor`（4 层裁剪、局部与全屏逐字节等价、刷屏失败脏区恢复）、`uikit`（`OverlaySlot` 与焦点行局刷）、`input`（`Keymap` 映射）、`reader`（三段采样与偏移校验、UTF-8/16 边界对齐、9 因子分页失效）、`services`（流式 `ConfigStore`、资源校验、功耗状态机）、`runtime`（完整生命周期往返、世代校验、深睡唤醒恢复）以及 11 类故障注入测试。
2. **双分辨率同构 `native_sim`**：运行真实 `AppRuntime`，同时校验 `296×128`（2.9"）与 `400×300`（4.2"）两套虚拟板型的交互回归、黄金帧与脏矩形正确性。
3. **Schema & Web 门禁**：`gen_schema.py --check`、`npm run typecheck`、`npm test`、`npm run build:fw`、`node tools/check_web.mjs`（M3 激活 Web 检查）。
4. **多芯片构建与预算门禁**：`pio run -e esp8266` / `esp32` / `esp32c3` / `esp32s3` 后统一执行 `tools/check_budget.py <env> --check` 校验 Flash、静态 RAM 与 `.bss` 放置回归。

---

## 8. 分阶段落地路线图（`v2` 分支）

| 阶段 | 核心交付内容 | 软件验证状态 | 实机验证状态 |
|---|---|---|---|
| **M0 — 归档与地基** | `v0.1` 归档、目录骨架、单源 `schema/` 与 `gen_schema.py`、~8.2 KB 应急字库管线、基础 CI | 已完成 | N/A |
| **M1 — 内核与图形基础** | `core/`、`vfs/`、`gfx/`、`compositor/`、`uikit/`、`input/`、`services/` | 已完成 | N/A |
| **M2.0 — 架构加固基座** | 架构修订（ADR-0013–0019）、资源预算与 `.bss` 门禁、四阶段生命周期与 `WorkArena` 世代所有权、零堆错误处理与 11 类故障注入 | 已完成 | N/A |
| **M2.1 — 最小可运行实机闭环** | 最小可运行 `AppRuntime`、自研 MIT `PanelIl3820` 驱动、RAII `BusGuard`、平台遥测与诊断 | 编译与单测完成 | 单板部分验证，见 HW-01–HW-04 |
| **M2.2 — 阅读、存储与休眠闭环** | `Launcher`、`Reader`、`VFS`、外置字库校验、三段采样书籍身份与 9 因子索引、协作式分片任务、电源状态机与深睡恢复 | 单测与模拟完成 | 内部阅读通过，SD 与深睡仍待验证，见 HW-05–HW-09 |
| **M2.3 — 全应用模块与双分辨率回归** | `Files`、`Clock`、`Weather`、`Settings`、`Transfer` 入口、剩余 `uikit` 组件、296×128 & 400×300 同构模拟器回归 | 单测与双分辨率模拟完成 | 穿插验证 |
| **M3 — 无线传书、Web 管理台与 OTA** | `src/net/` 拆分实现全部 REST API v2、`web/` 离线单文件 Preact SPA（< 60 KB gzip）、离线字库恢复、OTA、传书堆峰值验证、v2 i18n 文案接入 | 契约已定，待实现 | `PENDING HARDWARE VALIDATION`（HW-10–HW-12） |
| **M4 — 完整实机回归与发版准备** | V2.3x / V2.41+ 完整实机回归、ESP32 / C3 / S3 多平台门禁、24h 稳定性测试与发版打包 | 待启动 | `PENDING HARDWARE VALIDATION`（HW-13） |

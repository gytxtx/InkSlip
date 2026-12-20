# InkSlip 固件说明

> 返回项目主页：[README.md](../README.md) | 多平台移植指南：[PORTING.md](PORTING.md)

面向多硬件平台的现代化 C++17 模块化开源墨水屏阅读器固件（当前版本 `v0.1.0-alpha.1`）。现阶段以 2.9 寸 GDEM029A01（IL3820 / SSD1608，原生 128x296，逻辑横屏 296x128）ESP8266 墨水屏阅读器（兼容[「甘草酸不酸」2.9 寸阅读器](https://oshwhub.com/jie326513988/SDka-mo-shui-ping-yue-du-qi)）为主要硬件验证平台，同时提供面向 ESP32 / ESP32-C3 / ESP32-S3 的轻量级平台 HAL 与编译基线。核心业务与 UI 零平台依赖，支持在 PC 原生运行模拟器（`native_sim`）与 Unity 单元测试（`native_test`）。

## 目录结构

| 路径 | 职责 |
|---|---|
| [platformio.ini](platformio.ini) | PlatformIO 多平台公共配置与独立环境（`esp8266`、`esp32`、`esp32c3`、`esp32s3`、`native_test`、`native_sim`） |
| [PORTING.md](PORTING.md) | 多硬件平台分层架构、验证矩阵与新开发板/墨水屏适配指南 |
| [partitions/default_4mb_ota_littlefs.csv](partitions/default_4mb_ota_littlefs.csv) | ESP32 系列 4 MB Flash 双 OTA + LittleFS 分区表 |
| [src/board_config.h](src/board_config.h) | 板型配置兼容转发头（指向 `src/boards/board_select.h`） |
| `src/boards/` | 独立于芯片的硬件板型配置（`board_esp8266_gdem029a01.h`、`board_esp32_generic.h`、`board_esp32c3_generic.h`、`board_esp32s3_generic.h`、`board_native_sim.h`） |
| `src/platform/` | 芯片平台 HAL（`platform_hal.h`、`platform_esp8266.cpp`、`platform_esp32.cpp`）：看门狗、系统信息、深睡唤醒、SPI/I2C/ADC、LittleFS/SD、Wi-Fi、SNTP、OTA 与跨平台目录迭代 |
| [src/main.cpp](src/main.cpp) | 嵌入式主入口（零芯片条件编译）与 PC `native_sim` 入口 |
| `src/drivers/` | 零芯片 `#ifdef` 的硬件驱动：`bus_manager`（总线仲裁）、`epd_driver`（墨水屏）、`input_driver`（按键采样与开机快捷）、`fs_storage`（LittleFS / SD）、`sd_library`（书库扫描）、`sensor_driver`（RTC / SHT30 / ADC）、`web_service` 与 `web_ui_html.h`（按需 Wi-Fi Web SPA） |
| `lib/hal_if/` | 零平台依赖纯虚接口（`IDisplay`、`IBookLibrary`、`IReadStream`、`IIndexStore`）、统一 Flash 只读表封装（[progmem.h](lib/hal_if/progmem.h)）、芯片/外设/OTA 校验类型（[platform_types.h](lib/hal_if/platform_types.h)）与版本常量（[app_info.h](lib/hal_if/app_info.h)） |
| `lib/gfx/` | 4,736 B 单色 `Canvas`（含 8 px 对齐脏矩形）、UTF-8 解码器、多级回退渲染器（`FontRenderer`）、`.rfnt` 流式点阵字库（36 槽 LRU 缓存）、QR 码生成器（`qr_code`）、构建期生成的 Fusion Pixel 12 px 字库（`PROGMEM`，26,753 个字形），由界面和正文共用 |
| `lib/input/` | 非阻塞三段式按键状态机（`InputStateMachine`）与右键无感自动识别器（`RightKeyAutoDetector`） |
| `lib/reader/` | 流式 UTF-8 分页排版（变宽测量、标点避头尾、英文整词换行）、`.ridx` 二进制索引（含存储写满回退）、章节扫描、双副本书签与单书进度（`BookmarkStore v2`）及统一会话（`ReadingSession`） |
| `lib/refresh/` | 局刷/全刷策略调度、连按翻页合并与全刷/局刷统计（`RefreshScheduler`） |
| `lib/services/` | UTC 时钟与传感器解码（`telemetry`）、离线农历/传统节日（`lunar_calendar`，2020-2099 `PROGMEM`）、室外天气缓存与室内极值（`weather_cache`）、阅读时长统计（`reading_stats`）、自动翻页（`auto_turn`）、字库候选解析（`font_resolver`）、安全上传状态机（`book_upload`）、传书会话（`transfer_session`）与双副本文本配置存储（LittleFS `/config/reader.cfg`） |
| `lib/ui/` | 按职责拆分的 `AppController`（主调度、`library_page`、`reader_navigation`、`settings_pages`）、防溢出固定深度路由栈 `NavigationRouter`、分模式休眠策略 `power_policy`、直角组件 `widgets`、中英双语 `i18n`、首页 24x24 与阅读菜单 20x20 [Lucide 图标](lib/ui/LUCIDE-LICENSE.txt) |
| `test/` | `test_core`（25 项）、`test_hal`（4 项）、`test_reader`（14 项）、`test_telemetry`（9 项），共 52 项 PC 原生 Unity 单元测试 |

## 硬件自动识别与总线安全

- **右键引脚无感自动识别（单固件通吃新旧 PCB）**：
  - 支持 V2.41+（右键 `GPIO3`）与 V2.3x（右键与 `SD_CS` 共用 `GPIO5`），`ReaderConfig::rightKeyPin` 默认为 `0`（自动）。
  - 串口以 `SERIAL_TX_ONLY` 启动释放 `GPIO3`；在 `自动(0)` 或 `GPIO5(5)` 模式下，`BusManager` 在 SD 空闲态将 `GPIO5` 维持 `INPUT_PULLUP`（仅 `kSpiSd` 事务期间临时切为 `OUTPUT`），避免旧板按右键短地。
  - 开机按住右键或运行中首次稳定按下右键（>= 25 ms 消抖，过滤串口 RX 瞬态干扰且透传不丢点击），自动锁定实际引脚并写入 `/config/reader.cfg`；机内设置页「右键检测」与 Web 设置页均支持手动切换或重置为自动。
- **外置传感器自动探测**：
  - RTC 使用地址 `0x32`。开机只读探测，SNTP 或网页校时才写入。支持 BL8025T 和 RX-8025T 的寄存器布局，未验证 RX-8025SA/NB。
  - SHT3x 优先在 `0x44` 使用高重复性命令 `0x2400`，同时兼容 `0x45`。两个数据字都通过 CRC-8 后才显示。失败后重新上电，降速尝试 `0x2C10`，仍失败则显示占位符。
- **SD 卡容错**：
  - 阶梯降频挂载（`4 MHz -> 1 MHz -> 400 kHz`），对 <= 2 GB SDSC 卡发送 `CMD16` 强制 512 B 块长，读失败自动补 80 空闲时钟重试。

## 核心功能与交互

- **三段式按键（非阻塞 25 ms 消抖，全界面统一双向导航）**：
  - 中键：短按（`< 0.5 s`）上一项 / 上一页；长按（`0.5-2 s`）返回上一级 / 关闭菜单 / 进书库；长按 2 秒全局返回模式选择页（无需复位）。
  - 右键：短按（`< 0.5 s`）下一项 / 下一页；长按（`0.5-2 s`）确认进入 / 调出阅读菜单；长按 2 秒执行可配快捷动作（快速休眠 / 启动传书 / 强制全刷）。
- **首页与全盘文件管理器**：
  - 首页保留 5 宫格模式瓷砖（`文件` / `时钟` / `天气` / `传书` / `设置`），并在下方提供独立「上次阅读: `<书名>` `<进度>%`」快捷续读入口。
  - 「文件」进入全盘文件管理器，支持 SD 卡与内置闪存（LittleFS）根目录及多级子目录浏览（单目录最多 48 项、支持 64 B UTF-8 文件名，目录优先按名排序），长按右键打开 `.txt` 阅读或直接热切换 `.rfnt` 字库。含 `.txt` 的目录末尾提供显式「删除文件」入口，带默认选中取消的二次确认，采用可恢复的 `.txt.del` 改名（保留原书签和进度，可在设备端或 Web 端恢复），禁止删除正在阅读的书籍。
- **阅读持久化、跳转与后台任务**：
  - 每本书按 `(介质 + 路径)` FNV-1a 哈希映射到 LittleFS `/idx/<hash>.ridx`（二进制页索引，含字体身份哈希，写入失败安全回滚并在闪存满时自动退回受限内存滑窗）与 `/idx/<hash>.rbmk`（`v2` 双副本校验记录，保存单书独立进度和最多 16 个书签，兼容读取 `v1`），保持 SD 卡阅读期全程只读。
  - 开机按 `(介质 + 完整路径)` 精准续读，绝不因拔卡覆盖上次书籍身份；翻页接入连按合并（150 ms 静默 / 400 ms 上限），进度每 5 页或最迟 60 秒落盘，切书、跳转、添加书签与休眠前强制落盘。
  - 阅读菜单支持目录跳转、按 5% 步进跳转、前后章节跳转、书签跳转与返回跳转前位置；阅读排版子页内置自动翻页（关 / 15 / 30 / 45 / 60 秒，菜单自动暂停、30 分钟连续保护上限、书末停止，低电保护始终优先）。
  - `loop()` 空闲期协同推进后台页索引与全书章节扫描，同时记录本次活跃阅读时长（连续 3 分钟无操作自动暂停计时）。
- **墨水屏、时钟天气与功耗保护**：
  - `EpdDriver` 初始化发送 A01 / IL3820 边界消黑边指令（`0x3C = 0x33`），局刷后显式同步双 RAM 并 `powerOff()`；刷新调度器统计累计全刷/局刷次数，时钟周期更新不消耗阅读全刷计数，改为每 30 分钟独立全刷清残影。
  - `setup()` 早期启用 8 s 软件看门狗；启动采样前检测并记住右键开机快捷状态，若共享引脚 GPIO5 被占用则等待释放后再验压（超时 10 s 进入深睡保护）。运行中每 3 秒采集一组电压，连续三组有效值取平均后更新电量并检查低电压；进入休眠或低电保护前先落盘进度与配置，阅读模式休眠卡展示书名、进度与本次阅读时长，落盘失败则明确提示。
  - 自动休眠按页面分策略执行：阅读按配置时长，书库封顶 5 分钟，设置/菜单封顶 3 分钟，时钟/天气不因空闲休眠，传书模式由认证 HTTP 活动驱动 10 分钟空闲自动退出。
  - 时钟页面采用自绘 24x46 px 大号 7 段数字、离线农历/传统节日（2020-2099）及分区室内/室外信息；天气页展示同步缓存的室外实况、3 日预报及当日室内温湿度极值。
- **17 项机内设置 + 8 项阅读排版**：
  - 支持中英双语、横竖屏、字号（12-24 px）、4 套排版预设、全刷间隔、状态栏显隐、标点避头尾、英文整词换行、自动翻页、自动休眠、右键 2 秒动作、开机默认页、RTC 芯片、时区、右键检测、手动全刷、设备信息（显示 `InkSlip v0.1.0-alpha.1`、电量、SD 状态、堆内存与全/局刷统计）及二次确认恢复默认。
- **按需 Wi-Fi Web 管理（PROGMEM 零外置依赖 SPA）**：
  - 仅在进入「传书」模式时唤醒 Wi-Fi（非阻塞连接已保存 STA 8 秒并自动 SNTP 校时，失败回退带随机密码的 WPA2 热点 `InkSlip`，屏幕提供二维码扫码入网与访问网页），路由仅注册一次避免堆泄漏，退出立即彻底关闭射频。
  - 每次开启传书生成独立 6 位数字 PIN 码，经 `POST /api/auth` 换取会话令牌 `X-Reader-Token`，配合 `X-Reader` 请求头与 `Cache-Control: no-store` 防护；文件上传先写 `.part` 临时文件并校验完整大小再原子改名，同名文件返回 `409` 绝不覆盖原书。
  - 提供 `/api/auth`、`/api/status`（含堆内存/最大连续块/刷新统计/室内外环境）、`/api/upload`、`/api/fs/*`（列表、上传、下载、预览、建目录、重命名、软删除与恢复）、`/api/books` / `/api/book` / `/api/book/restore`、`/api/fonts` / `/api/font`（兼容 SD 与 LittleFS）、`/api/config` / `/api/config/reset`、`/api/time`、`/api/weather`、`/api/wifi/scan` 与 `/api/ota` 接口，配合 `tools/check_sim.py` 与 `tools/check_web.mjs` 自动回归验证。

## 设备配置格式

LittleFS 中的 `/config/reader.cfg` 由固件管理。首行为 `version=5`，其后每行是一个 `字段ID=值`。文件使用 LF 换行。布尔值使用 `true` 或 `false`，枚举使用 `readerOrientation=portrait` 等名称，数字使用十进制。字符串保留原始字节，百分号和 ASCII 控制字符使用 `%HH` 转义。最后一行的 `checksum` 为前面全部字节的八位十六进制 FNV-1a 校验值。

主文件无效时读取 `reader.cfg.bak`。两个副本均无效或属于旧版本时，设备使用默认设置。升级后请重新配置 Wi-Fi 和阅读设置。

## 时钟与时区

RTC、软件时钟、SNTP 和 `POST /api/time` 的年月日时分秒都使用 UTC。时区只用于生成屏幕时间、日期和星期。默认 UTC+00:00，可选 UTC-12:00 至 UTC+14:00，每档 15 分钟。使用固定偏移，夏令时需手动调整。

- **机内**：进入「设置 -> 时区」，长按右键进入编辑。短按中键加 1 小时，短按右键加 15 分钟，超过 UTC+14:00 后回到 UTC-12:00。长按右键保存，长按中键取消，长按均指 0.5 至 2 秒。北京时间从默认值短按中键 8 次即可。
- **网页**：在「显示时区」选择并保存。`GET /api/status` 中的 `config.utcOffsetMinutes` 和 `POST /api/config` 中的 `utcOffsetMinutes` 均为有符号分钟数。浏览器用 UTC 字段校时，不自动设置时区。响应中 `rtc:false` 表示仅确认软件走时。
- **旧机首次使用**：按原版常用的 UTC+8 解读未标记的旧 RTC，先减 8 小时。若之前用其他时区校时，或刚从另一版固件切回，请进入「传书」后点网页「同步时间」。成功后寄存器 7 中的 `0xD7` 标识 UTC，重启不再减 8 小时。原厂固件不识别这个标记，回退原厂后也应重新校时。
- **状态**：时钟页显示 `RTC`、`SW` 或 `--`，分别表示外置时钟可用、软件续走、等待校时。无限期深睡后无法知道已经过去多久，不把睡前快照用作当前时间。保留自动休眠设置，常显时钟可在设置中关闭自动休眠。
- **采集**：启动时读取 RTC 和温湿度，首页、时钟、天气页每 30 秒重采。读书时软件时钟续走，避免周期性占用共用 I2C 引脚。屏幕数据变化时采用局刷波形，沿用定期清屏策略。电量采样独立运行。

### 原版依据与实机核验

本地 A01 版 `015-03-A7` 的 `0x4023E294` 附近可见地址 `0x32` 的 16 字节读取和两种偏移。`0x4020E0E2` 至 `0x4020E121` 可见 GPIO12 使能、2 ms 等待、GPIO13/14 和地址 `0x44`。沿 `0x4023E088` 到 `0x4023DFC8` 对应 `0x2400` 和 50 ms 等待。电压即时采样参考 `0x4020DC60` 的预读和 20 次采样，分压系数沿用本工程的 5.7。三组滤波和温湿度备用命令参考上游 [weather-ink-screen](https://gitee.com/Lichengjiez/weather-ink-screen) V14 的 `Get_bat_vcc.ino`。以上为静态核对，未取得 A7 完整源码。

按 [Epson RX-8025T 手册 §8.2、§8.6](https://datasheet.lcsc.com/lcsc/1809200029_Seiko-Epson-RX8025T-UB_C17353.pdf) 和 [上海贝岭 BL8025T 手册](https://www.belling.com.cn/media/file_object/bel_product/BL8025T/datasheet/BL8025T_V1.0.pdf) 使用指定地址、重复起始和完整寄存器快照。校验 BCD、真实日历、VLF 和 RESET，普通校时保留闹钟与定时器，掉电初始化后读回确认。温湿度命令、换算和 CRC 采用 [Sensirion SHT3x-DIS 手册 §4](https://admin.sensirion.com/media/documents/213E6A3B/63A5A569/Datasheet_SHT3x_DIS.pdf)。

实机验收应在稳定供电下检查以下项目：

1. 在传书页校时，确认串口 115200 输出 `[UTC]` 和 `rtc=verified`。回到时钟页，切换 UTC+00:00 与 UTC+08:00，观察小时、日期、星期，确认改变时区没有新的 RTC 写入。
2. 离线复位，再休眠数分钟后唤醒，核对时区保持与实际经过时间。串口 `[RTC] status` 的 0、1、2、3、4 分别表示正常、总线失败、掉电、停走、日历无效。
3. 分别在插卡和无卡条件下检查温湿度连续采样、翻页、返回时钟和电量波动。对照实测电压调整校准值。尚未实测复刻板芯片后缀、走时漂移、功耗或传感器精度。

## 构建与测试

```bash
cd firmware

# 编译主平台 ESP8266 统一固件（自动识别 GPIO3 / GPIO5 右键）
pio run -e esp8266

# 编译验证 ESP32 / ESP32-C3 / ESP32-S3 移植基线（引脚显式未分配，尚未实机验证）
pio run -e esp32 -e esp32c3 -e esp32s3

# 运行 52 项 PC 原生单元测试（需本地 g++ 在 PATH 中）
pio test -e native_test

# 编译 PC 原生模拟器并运行自动化回归校验
pio run -e native_sim
python ../tools/check_sim.py .pio/build/native_sim/program
```

以下编译结果包含内置 Fusion Pixel 12 px 字库。

- **ESP8266（`4M2M`，已完成硬件验证）**：Flash `985,903 / 1,044,464 B`（94.4%），静态 RAM `59,408 / 81,920 B`（72.5%）。
- **ESP32（`esp32_generic`，仅编译验证）**：Flash `1,484,653 / 1,507,328 B`（98.5%），静态 RAM `65,432 / 327,680 B`（20.0%）。
- **ESP32-C3（`esp32c3_generic`，仅编译验证）**：Flash `1,475,634 / 1,507,328 B`（97.9%），静态 RAM `59,372 / 327,680 B`（18.1%）。
- **ESP32-S3（`esp32s3_generic`，仅编译验证）**：Flash `1,444,849 / 1,507,328 B`（95.9%），静态 RAM `65,296 / 327,680 B`（19.9%）。

固件只内嵌 [Fusion Pixel 12 px 简体中文等宽版](../tools/fonts/fusion-pixel/)。书名、章节名和城市名固定使用这套字库。正文默认使用原生 12 px，升级时保留已保存的字号和字库选择。可在内置闪存或 SD 卡的 `/fonts/` 中添加 [外部 .rfnt 字库](../README.md#3-制作-rfnt-自定义点阵字库)，仅用于正文。外部字库缺字时尝试使用 Fusion Pixel。设置 `INKSLIP_FULL_FONT=0` 可将字库精简到界面文案和可打印 ASCII，这会限制书名、城市名和正文的显示。

新板型与墨水屏移植细节见 [PORTING.md](PORTING.md)。

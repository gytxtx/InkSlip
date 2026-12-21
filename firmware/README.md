# InkSlip 固件

> [项目主页](../README.md) | [移植指南](PORTING.md) | [Web 管理台](../web/README.md)

当前开发版本 `v0.1.0-alpha.2-dev`。核心业务与 UI 不依赖任何平台头文件，可在 PC 上以 `native_sim` 运行模拟器、以 `native_test` 运行单元测试。主要实机平台为 ESP8266 + 2.9 寸 GDEM029A01，ESP32 / C3 / S3 仅有编译基线。

## 构建与资源占用

```bash
cd firmware

pio run -e esp8266                       # 主平台（自动识别 GPIO3 / GPIO5 右键）
pio run -e esp32 -e esp32c3 -e esp32s3   # 移植基线，引脚未分配
pio test -e native_test                  # 82 项 PC 单元测试，需要本地 g++
pio run -e native_sim
python ../tools/check_sim.py .pio/build/native_sim/program   # Windows 为 program.exe
```

单元测试分布：`test_core` 32、`test_encoding` 17、`test_hal` 4、`test_reader` 19、`test_telemetry` 10。

### v0.1.0-alpha.2-dev 开发构建

下表由 PlatformIO 统计，含完整内嵌 Fusion Pixel 12 px 字库。Flash 指程序分区用量，和带镜像头等数据的 `firmware.bin` 文件大小有区别。变化量相对 P4（`ffc32f3`）。

| 环境 | Flash (B) | Flash 变化 (B) | 程序区余量 (B) | 静态 RAM (B) |
|---|---:|---:|---:|---:|
| ESP8266 | 1,004,847 / 1,044,464 | +48 | 39,617 | 55,304 / 81,920 |
| ESP32 | 1,488,153 / 1,507,328 | +56 | 19,175 | 65,960 / 327,680 |
| ESP32-C3 | 1,479,452 / 1,507,328 | +68 | 27,876 | 59,876 / 327,680 |
| ESP32-S3 | 1,448,409 / 1,507,328 | +56 | 58,919 | 65,808 / 327,680 |

Web gzip 为 49,831 B。四个平台静态 RAM 与 P4 相同。ESP8266 除去静态分配后剩余 26,616 B，实际可用堆和栈还受系统与运行状态影响。滑窗仍占用 256 B 数据缓冲区，补读不增加堆分配。性能测试、外置 GBK 表评估及待执行的[编码实机验收清单](ENCODING.md)单独记录。

### 历史测量

下表保留 `v0.1.0-alpha.1` 开发期间的历史测量（含内嵌 Fusion Pixel 12 px 字库）。归档提交的实测值见 [CHANGELOG](../CHANGELOG.md)。

| 环境 | Flash | 静态 RAM | 状态 |
|---|---|---|---|
| ESP8266（`4M2M`） | 985,903 / 1,044,464 B（94.4%） | 59,408 / 81,920 B（72.5%） | 已实机验证 |
| ESP32 | 1,484,653 / 1,507,328 B（98.5%） | 65,432 / 327,680 B（20.0%） | 仅编译 |
| ESP32-C3 | 1,475,634 / 1,507,328 B（97.9%） | 59,372 / 327,680 B（18.1%） | 仅编译 |
| ESP32-S3 | 1,444,849 / 1,507,328 B（95.9%） | 65,296 / 327,680 B（19.9%） | 仅编译 |

### 字库

固件内嵌 [Fusion Pixel 12 px 简体中文等宽版](../tools/fonts/fusion-pixel/)，界面、书名、章节名、城市名与默认正文共用，共 26,753 个字形。生成的 `builtin_*_font_data.inc` 已被 git 忽略，构建时由 `scripts/gen_fonts_pre.py` 调用 `tools/gen_builtin_fonts.py` 生成（需要 Pillow）。

- `INKSLIP_FULL_FONT=0`：只保留界面文案和可打印 ASCII，书名、城市名与正文将无法显示任意汉字。
- 外部 `.rfnt` 字库（内置闪存或 SD 卡 `/fonts/`）只用于正文，缺字时回退到 Fusion Pixel。制作方法见[项目主页](../README.md#自定义字库rfnt)。
- 升级会保留已保存的字号与字库选择。

## 目录结构

| 路径 | 职责 |
|---|---|
| `platformio.ini` | 公共配置与六个环境：`esp8266`、`esp32`、`esp32c3`、`esp32s3`、`native_test`、`native_sim` |
| `partitions/` | ESP32 系列 4 MB 双 OTA + LittleFS 分区表 |
| `src/main.cpp` | 嵌入式与 PC 模拟器入口，不含芯片条件编译 |
| `src/platform/` | 芯片 HAL：看门狗、系统信息、深睡、SPI / I2C / ADC、LittleFS / SD、Wi-Fi、SNTP、OTA |
| `src/boards/` | 板型配置：引脚、屏幕型号、外设能力标志；`board_config.h` 为兼容转发头 |
| `src/drivers/` | 无芯片 `#ifdef` 的驱动：`bus_manager`、`epd_driver`、`input_driver`、`fs_storage`、`sd_library`、`sensor_driver`、`web_service`、`web_ui_html.h` |
| `lib/hal_if/` | 纯虚接口（`IDisplay`、`IBookLibrary`、`IReadStream`、`IIndexStore`）、`progmem.h`、`platform_types.h`、`app_info.h` |
| `lib/gfx/` | 单色 `Canvas`（4,736 B，8 px 对齐脏矩形）、UTF-8 解码、`FontRenderer`、`.rfnt` 流式字库（36 槽 LRU）、QR 码、内嵌字库 |
| `lib/input/` | 三段式按键状态机 `InputStateMachine`、右键自动识别 `RightKeyAutoDetector` |
| `lib/reader/` | 流式分页、`.ridx` 索引、章节扫描、`BookmarkStore v2`、`ReadingSession` |
| `lib/refresh/` | `RefreshScheduler`：局刷 / 全刷策略、连按翻页合并与统计 |
| `lib/services/` | UTC 时钟与传感器解码、离线农历、天气缓存、阅读统计、自动翻页、字库解析、上传状态机、配置存储 |
| `lib/ui/` | `AppController`、`NavigationRouter`、`power_policy`、`widgets`、`i18n`、Lucide 图标 |
| `test/` | Unity 单元测试 |

## 硬件识别与总线安全

**右键引脚自动识别。** 同一固件支持 V2.41+（右键 `GPIO3`）与 V2.3x（右键与 `SD_CS` 共用 `GPIO5`）。`ReaderConfig::rightKeyPin` 默认为 `0`（自动）。

- 串口以 `SERIAL_TX_ONLY` 启动以释放 `GPIO3`。
- 在「自动」或「GPIO5」模式下，`BusManager` 在 SD 空闲态让 `GPIO5` 保持 `INPUT_PULLUP`，仅在 `kSpiSd` 事务期间临时切为输出，避免旧板按右键时短地。
- 开机按住右键，或运行中首次稳定按下右键（25 ms 消抖，过滤串口 RX 瞬态），即锁定实际引脚并写入 `/config/reader.cfg`。机内设置与 Web 设置均可手动切换或重置为自动。

**外置传感器。**
- RTC 地址 `0x32`，开机只读探测，仅 SNTP 或网页校时才写入。支持 BL8025T 与 RX-8025T 的寄存器布局，未验证 RX-8025SA / NB。
- SHT3x 优先用 `0x44` 与高重复性命令 `0x2400`，兼容 `0x45`。两个数据字均通过 CRC-8 才会显示；失败后重新上电并降速尝试 `0x2C10`，仍失败则显示占位符。

**SD 卡容错。** 阶梯降频挂载（4 MHz → 1 MHz → 400 kHz）；对不超过 2 GB 的 SDSC 卡发送 `CMD16` 强制 512 B 块长；读失败时补 80 个空闲时钟后重试。

## 功能行为

### 按键

| 按键 | 短按 `< 0.5 s` | 长按 `0.5-2 s` | 长按 `>= 2 s` |
|---|---|---|---|
| 中键 | 上一项 / 上一页 | 返回上一级 / 关闭菜单 / 进书库 | 全局返回模式选择页 |
| 右键 | 下一项 / 下一页 | 确认 / 打开阅读菜单 | 快捷动作：快速休眠 / 传书 / 强制全刷 |

### 首页与文件

首页有 5 个模式瓷砖（文件、时钟、天气、传书、设置），下方是「上次阅读」快捷续读入口。

「文件」是全盘文件管理器，浏览 SD 卡与内置闪存（LittleFS）的多级目录：单目录最多 48 项，文件名最长 64 B UTF-8，目录优先、按名排序。长按右键打开 `.txt` 或切换 `.rfnt` 字库。含 `.txt` 的目录末尾有「删除文件」入口，带二次确认（默认选中取消），实际是改名为 `.txt.del`，保留书签与进度，可在设备或网页恢复。正在阅读的书不可删除。

### 阅读与持久化

- 正文支持 UTF-8 和带 BOM 的 UTF-16 LE / BE。`TextDecoder` 处理代理对，将 CRLF、CR 和 LF 统一为换行，分页位置始终按原文件字节计算。非法 UTF-8 字节、孤立代理项和不完整的末尾单元用 `U+FFFD` 替代。
- `ReaderEngine::encodingDetection()` 返回文件开头 256 B 的检测结果，跨界字符最多多读 3 B。结果区分 BOM、纯 ASCII、可能的 UTF-8 和未知编码。UTF-32 只识别 BOM。检测到 NUL 或非文本控制字节超过 10% 时标记疑似二进制。检测结果不代表全文已校验。
- 若看到编码异常、疑似二进制或不支持 UTF-32 的提示，按键关闭。长按右键打开阅读菜单，进入「排版 / 书籍信息」，查看书名、字节数和实际编码。短按中键或右键选择自动检测、UTF-8、UTF-16LE 或 UTF-16BE，长按右键确认，长按中键取消。无 BOM 的 UTF-16 需手动选择，自动检测在没有受支持的 BOM 时使用 UTF-8。
- 每本书按（介质 + 路径）的 FNV-1a 哈希映射到 LittleFS 的 `/idx/<hash>.ridx` 与 `/idx/<hash>.rbmk`。
  - `.ridx` 是二进制页索引，根据排版、字体和实际编码校验。切换解码方式后重建索引和目录，定位到包含原始字节位置的页面；写入失败安全回滚，闪存写满时退回受限内存滑窗。
  - `.rbmk` v3 是双副本校验记录，保存每本书的编码偏好、进度和最多 16 个书签。v1 / v2 按自动检测读取，下次保存时升级。书签保留原始字节位置，重新分页后仍可跳转。
- SD 卡在阅读期全程只读。开机按（介质 + 完整路径）续读，拔卡不会覆盖上次书籍身份。
- 翻页经连按合并（150 ms 静默 / 400 ms 上限）。进度每 5 页或最迟 60 秒落盘；切书、跳转、加书签、休眠前强制落盘。
- 阅读菜单：目录、5% 步进、前后章节、书签、返回跳转前位置。
- 自动翻页（关 / 15 / 30 / 45 / 60 秒）：菜单打开时暂停，连续运行上限 30 分钟，到书末停止，低电保护优先。
- `loop()` 空闲期协同推进后台页索引与章节扫描，并统计活跃阅读时长（3 分钟无操作暂停计时）。

### 墨水屏与功耗

- `EpdDriver` 初始化时发送 `0x3C = 0x33` 消除黑边；横竖屏均支持 8 px 对齐的物理窗口局部刷新（`mapLogicalDirtyToPhysical`），局刷后同步双 RAM 并 `powerOff()`；支持深色反显（传书与纸条二维码自动保持白底黑码可扫）。
- 时钟、天气、首页与跳转进度滑块按变化区域执行脏矩形局刷，且时钟页更新不消耗阅读全刷计数（每 30 分钟独立全刷）。
- 进度条未填充轨道采用 4×4 Bayer 有序半色调底纹增强 1-bit 纸感层次。
- 休眠画面支持 4 种模式：阅读进度卡、`freeze` 定格当前页（零刷新保留阅读/天气画面，时钟与传书自动回退进度卡）、`note` 离线电子纸条（`/config/slip.bin`，含多行 UTF-8 文案与可选二维码）、`wallpaper` 自定义 1-bit 抖动壁纸（`/config/sleep.bin`，4,736 B）；另提供「收纳清白屏」动作用于长期不供电存放前全白刷屏保护。
- 静态待机节能（`lowPowerIdle`）：Wi-Fi 关闭且静态显示空闲超过 2 秒后，MCU 自动降至 80 MHz，并拉长电量 ADC、时钟轮询与传感器采样间隔；按键或刷屏前即时恢复全速。
- `setup()` 早期启用 8 s 软件看门狗。开机前检测右键快捷状态；若共享的 `GPIO5` 被占用，等待释放后再验压，超过 10 s 进入深睡保护。
- 休眠或低电保护前先落盘进度与配置，落盘失败会明确提示。
- 自动休眠分页面策略：阅读按配置时长；书库最长 5 分钟；设置与菜单最长 3 分钟；时钟与天气不因空闲休眠（可在设置中关闭自动休眠）；传书模式在认证 HTTP 活动 10 分钟空闲后自动退出。

### 设置

机内设置共 21 项，含语言（中 / 英）、横竖屏、字号（12-24 px）、4 套排版预设、深色显示、全刷间隔、状态栏、标点避头尾、整词换行、自动翻页、自动休眠、休眠画面模式、待机节能、右键 2 秒动作、开机默认页、RTC 芯片、时区、右键检测、手动全刷、收纳清白屏、设备信息（版本、电量、SD 状态、堆内存、刷新统计）与二次确认的恢复默认。

### 按需 Wi-Fi 与 Web API

- 只在「传书」模式启用 Wi-Fi：非阻塞连接已保存的 STA 网络（8 秒）并自动 SNTP 校时；失败则开启带随机密码的 WPA2 热点 `InkSlip`，屏幕显示二维码。路由只注册一次以避免堆泄漏，退出后彻底关闭射频。
- 每次开启生成新的 6 位 PIN，经 `POST /api/auth` 换取会话令牌 `X-Reader-Token`；非 GET 请求还需 `X-Reader: 1`，响应带 `Cache-Control: no-store`。
- 上传先写 `.part` 临时文件，校验完整大小后原子改名；同名文件返回 `409`，不覆盖原书。
- 接口：`/api/auth`、`/api/status`、`/api/screen`、`/api/device/action`、`/api/sleep/note`、`/api/sleep/wallpaper`、`/api/upload`、`/api/fs/*`、`/api/books`、`/api/book`、`/api/book/restore`、`/api/fonts`、`/api/font`、`/api/config`、`/api/config/reset`、`/api/time`、`/api/weather`、`/api/wifi/scan`、`/api/ota`。`tools/check_sim.py` 与 `tools/check_web.mjs` 对其做自动回归。

## 设备配置格式

`/config/reader.cfg` 由固件维护，当前 `ReaderConfig::kCurrentVersion = 6`。

- 首行 `version=6`，其后每行一个 `字段ID=值`，LF 换行。
- 布尔值为 `true` / `false`；枚举用名称（如 `readerOrientation=portrait`）；数字为十进制。
- 字符串保留原始字节，`%` 与 ASCII 控制字符用 `%HH` 转义。
- 末行 `checksum` 是前面全部字节的八位十六进制 FNV-1a。

主文件无效时读取 `reader.cfg.bak`；两份都无效或版本过旧时使用默认设置，需重新配置 Wi-Fi 与阅读选项。新增持久化字段时在 `ConfigField` 表中登记，格式不兼容时提升 `kCurrentVersion`。

## 时钟与时区

RTC、软件时钟、SNTP 与 `POST /api/time` 的年月日时分秒一律为 UTC。时区偏移只用于生成屏幕上的时间、日期与星期。默认 UTC+00:00，可选 UTC-12:00 至 UTC+14:00，步进 15 分钟，为固定偏移，夏令时需手动调整。

- **机内设置**：「设置 → 时区」长按右键进入编辑；短按中键 +1 小时，短按右键 +15 分钟，超过 UTC+14:00 后回到 UTC-12:00；长按右键保存，长按中键取消。北京时间需从默认值短按中键 8 次。
- **网页设置**：「显示时区」选择并保存。`GET /api/status` 的 `config.utcOffsetMinutes` 与 `POST /api/config` 的 `utcOffsetMinutes` 为有符号分钟数。浏览器用 UTC 字段校时，不自动设置时区。响应中 `rtc:false` 表示只确认了软件走时。
- **旧机首次使用**：未标记的旧 RTC 按原版常用的 UTC+8 解读，先减 8 小时。若曾用其他时区校时，或刚从另一版固件切回，请进入「传书」后点网页「同步时间」。成功后寄存器 7 的 `0xD7` 标记 UTC，之后重启不再减 8 小时。原厂固件不识别该标记，回退原厂后需重新校时。
- **状态显示**：时钟页显示 `RTC`（外置时钟可用）、`SW`（软件续走）或 `--`（等待校时）。无限期深睡后无法得知经过的时间，因此不使用睡前快照作为当前时间。
- **采集节奏**：启动时读取 RTC 与温湿度，首页、时钟页、天气页每 30 秒重采。阅读时软件时钟续走，避免周期性占用共用 I2C 引脚。数据变化时用局刷波形，沿用定期清屏策略。电量采样独立运行。

## 原版依据与实机验收

静态核对原厂 A01 固件 `015-03-A7`：

- `0x4023E294` 附近可见地址 `0x32` 的 16 字节读取与两种偏移。
- `0x4020E0E2`-`0x4020E121` 可见 GPIO12 使能、2 ms 等待、GPIO13 / 14 与地址 `0x44`。
- `0x4023E088` 至 `0x4023DFC8` 对应 `0x2400` 命令与 50 ms 等待。
- 电压即时采样参考 `0x4020DC60`（预读加 20 次采样），分压系数沿用 5.7。
- 三组滤波与温湿度备用命令参考上游 [weather-ink-screen](https://gitee.com/Lichengjiez/weather-ink-screen) V14 的 `Get_bat_vcc.ino`。

以上均为静态分析，未取得 A7 完整源码。

器件手册依据：[Epson RX-8025T §8.2、§8.6](https://datasheet.lcsc.com/lcsc/1809200029_Seiko-Epson-RX8025T-UB_C17353.pdf)、[上海贝岭 BL8025T](https://www.belling.com.cn/media/file_object/bel_product/BL8025T/datasheet/BL8025T_V1.0.pdf)、[Sensirion SHT3x-DIS §4](https://admin.sensirion.com/media/documents/213E6A3B/63A5A569/Datasheet_SHT3x_DIS.pdf)。RTC 读写使用指定地址、重复起始与完整寄存器快照，校验 BCD、真实日历、VLF 与 RESET；普通校时保留闹钟与定时器，掉电初始化后读回确认。

实机验收请在稳定供电下进行：

1. 在传书页校时，确认串口（115200）输出 `[UTC]` 与 `rtc=verified`。回到时钟页切换 UTC+00:00 与 UTC+08:00，核对小时、日期、星期，并确认改时区没有新的 RTC 写入。
2. 离线复位后休眠数分钟再唤醒，核对时区保持与实际经过时间。串口 `[RTC] status` 的 0 至 4 依次为正常、总线失败、掉电、停走、日历无效。
3. 分别在插卡与无卡条件下检查温湿度连续采样、翻页、返回时钟与电量波动，并对照实测电压调整校准值。

复刻板的芯片后缀、走时漂移、功耗与传感器精度尚未实测。

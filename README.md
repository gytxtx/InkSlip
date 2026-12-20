# InkSlip

[![Firmware CI](https://github.com/gytxtx/InkSlip/actions/workflows/ci.yml/badge.svg)](https://github.com/gytxtx/InkSlip/actions/workflows/ci.yml)
![Version](https://img.shields.io/badge/version-v0.1.0--alpha.1-111111)
![Platform](https://img.shields.io/badge/platform-ESP8266%20%7C%20ESP32--Family-111111)
![License](https://img.shields.io/badge/license-MIT-111111)

面向多硬件平台的现代化 C++17 模块化开源墨水屏阅读器固件。当前以 2.9 寸 ESP8266 墨水屏阅读器（GDEM029A01 / 兼容[「甘草酸不酸」2.9 寸开源硬件](https://oshwhub.com/jie326513988/SDka-mo-shui-ping-yue-du-qi)）为主要实机验证平台，并已建立面向 ESP32 / ESP32-C3 / ESP32-S3 的轻量级 HAL、板型解耦架构与编译验证基线（详见 [firmware/PORTING.md](firmware/PORTING.md)）。

Modern C++17 multi-platform e-paper reader firmware (primary hardware-verified target: 2.9" ESP8266 GDEM029A01, with compile-verified ESP32 / ESP32-C3 / ESP32-S3 bring-up baselines), featuring streaming UTF-8 reading, an offline lunar clock, indoor/outdoor weather, an embedded Wi-Fi Web console, and a zero-dependency PC simulator.

> [!NOTE]
> 当前版本为 `v0.1.0-alpha.1`（早期测试版）。刷写新固件前，建议先使用 `esptool` 完整备份原机 4 MiB Flash。本固件将配置与索引隔离存储于 LittleFS 的 `/config/` 与 `/idx/`，不触碰原厂 EEPROM 扇区。

---

## 核心特性

### 1. 流式阅读与排版引擎
- **零整书加载**：采用 512 B 滑窗流式 UTF-8 分页，无需将整本 TXT 读入 80 KB RAM。
- **精细中文排版**：支持变宽字符测量、中文标点避头尾、英文整词换行、横竖屏切换、12-24 px 字号选择与 4 套排版预设（标准 / 紧凑 / 舒适 / 大字）。
- **内置混合像素字体**。界面、书名、章节目录、城市名和默认正文共用 [Fusion Pixel 12 px 简体中文等宽版](tools/fonts/fusion-pixel/)。固件内嵌 26,753 个字形（约 418 KiB），覆盖原字体提供的全部汉字、英文和常用符号。无需 SD 卡即可阅读。正文可单独切换到外部 `.rfnt` 字库。
- **索引、目录与书签**：每本书独立生成 `.ridx` 二进制页索引（含存储写满滑窗回退）与双副本校验 `.rbmk` 进度/书签文件（单书最多 16 个书签）；空闲期后台协同建索引与扫章节，支持目录跳转、5% 步进跳转、前后章节跳转与返回跳转前位置。
- **文件管理与自动翻页**：支持 SD 卡与内置闪存多级目录浏览、`.txt` 阅读与 `.rfnt` 热切换、可恢复式软删除（`.txt.del`），内置可配自动翻页（15 / 30 / 45 / 60 秒，30 分钟连续保护上限）。

### 2. 硬件自适应与总线安全
- **单固件通吃新旧 PCB**：运行时无感自动识别右键引脚，同时兼容 V2.41+（`GPIO3`）与 V2.3x（`GPIO5` 与 `SD_CS` 共用），避免旧板按键短地；机内设置与 Web 端均支持手动切换或重置为自动。
- **外设可靠探测**：
  - 外置 RTC（`0x32`，兼容 BL8025T / RX-8025T）开机只读探测，仅在 SNTP 或网页校时写入，内部统一以 UTC 计时并支持 UTC-12:00 至 UTC+14:00（15 分钟步进）手动显示时区。
  - SHT3x 温湿度传感器（`0x44` / `0x45`）双字 CRC-8 校验，异常自动重试。
  - SD 卡阶梯降频挂载（`4 MHz -> 1 MHz -> 400 kHz`），阅读期全程只读。
- **共享引脚仲裁**：`BusManager` 统一管理 HSPI、软件 I2C、`GPIO0`（中键 / 屏幕 D/C）、`GPIO5` 与 `GPIO12`（MISO / 电池与传感器使能）。

### 3. 时钟、天气与低功耗策略
- **桌搭时钟与天气**：自绘 24x46 px 大号 7 段数字、2020-2099 离线农历与传统节日（`PROGMEM`）、室内温湿度与当日极值，以及通过 Web 端同步缓存的室外实况与 3 日预报。
- **墨水屏刷新调度**：支持连按翻页合并（150 ms 静默 / 400 ms 上限）、局刷后双 RAM 同步与 `powerOff()`、阅读可配全刷清残影，以及时钟每 30 分钟独立全刷（不消耗阅读全刷计数）。
- **分模式休眠与低电保护**：按页面类型执行差异化自动休眠策略，休眠或低电保护前强制落盘进度与配置，并在休眠卡展示书名、进度与本次活跃阅读时长。

### 4. 按需 Wi-Fi Web 管理台（零外置依赖）
- 仅在进入「传书」模式时开启 Wi-Fi，优先尝试连接已保存的 STA 网络并自动 SNTP 校时，失败则回退为带随机密码的 WPA2 热点 `InkSlip`（支持屏幕二维码直接扫码入网与打开网页），退出后彻底关闭射频。
- 内嵌约 45 KB gzip 压缩的单文件 Preact SPA（`PROGMEM`），离线可用，采用随机 6 位 PIN 码认证与安全请求头，支持文件上传/浏览/重命名/恢复、字库切换、设备参数配置、时间/天气同步与网页 OTA 升级。

### 5. 零平台依赖核心、多平台 HAL 与 PC 模拟器
- 核心排版、输入状态机、刷新调度、服务层与 UI 全部与硬件驱动解耦，通过 `lib/hal_if/`、`src/platform/`（芯片 HAL）与 `src/boards/`（板型配置）将芯片平台与外设接线分离，可在 PC 端直接运行 **52 项 Unity 单元测试**（`native_test`）与浏览器交互模拟器（`native_sim` + `tools/sim_server.py`）。

---

## 平台支持与验证状态

| PlatformIO 环境 | 芯片架构 | 默认板型配置 | 编译验证 | 硬件实测状态 |
|---|---|---|---|---|
| `esp8266`（主平台） | ESP8266EX（160 MHz，80 KB RAM，4 MiB Flash） | `esp8266_gdem029a01`（2.9" GDEM029A01，V2.3x / V2.41+） | 已通过 | **已完成硬件验证** |
| `esp32` | ESP32（Xtensa LX6 双核，320 KB RAM） | `esp32_generic`（引脚显式未分配） | 已通过 | 尚未硬件验证（编译基线） |
| `esp32c3` | ESP32-C3（RISC-V 单核，无 PSRAM） | `esp32c3_generic`（引脚显式未分配） | 已通过 | 尚未硬件验证（编译基线） |
| `esp32s3` | ESP32-S3（Xtensa LX7 双核，可选 PSRAM） | `esp32s3_generic`（引脚显式未分配） | 已通过 | 尚未硬件验证（编译基线） |
| `native_test` / `native_sim` | PC 原生 | `native_sim` | 已通过 | PC 自动化回归验证 |

> ESP32 系列通用板型配置不虚构引脚与外设参数；适配具体 ESP32 / C3 / S3 开发板与墨水屏请阅读 [firmware/PORTING.md](firmware/PORTING.md)。

## 硬件兼容性（ESP8266 实机验证平台）

| 项目 | 规格与支持情况 |
|---|---|
| 主控芯片 | ESP8266EX（160 MHz，4 MiB Flash，`4M2M` 布局） |
| 墨水屏 | 2.9 寸单色屏 GDEM029A01（IL3820 / SSD1608，原生 128x296，逻辑横屏 296x128） |
| 按键接线 | 左键 RST；中键 `GPIO0`；右键自动识别 `GPIO3`（V2.41+ / V2.43 / V2.44）与 `GPIO5`（V2.3x） |
| 外部存储 | MicroSD（FAT32，阅读期只读）+ 内置 LittleFS（约 2 MiB） |
| 传感器（可选） | BL8025T / RX-8025T（`0x32`）、SHT3x（`0x44` / `0x45`）、A0 电池分压检测 |

---

## 按键操作

非阻塞三段式按键设计（25 ms 消抖），全界面保持一致的双向导航逻辑：

| 按键 | 短按（`< 0.5 s`） | 长按（`0.5-2 s`） | 长按 2 秒（`>= 2 s`） |
|---|---|---|---|
| **中键** | 上一项 / 上一页 | 返回上一级 / 关闭菜单 / 进书库 | 全局返回模式选择页 |
| **右键** | 下一项 / 下一页 | 确认进入 / 调出阅读菜单 | 执行可配快捷动作（休眠 / 传书 / 全刷） |
| **左键** | 硬件复位 / 深睡唤醒 | - | - |

---

## 快速开始

### 环境要求
- Python 3.10-3.13 与 [PlatformIO](https://platformio.org/)（`pip install -U platformio`）
- 本地 `g++`（用于 PC 端单元测试与模拟器，可选）
- Node.js 20+（仅在修改 `web/` 前端或运行 `tools/check_web.mjs` 时需要）
- Pillow（`pip install pillow`，用于构建期自动生成内置 Fusion Pixel 12 px 字库及使用 `tools/gen_rfnt.py` 制作外部字库）

### 1. 编译与烧录固件

```bash
cd firmware

# 编译主平台 ESP8266 固件（输出位于 .pio/build/esp8266/firmware.bin）
# 默认使用仓库随附的 Fusion Pixel 12 px，无需安装系统字体
# 可选 INKSLIP_FULL_FONT=0 仅保留界面文案和 ASCII，无法覆盖任意书名和正文
pio run -e esp8266

# 烧录到 ESP8266 设备（可通过 --upload-port 指定串口）
pio run -e esp8266 -t upload

# 编译验证 ESP32 系列移植基线（无具体板型引脚，仅编译基线验证）
pio run -e esp32 -e esp32c3 -e esp32s3
```

### 2. 运行 PC 单元测试与浏览器模拟器

```bash
cd firmware

# 运行 52 项 PC 原生单元测试
pio test -e native_test

# 编译 PC 原生模拟器并执行自动化回归检查
pio run -e native_sim
python ../tools/check_sim.py .pio/build/native_sim/program
```

启动交互式浏览器模拟器（支持 1x / 2x / 3x 缩放、脏矩形高亮与 PNG 导出）：

```bash
python tools/sim_server.py --port 8765
# 浏览器访问 http://127.0.0.1:8765
```

### 3. 制作 `.rfnt` 自定义点阵字库

将 TTF / TTC 转换为 `.rfnt` 后，在无线传书网页的「书库与字库」中打开「点阵字库」，选择「内置闪存」或「SD 卡」，上传后点击「启用」。也可以直接将文件复制到 SD 卡的 `/fonts/` 目录。请为两种存储中的字库使用不同的文件名。

外部字库只改变正文，缺字时由内置字库补齐。升级会保留已有字号，在「排版」中选 12 px 可按原始点阵显示 Fusion Pixel。使用其他字库时，建议选择与字库匹配的字号。

```bash
# 1-bit 锐利点阵模式（适合宋体 / 黑体等含内嵌点阵的字体）
python tools/gen_rfnt.py --font /path/to/simsun.ttc --size 16 --out song16.rfnt

# 2x 超采样阈值模式（适合现代无衬线 / 细体字）
python tools/gen_rfnt.py --font /path/to/font.ttf --size 16 --mode aa --threshold 85 --out custom16.rfnt
```

### 4. 开发与重新打包 Web 管理端

`firmware/src/drivers/web_ui_html.h` 已包含预构建的 Web 资源，正常编译固件无需运行 npm。仅在修改 `web/` 前端代码后执行：

```bash
cd web
npm install
npm run typecheck
npm run build:fw

# 返回仓库根目录校验嵌入产物
cd ..
node tools/check_web.mjs
```

---

## 仓库结构

```text
InkSlip/
├── .github/workflows/ci.yml   # GitHub Actions CI（单元测试、模拟器回归、Web 校验、ESP8266 + ESP32 系列构建）
├── firmware/                  # PlatformIO C++17 多平台固件工程
│   ├── lib/hal_if/            # 零平台依赖接口、跨平台 PROGMEM 封装、系统/OTA 类型与品牌常量
│   ├── lib/gfx/               # 4,736 B 单色画布、UTF-8 解码、.rfnt 渲染、QR 码与内置 Fusion Pixel 字库
│   ├── lib/input/             # 三段式按键状态机与右键自动识别器
│   ├── lib/reader/            # 流式分页排版、.ridx 页索引、章节扫描与双副本书签
│   ├── lib/refresh/           # 局刷/全刷策略调度与连按翻页合并
│   ├── lib/services/          # UTC 时钟、离线农历、天气缓存、阅读统计、自动翻页与配置存储
│   ├── lib/ui/                # AppController、路由栈、组件、中英双语与 Lucide 图标
│   ├── partitions/            # ESP32 系列 4 MB 双 OTA + LittleFS 分区表
│   ├── src/platform/          # 芯片平台 HAL（platform_hal.h、platform_esp8266.cpp、platform_esp32.cpp）
│   ├── src/boards/            # 独立于芯片的板型配置（ESP8266 GDEM029A01、ESP32/C3/S3 通用模板、native_sim）
│   ├── src/drivers/           # 零芯片 #ifdef 的设备驱动（总线、墨水屏、按键、存储、传感器、Web 服务）
│   ├── test/                  # PC 原生 Unity 单元测试（52 项，含 HAL 与二进制 ABI 回归测试）
│   └── PORTING.md             # 多硬件平台架构与新板型移植指南
├── web/                       # Preact + TypeScript + Vite 平台无关无线传书与设备管理控制台
└── tools/                     # 模拟器服务器、回归校验脚本、本地化与字库生成工具
```

---

## 资源占用（ESP8266 `4M2M` 主平台）

| 指标 | 当前实测 | 说明 |
|---|---|---|
| Flash | `985,903 / 1,044,464 B`（94.4%） | 含阅读器、Fusion Pixel 12 px 字库、离线农历与嵌入 Web SPA，程序区余量约 57 KiB |
| 静态 RAM | `59,408 / 81,920 B`（72.5%） | 含 4,736 B 单色帧缓冲，内置字库与本地化表全部驻留 `PROGMEM`，剩余约 22.5 KB RAM |
| 嵌入 Web SPA | `44,972 B`（gzip） | 存储于 `PROGMEM`，零外部 CDN 依赖 |

---

## 更多文档

- [firmware/PORTING.md](firmware/PORTING.md) — 多硬件平台分层架构、验证矩阵与新开发板/墨水屏移植指南
- [firmware/README.md](firmware/README.md) — 固件架构详情、时钟与时区策略、原版硬件依据与实机验收清单
- [web/README.md](web/README.md) — Web 控制台本地开发、Mock API 与真机代理调试说明

---

## 开源许可与致谢

- 本仓库自研源码采用 [MIT License](LICENSE) 开源。
- 项目构建与界面使用了以下开源组件，请遵守各自许可证条款：
  - [GxEPD2](https://github.com/ZinggJM/GxEPD2)（GNU GPLv3）— 注意：分发链接了 GxEPD2 的预编译固件二进制时，组合产物需遵循 GPLv3 要求。
  - [Adafruit GFX Library](https://github.com/adafruit/Adafruit-GFX-Library)（BSD License）
  - [Lucide Icons](https://lucide.dev/)（ISC License，见 [LUCIDE-LICENSE.txt](firmware/lib/ui/LUCIDE-LICENSE.txt)）
  - [Preact](https://preactjs.com/)（MIT License）
- 感谢开源硬件「甘草酸不酸 2.9 寸墨水屏阅读器」项目及社区为这款小巧硬件打下的生态基础：
  - 开源硬件（立创开源广场）：[SD 卡墨水屏阅读器](https://oshwhub.com/jie326513988/SDka-mo-shui-ping-yue-du-qi)
  - 原版开源软件仓库（Gitee）：[weather-ink-screen](https://gitee.com/Lichengjiez/weather-ink-screen)

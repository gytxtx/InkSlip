# InkSlip

[![Firmware CI](https://github.com/gytxtx/InkSlip/actions/workflows/ci.yml/badge.svg)](https://github.com/gytxtx/InkSlip/actions/workflows/ci.yml)
![Version](https://img.shields.io/badge/version-v0.1.0--alpha.2--dev-111111)
![Platform](https://img.shields.io/badge/platform-ESP8266%20%7C%20ESP32--Family-111111)
![License](https://img.shields.io/badge/license-MIT-111111)

InkSlip 是一套用 C++17 编写的模块化墨水屏阅读器固件：流式 UTF-8 / UTF-16 阅读、离线农历时钟、室内外天气、内嵌 Wi-Fi 网页管理台，并附带无需硬件的 PC 模拟器。

主要实机验证平台是 2.9 寸 ESP8266 阅读器（GDEM029A01，兼容 [「甘草酸不酸」2.9 寸开源硬件](https://oshwhub.com/jie326513988/SDka-mo-shui-ping-yue-du-qi)）。ESP32 / ESP32-C3 / ESP32-S3 目前只有编译基线，尚未实机验证。

> [!NOTE]
> 当前开发版本 `v0.1.0-alpha.2-dev`，[更新日志](CHANGELOG.md)。刷入前请先用 `esptool` 完整备份原机 4 MiB Flash。固件只在 LittleFS 的 `/config/` 与 `/idx/` 保存配置和索引，不触碰原厂 EEPROM 扇区。

## 特性

**阅读**
- 256 B 滑窗流式分页，支持 UTF-8 / UTF-16 LE / BE。带 BOM 的 UTF-16 自动识别，无 BOM 时可在「排版 / 书籍信息」中手动选择。
- 变宽字符测量、中文标点避头尾、英文整词换行；横竖屏、12-24 px 字号、4 套排版预设。
- 界面与默认正文共用内嵌的 [Fusion Pixel 12 px 简体中文等宽字体](tools/fonts/fusion-pixel/)，无需 SD 卡即可显示；正文可切换为外部 `.rfnt` 字库。
- 每本书独立保存 `.ridx` 页索引和 `.rbmk` 进度（双副本校验，最多 16 个书签）；支持目录、5% 步进、章节与书签跳转。
- SD 卡与内置闪存多级目录浏览，可恢复的软删除（`.txt.del`），自动翻页（15 / 30 / 45 / 60 秒）。

**硬件适配**
- 单固件兼容 V2.41+（右键 `GPIO3`）与 V2.3x（右键与 `SD_CS` 共用 `GPIO5`），运行时自动识别右键引脚。
- 外置 RTC（BL8025T / RX-8025T）、SHT3x 温湿度、电池分压检测均自动探测。
- SD 卡阶梯降频挂载（4 MHz → 1 MHz → 400 kHz），阅读期只读。
- 共享引脚由 `BusManager` 统一仲裁。

**时钟与功耗**
- 7 段大号数字时钟、2020-2099 离线农历与传统节日、室内温湿度、室外实况与 3 日预报。
- 全部时间以 UTC 存储，显示时区可在 UTC-12:00 至 UTC+14:00 间按 15 分钟调整。
- 局刷/全刷调度，连按翻页合并；按页面类型分策略休眠，休眠与低电保护前强制落盘。

**Web 管理台**
- 仅在「传书」模式开启 Wi-Fi：优先连接已保存的 STA 网络并 SNTP 校时，失败则开启 WPA2 热点 `InkSlip`（屏幕显示二维码）。
- 随机 6 位 PIN 认证；支持文件上传与管理、字库切换、设备设置、时间与天气同步、网页 OTA。
- 上传前逐本预览 TXT，可选 GBK、GB18030、Big5 等源编码，由浏览器分块转为 UTF-8，也可原样上传。
- 单文件 Preact SPA，约 49 KiB gzip，完全离线。

**可移植与可测试**
- `firmware/lib/` 为不含 Arduino / 芯片头文件的纯 C++17，经 `hal_if`、`platform`、`boards` 三层隔离硬件差异。
- 82 项 Unity 单元测试（`native_test`）与浏览器交互模拟器（`native_sim`）可直接在 PC 运行。

## 平台支持

| PlatformIO 环境 | 芯片 | 板型 | 编译 | 实机 |
|---|---|---|---|---|
| `esp8266` | ESP8266EX，160 MHz，80 KB RAM，4 MiB Flash | `esp8266_gdem029a01` | 通过 | 已验证 |
| `esp32` | ESP32 | `esp32_generic`（引脚未分配） | 通过 | 未验证 |
| `esp32c3` | ESP32-C3 | `esp32c3_generic`（引脚未分配） | 通过 | 未验证 |
| `esp32s3` | ESP32-S3 | `esp32s3_generic`（引脚未分配） | 通过 | 未验证 |
| `native_test` / `native_sim` | PC | `native_sim` | 通过 | PC 回归 |

ESP32 系列通用板型不虚构引脚。适配具体开发板与墨水屏见 [firmware/PORTING.md](firmware/PORTING.md)。

### ESP8266 参考硬件

| 项目 | 规格 |
|---|---|
| 墨水屏 | GDEM029A01（IL3820 / SSD1608），原生 128x296，逻辑横屏 296x128 |
| 按键 | 左键 RST；中键 `GPIO0`；右键 `GPIO3`（V2.41+）或 `GPIO5`（V2.3x），自动识别 |
| 存储 | MicroSD（FAT32，阅读期只读）+ LittleFS（约 2 MiB，`4M2M` 布局） |
| 可选外设 | RTC（`0x32`）、SHT3x（`0x44` / `0x45`）、A0 电池分压 |

## 按键

三段式按键，25 ms 消抖，所有页面的导航方式一致。

| 按键 | 短按 `< 0.5 s` | 长按 `0.5-2 s` | 长按 `>= 2 s` |
|---|---|---|---|
| 中键 | 上一项 / 上一页 | 返回 / 关闭菜单 / 进书库 | 返回模式选择页 |
| 右键 | 下一项 / 下一页 | 确认 / 打开阅读菜单 | 执行快捷动作（休眠 / 传书 / 全刷，可配置） |
| 左键 | 硬件复位 / 深睡唤醒 | - | - |

## 快速开始

依赖：Python 3.10-3.13、[PlatformIO](https://platformio.org/)、Pillow（构建时生成内嵌字库）。可选：本地 `g++`（PC 测试与模拟器）、Node.js 20+（仅修改 `web/` 时需要）。

```bash
pip install -U platformio pillow
cd firmware

pio run -e esp8266                 # 编译，输出 .pio/build/esp8266/firmware.bin
pio run -e esp8266 -t upload       # 烧录，可加 --upload-port 指定串口
pio run -e esp32 -e esp32c3 -e esp32s3   # 编译 ESP32 系列基线
```

### 测试与模拟器

```bash
cd firmware
pio test -e native_test
pio run -e native_sim
python ../tools/check_sim.py .pio/build/native_sim/program   # Windows 为 program.exe

python ../tools/sim_server.py --port 8765   # 浏览器打开 http://127.0.0.1:8765
```

模拟器支持 1x / 2x / 3x 缩放、脏矩形高亮与 PNG 导出。

### 自定义字库（`.rfnt`）

用 `tools/gen_rfnt.py` 把 TTF / TTC 转成 `.rfnt`，再通过网页「书库与字库 → 点阵字库」上传并启用，或直接复制到 SD 卡 `/fonts/`。内置闪存与 SD 卡中的字库请使用不同文件名。外部字库只影响正文，缺字时由内置字库补齐；选 12 px 可显示原始 Fusion Pixel 点阵。

```bash
# 1-bit 锐利点阵（适合带内嵌点阵的宋体 / 黑体）
python tools/gen_rfnt.py --font /path/to/simsun.ttc --size 16 --out song16.rfnt

# 2x 超采样阈值模式（适合现代无衬线 / 细体）
python tools/gen_rfnt.py --font /path/to/font.ttf --size 16 --mode aa --threshold 85 --out custom16.rfnt
```

### 修改 Web 管理台

`firmware/src/drivers/web_ui_html.h` 已包含预构建资源，只编译固件无需 npm。修改 `web/` 后：

```bash
cd web
npm install
npm run typecheck
npm test
npm run build:fw
cd ..
node tools/check_web.mjs
```

## 仓库结构

```text
InkSlip/
├── .github/workflows/ci.yml   # CI：单元测试、模拟器回归、Web 校验、各平台构建
├── firmware/                  # PlatformIO 固件工程
│   ├── lib/                   # 纯 C++17 核心：hal_if / gfx / input / reader / refresh / services / ui
│   ├── src/platform/          # 芯片 HAL（ESP8266、ESP32 系列）
│   ├── src/boards/            # 板型配置（引脚、屏幕、外设能力）
│   ├── src/drivers/           # 设备驱动与 Web 服务
│   ├── partitions/            # ESP32 系列分区表
│   └── test/                  # Unity 单元测试
├── web/                       # Preact + TypeScript + Vite 管理台
├── tools/                     # 模拟器、回归脚本、字库与本地化生成工具
└── locales/                   # 界面文案
```

## 资源占用（ESP8266 `4M2M`）

`v0.1.0-alpha.2-dev` 当前构建使用 1,004,847 B 程序区和 55,304 B 静态 RAM，Web gzip 为 49,831 B。[各平台构建数据](firmware/README.md#构建与资源占用)与[编码基准及实机验收清单](firmware/ENCODING.md)可用于复测。

### 历史测量

| 指标 | 数值 |
|---|---|
| Flash（程序区） | 985,903 / 1,044,464 B（94.4%） |
| 静态 RAM | 59,408 / 81,920 B（72.5%），含 4,736 B 单色帧缓冲 |
| 内嵌 Web SPA | 44,972 B（gzip），存于 `PROGMEM` |

上表保留 `v0.1.0-alpha.1` 开发期间的历史测量，归档提交的实测值见 [CHANGELOG](CHANGELOG.md)，各平台完整数据见 [firmware/README.md](firmware/README.md#构建与资源占用)。

## 文档

- [firmware/README.md](firmware/README.md)：固件架构、设备行为、配置格式、时钟与时区、实机验收
- [firmware/PORTING.md](firmware/PORTING.md)：分层架构与新开发板 / 墨水屏移植指南
- [web/README.md](web/README.md)：管理台开发、Mock API、真机代理

## 许可与致谢

自研源码使用 [MIT License](LICENSE)。依赖组件遵循各自许可证：

- [GxEPD2](https://github.com/ZinggJM/GxEPD2)（GPLv3）：分发链接了 GxEPD2 的预编译固件时，组合产物须遵循 GPLv3。
- [Adafruit GFX Library](https://github.com/adafruit/Adafruit-GFX-Library)（BSD）
- [Lucide Icons](https://lucide.dev/)（ISC，见 [LUCIDE-LICENSE.txt](firmware/lib/ui/LUCIDE-LICENSE.txt)）
- [Preact](https://preactjs.com/)（MIT）
- [Fusion Pixel Font](https://github.com/TakWolf/fusion-pixel-font)（OFL，见 [tools/fonts/fusion-pixel/](tools/fonts/fusion-pixel/)）

感谢「甘草酸不酸 2.9 寸墨水屏阅读器」项目及社区：[开源硬件（立创开源广场）](https://oshwhub.com/jie326513988/SDka-mo-shui-ping-yue-du-qi)、[原版软件仓库（Gitee）](https://gitee.com/Lichengjiez/weather-ink-screen)。

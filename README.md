# InkSlip v2

InkSlip 是为甘草酸不酸 2.9 寸墨水屏阅读器开发的开源固件。主目标是 ESP8266、GDEM029A01 面板和 IL3820 控制器。可以从内部闪存或 MicroSD 流式阅读 TXT，保存进度和书签，查看农历时钟、温湿度和已同步的天气。没有设备也能用同一套 C++17 运行时生成界面预览。

| 首页 | 阅读菜单 | 时钟与天气 |
| :---: | :---: | :---: |
| ![文件、时钟、天气、传书、设置和底部续读条](docs/images/launcher_296x128.png) | ![样书上方显示正文，底部打开五项阅读菜单](docs/images/reader_menu_296x128.png) | ![时钟、农历和室内外温度](docs/images/clock_296x128.png) |

以上为 296×128 模拟器画面，时间、温度和电量均为样例数据。

**当前分支处于开发期。** v2 的配置、存储布局和接口与 v0.1 不兼容。旧机升级前请先做整片备份，保留原始书籍和字库。普通固件升级不会安装资源镜像。

| 想做什么 | 从这里开始 |
| --- | --- |
| 用按键开书、续读、设置待机画面 | [设备使用指南](docs/user-guide.md) |
| 首次安装、保留数据升级或回滚 | [ESP8266 部署与恢复](docs/deployment.md) |
| 制作或更换外置字库 | [Fusion Pixel 与 RFNT](tools/fonts/fusion-pixel/README.md) |
| 连接传书模式、配对、读写文件或配置 | [HTTP API v2](docs/api.md) |
| 搭建环境、跑测试、生成资源、检查预算 | [开发与验证](docs/development.md) |
| 按日常收益与 ESP8266 开销安排开发、复测 | [23 项执行清单](docs/roadmap.md) |
| 理解模块边界和设计依据 | [架构蓝图](docs/architecture-v2.md) / [决策索引](docs/adr/README.md) / [术语表](GLOSSARY.md) |
| 确认哪些行为在板上测过 | [实机验证与历史记录](docs/hardware-validation.md) |

## 在电脑上打开样书

在仓库根目录运行以下命令。需要 Python、支持 C++17 的 `g++` 和可用的网络以便 PlatformIO 首次安装工具。Windows 使用 PowerShell 7 和 MinGW-w64。

```sh
python -m pip install platformio pillow
cd firmware
python -m platformio run -e native_sim
```

在同一个 `firmware/` 目录中，按系统选择一条命令。四次确认依次进入文件浏览、`/books`、样书操作菜单和正文。

**Windows**

```powershell
.pio/build/native_sim/program.exe --viewport 296x128 --script "confirm,confirm,confirm,confirm" --out reader.pbm
```

**Linux / macOS**

```sh
./.pio/build/native_sim/program --viewport 296x128 --script "confirm,confirm,confirm,confirm" --out reader.pbm
```

最后一行 JSON 中的 `activeApp` 应为 `1`。用支持 PBM 的查看器打开 `reader.pbm`。要看阅读菜单，再加一次 `confirm`。更多动作和双分辨率回归见[模拟器说明](docs/development.md#模拟器)。

## 平台与功能边界

| 目标 | 当前范围 |
| --- | --- |
| `esp8266` | 296×128，已有 015-03-A7-OTA 单板阅读、翻页、拔卡和唤醒记录。两个右键版本、驱动修复后复测和功耗验收仍有缺项 |
| `esp32c3`、`esp32`、`esp32s3` | 通用编译目标。C3 为 296×128，其余为 400×300。尚未为具体板卡分配屏幕、按键和传感器引脚 |
| `native_test`、`native_sim` | 主机单元测试与脚本式模拟器。模拟器使用内存文件系统和样例数据，每次启动重置 |
| 无线传书 | 已有 AP / STA、配对、AP 强制门户认证、HTTP 处理与离线 Web 管理台，管理台随固件内嵌并由 `GET /` 提供，端到端实机验证待完成。ESP8266 的 OTA 已禁用，升级请走串口 |

## 参与开发与许可

提交前请阅读[仓库约定](AGENTS.md)并执行与改动相关的[检查](docs/development.md)。项目代码采用 [MIT 许可](LICENSE)。字库及其上游声明见[字体说明](tools/fonts/fusion-pixel/README.md)，图标声明见 [Lucide 许可](firmware/lib/gfx/LUCIDE-LICENSE.txt)。

# InkSlip v2

InkSlip 是为甘草酸不酸 2.9 寸墨水屏阅读器开发的开源固件，主目标为 ESP8266 + GDEM029A01（IL3820）。支持从内部闪存或 MicroSD 流式阅读 TXT、保存进度与书签、查看农历时钟/温湿度/天气，并通过内嵌离线 Web 控制台无线传书。无硬件时可用同一套 C++17 运行时在电脑上生成界面预览。

| 首页 | 阅读菜单 | 时钟 |
| :---: | :---: | :---: |
| ![文件、时钟、天气、传书、设置与底部续读条](docs/images/launcher_296x128.png) | ![正文上方与底部六项阅读菜单（20×20 统一图标）](docs/images/reader_menu_296x128.png) | ![时钟、农历与室内外温湿度](docs/images/clock_296x128.png) |

| 天气 | 阅读正文 | 无线传书 |
| :---: | :---: | :---: |
| ![当前天气、三日预报、风力降水与室内温湿度](docs/images/weather_296x128.png) | ![TXT 正文分页阅读与顶部状态栏](docs/images/reader_296x128.png) | ![传书模式 AP 信息、Pairing PIN 与配对二维码](docs/images/transfer_296x128.png) |

> 以上为 296×128 模拟器输出（样例数据）。**当前分支处于开发期**：v2 的配置、存储布局与接口均不兼容 v0.1，旧机升级前请先做整片备份；普通固件升级不会安装资源镜像。

## 文档导航

| 需求 | 文档 |
| --- | --- |
| 按键操作、导入书籍、阅读菜单、时钟与待机 | [设备使用指南](docs/user-guide.md) |
| 首次安装、保留数据升级、整片备份与回滚 | [ESP8266 部署与恢复](docs/deployment.md) |
| 传书模式配对、HTTP 接口与配置字段 | [HTTP API](docs/api.md) |
| 制作或更换外置 `.rfnt` 字库 | [字库说明](tools/fonts/fusion-pixel/README.md) |
| 搭建环境、代码生成、单测、模拟器与预算检查 | [开发与验证](docs/development.md) |
| 模块边界、运行时约束与资源预算 | [架构蓝图](docs/architecture-v2.md) · [ADR 索引](docs/adr/README.md) · [术语表](GLOSSARY.md) |
| 开发进度与实机验收清单 | [执行清单](docs/roadmap.md) · [实机验证](docs/hardware-validation.md) |

## 快速体验（电脑模拟器）

需 Python 3、C++17 `g++`（Windows 推荐 PowerShell 7 + MinGW-w64）及联网拉取 PlatformIO 工具链：

```sh
python -m pip install platformio pillow
cd firmware
python -m platformio run -e native_sim
```

在 `firmware/` 目录运行以下任一命令（5 次 `confirm` 依次进入：文件 -> 内部存储 -> `/books` -> 样书菜单 -> 打开正文）：

```powershell
# Windows
.pio/build/native_sim/program.exe --viewport 296x128 --script "confirm,confirm,confirm,confirm,confirm" --out reader.pbm
```

```sh
# Linux / macOS
./.pio/build/native_sim/program --viewport 296x128 --script "confirm,confirm,confirm,confirm,confirm" --out reader.pbm
```

末行 JSON 中 `activeApp` 应为 `1`，可用 PBM 查看器打开 `reader.pbm`（再加一次 `confirm` 可预览阅读菜单）。更多命令见[模拟器说明](docs/development.md#模拟器)。

## 平台与状态

| 目标 | 当前状态 |
| --- | --- |
| `esp8266`（296×128） | 已在 015-03-A7-OTA 单板验证基础阅读、翻页、热拔卡与唤醒；两代右键板型、驱动复测与功耗验收待完成 |
| `esp32c3` / `esp32` / `esp32s3` | 通用编译目标（C3 为 296×128，其余为 400×300），尚未适配具体板卡引脚 |
| `native_test` / `native_sim` | 主机单元测试与内存文件系统模拟器（每次启动重置） |
| 无线传书 | 已实现 AP / STA、Wi-Fi 历史、Pairing PIN、AP 强制门户、30 条 HTTP API 与内嵌离线 Web 控制台（`GET /`），端到端实机验证待完成；ESP8266 禁用 OTA，请走串口升级 |

## 参与与许可

提交前请遵守[仓库约定](AGENTS.md)并完成对应的[开发与验证](docs/development.md)检查。代码采用 [MIT 许可](LICENSE)；字库许可见[字库说明](tools/fonts/fusion-pixel/README.md)，图标许可见 [Lucide 许可](firmware/lib/gfx/LUCIDE-LICENSE.txt)。

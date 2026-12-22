# 开发与验证

[项目首页](../README.md) | [架构蓝图](architecture-v2.md) | [ADR 索引](adr/README.md) | [实机验证](hardware-validation.md)

命令默认在仓库根目录执行。使用 PowerShell 7、Bash 或 zsh。构建环境见 [platformio.ini](../firmware/platformio.ini)，自动化范围见 [CI 工作流](../.github/workflows/ci.yml)。

## 环境准备

- Python 和 pip，CI 使用 Python 3.13。建议在虚拟环境中安装依赖。
- 主机测试和模拟器需要支持 C++17 的编译器。Windows 可用 MinGW-w64，确保 `g++` 在 PATH 中。驱动测试可通过 `CXX` 指定编译器。
- 首次构建会下载 PlatformIO 平台和工具链。嵌入式使用 Arduino Core，ESP8266 平台锁定为 `espressif8266@4.2.1`，ESP32 系列为 `espressif32@6.12.0`。
- 检查 Web 控制台时还需 Node.js 和 npm。串口维护工具的额外依赖见[部署与恢复](deployment.md)。

```sh
python -m pip install platformio pillow
python -m platformio --version
g++ --version
```

## 生成文件和契约

| 修改入口 | 更新命令 | 受版本控制的输出 |
| --- | --- | --- |
| [配置](../schema/config.json)、[API](../schema/api.json) | `python tools/gen_schema.py` | `firmware/lib/services/config_generated.{h,cpp}`、`api_contract_generated.h` 和 `web/src/generated/schema.ts` |
| [中文](../locales/zh-CN.json)、[英文](../locales/en.json) | `python tools/gen_i18n.py` | `firmware/lib/services/i18n_generated.{h,cpp}` 和 `web/src/generated/i18n.ts` |
| [字体源](../tools/fonts/fusion-pixel/README.md)、界面文案 | `python tools/gen_builtin_fonts.py --force` | 无。生成的 `firmware/lib/gfx/emergency_font_data.inc` 由 Git 忽略 |

先改输入，再运行对应生成器。将受版本控制的生成文件与输入一起提交。[预构建脚本](../firmware/scripts/gen_assets_pre.py)按需生成 Emergency Font，Schema 和本地化绑定需单独检查。

```sh
python tools/gen_schema.py --check
python tools/gen_i18n.py --check
python tools/gen_builtin_fonts.py --force --rfnt-out tools/fonts/fusion12.rfnt
```

上面的 RFNT 命令复现 CI 使用的 `standard` 字符集，会覆盖同名输出。部署镜像使用 `full`。两种外置资源都不会链接进固件。

`locales/*.json` 中的 `firmware.sampleBook` 是中英文使用指南资源。正文由本地化生成器输出，`fallbackLines` 还会影响应急字库字符集合。它与 `device.py images` 写入的 `/books/welcome.txt` 测试文本、原生模拟器的内存样书分别维护。

## 主机测试

```sh
python tools/test_device.py
python tools/test_drivers.py
cd firmware
python -m platformio test -e native_test
python -m platformio run -e native_sim
```

`test_device.py` 测试维护工具逻辑，不操作串口。`test_drivers.py` 通过模拟 GPIO、SPI、Wire 和文件系统运行 ESP8266 驱动。[Unity 套件](../firmware/test/)覆盖核心与应用，改动局部时可用 `python -m platformio test -e native_test -f test_reader` 快速定位，再运行完整套件。

| 修改范围 | 重点回归 |
| --- | --- |
| `runtime`、`apps` | `test_runtime`、`test_apps`、`test_fault_recovery`。覆盖 Reader 与 Files、Settings、TransferMode、Overlay 往返，过期事件、容量边界和保存失败 |
| `gfx`、`compositor`、`uikit` | `test_gfx`、`test_compositor_uikit`。检查同一状态和时间下局刷与全绘逐字节相同，覆盖弹窗关闭、Toast 到期和面板超时 |
| `reader`、`vfs` | `test_reader`、`test_vfs`。检查编码边界、文件移动与替换、索引损坏、介质离线和满盘 |
| `core`、`input`、`services`、网络契约 | `test_m0_foundation`、`test_input_services`、`test_net_core`。检查资源上限、按键、UTC、认证、路径策略和序列化 |

## 模拟器

以下在 `firmware/` 中运行。Windows 选择第一条，Linux / macOS 选择第二条。

```sh
python ../tools/check_sim.py .pio/build/native_sim/program.exe
python ../tools/check_sim.py .pio/build/native_sim/program
```

[回归脚本](../tools/check_sim.py)分别运行 296×128 和 400×300，检查 PBM 头和长度、应用编号、墨点数量、界面之间的帧差异、焦点局刷范围和对齐。输出保存在 `.pio/build/native_sim/sim_checks/`，另写 `sim_preview.pbm` 供 CI 上传。脚本没有固定的黄金帧哈希，视觉改动还需查看图像并运行合成器单测。

[项目首页](../README.md)的三张预览分别来自 `launcher_296x128.pbm`、`reader_menu_296x128.pbm` 和 `clock_296x128.pbm`。更新预览时先检查模拟结果，再按原尺寸无损转换成同名 PNG，放入 `docs/images/`。

可用 `--viewport` 指定视口，`--out` 指定 P4 文件，`--script` 传逗号分隔的动作，不加空格。下面两条命令适用于 Windows。

```powershell
./.pio/build/native_sim/program.exe --viewport 400x300 --script "confirm,confirm,confirm,confirm,confirm" --out menu.pbm
./.pio/build/native_sim/program.exe --viewport 296x128 --script "app:clock,confirm" --out weather.pbm
```

- 支持 `prev`、`next`、`confirm`、`back`、`home`。快捷入口有 `app:clock`、`app:weather`、`app:transfer`、`app:settings`。
- `activeApp` 从 0 到 6 依次代表首页、阅读、文件、时钟、天气、传书、设置。浮层打开时仍报告下层应用。
- `flushes` 是提交次数，`lastMode` 为末次刷新模式，`lastDirty` 为 `[x,y,w,h]`。`inkPixels` 与 `frameHash` 用于辅助比较画面。
- 模拟器在[主入口](../firmware/src/main.cpp)的原生分支中初始化样书和天气数据。重跑程序会重建内存文件系统。真实面板、射频、深睡和串口需在板上验证。

## 嵌入式构建与预算

在 `firmware/` 中构建，执行完下面一组命令后回到仓库根目录。

```sh
python -m platformio run -e esp8266
python -m platformio run -e esp32 -e esp32c3 -e esp32s3
cd ..
python tools/check_budget.py esp8266 --check --top 10
python tools/check_budget.py esp32 --check --top 10
python tools/check_budget.py esp32c3 --check --top 10
python tools/check_budget.py esp32s3 --check --top 10
```

确认每个构建成功后再使用对应 `firmware/.pio/build/<env>/firmware.elf` 和 `firmware.bin`。预算工具按 BIN 字节数和 ELF 段检查，数值可能与 PlatformIO 的 Flash 摘要不同。比较修改前后请固定环境、工具链、编译参数和资源输入。另列静态 RAM、运行期堆、最大连续块、栈余量和目标芯片，详见[资源预算](architecture-v2.md#资源预算)。

## Web 控制台

从仓库根目录运行，首次安装依赖使用 `--no-package-lock`，与当前仓库未跟踪锁文件的状态一致。

```sh
npm --prefix web install --no-package-lock
npm --prefix web run typecheck
npm --prefix web test
npm --prefix web run build:fw
node tools/check_web.mjs
```

[package.json](../web/package.json) 提供类型检查、单元测试和固件内嵌构建。`build:fw` 生成离线单文件并更新 `firmware/src/net/web_ui_html.h`；`check_web.mjs` 检查单文件、gzip 预算（< 60 KB）和固件头同步。CI 对 Web 运行上述检查。所有设备请求经 `enqueue()` 串行发送，图标使用 `lucide-preact`。接口联调见 [HTTP API](api.md)。

## 提交前

1. 先查看 `git status --short`、`git diff` 和 `git diff --cached`，保留已有工作。按[仓库约定](../AGENTS.md)选择验证范围，跨平台和 HAL 改动覆盖四个嵌入式目标。
2. 变更持久格式、生命周期或子系统边界时，核对[术语表](../GLOSSARY.md)和 [ADR 索引](adr/README.md)，记录难以撤销的取舍并同步蓝图。不要在历史实测记录上覆盖新数据。
3. 区分构建、测试、模拟与设备结果。未上板的项目写明 `PENDING HARDWARE VALIDATION` 和预期现象。不要提交 `.pio/`、备份、设备身份、配对信息或含凭据的截图。
4. 运行 `git diff --check` 并检查新增文件和本地链接。提交标题使用小写英文类型和范围、中文动词开头的摘要，例如 `docs(firmware): 补充阅读进度恢复说明`。

# 开发与验证

[项目首页](../README.md) | [架构蓝图](architecture-v2.md) | [ADR 索引](adr/README.md) | [实机验证](hardware-validation.md)

除非特别说明，命令均在仓库根目录执行（使用 PowerShell 7、Bash 或 zsh）。构建矩阵见 [platformio.ini](../firmware/platformio.ini)，CI 流程见 [ci.yml](../.github/workflows/ci.yml)。

## 环境准备

- **Python 3**（CI 使用 3.13）+ `platformio` + `pillow`；串口工具另需 `esptool>=5,<6` 和 `pyserial`（见[部署与恢复](deployment.md)）。
- **C++17 编译器**：主机测试与模拟器需 `g++` 在 PATH 中（Windows 推荐 MinGW-w64；驱动测试可通过 `CXX` 指定）。
- **Node.js & npm**：仅 Web 控制台检查与打包需要。
- 嵌入式平台锁定为 `espressif8266@4.2.1` 与 `espressif32@6.12.0`。

```sh
python -m pip install platformio pillow
```

## 代码与资源生成

修改以下输入文件后，须运行对应生成器并将受版本控制的产物一并提交：

| 输入文件 | 生成 / 校验命令 | 产物 |
| --- | --- | --- |
| `schema/config.json`、`schema/api.json` | `python tools/gen_schema.py`（`--check` 校验） | `firmware/lib/services/{config_generated.{h,cpp},api_contract_generated.h}`、`web/src/generated/schema.ts` |
| `locales/zh-CN.json`、`locales/en.json` | `python tools/gen_i18n.py`（`--check` 校验） | `firmware/lib/services/i18n_generated.{h,cpp}`、`web/src/generated/i18n.ts` |
| Lucide SVG / 数字字形定义 | `python tools/gen_ui_assets.py` | `firmware/lib/gfx/icons.{h,cpp}`、`display_numerals.{h,cpp}` |
| 字体源与界面文案 | `python tools/gen_builtin_fonts.py --force` | `firmware/lib/gfx/emergency_font_data.inc`（Git 忽略，编译前由 `gen_assets_pre.py` 按需生成） |

```sh
python tools/gen_schema.py --check
python tools/gen_i18n.py --check
python tools/gen_builtin_fonts.py --force --rfnt-out tools/fonts/fusion12.rfnt
```

> 上述 RFNT 命令生成 CI 所用的 `standard` 字符集；部署镜像使用 `full` 字符集，外置字库均不链接进固件。

## 主机测试

```sh
python tools/test_device.py
python tools/test_drivers.py
cd firmware
python -m platformio test -e native_test
python -m platformio run -e native_sim
```

- `test_device.py` 验证串口部署工具逻辑（不访问串口）；`test_drivers.py` 在模拟外设上测试 ESP8266 驱动。
- 局部回归可用 `python -m platformio test -e native_test -f <suite>` 定位后再跑全套：
  - `runtime` / `apps`：`test_runtime`、`test_apps`、`test_fault_recovery`
  - `gfx` / `compositor` / `uikit`：`test_gfx`、`test_compositor_uikit`（须核对局刷与全绘逐字节一致）
  - `reader` / `vfs`：`test_reader`、`test_vfs`
  - `core` / `input` / `services` / 网络契约：`test_m0_foundation`、`test_input_services`、`test_net_core`

## 模拟器

在 `firmware/` 目录执行双视口回归（296×128 与 400×300）：

```sh
# Windows
python ../tools/check_sim.py .pio/build/native_sim/program.exe
# Linux / macOS
python ../tools/check_sim.py .pio/build/native_sim/program
```

回归输出位于 `.pio/build/native_sim/sim_checks/`（并写入 `sim_preview.pbm`）。README 六张预览图（`docs/images/`）分别由同名前缀的 `launcher_296x128.pbm`、`reader_menu_296x128.pbm`、`clock_296x128.pbm`、`weather_296x128.pbm`、`reader_296x128.pbm` 和 `transfer_296x128.pbm` 无损转 PNG（1-bit 模式）得到。

手动运行单帧脚本（`--viewport`、`--script` 逗号分隔无空格、`--out`）：

```powershell
./.pio/build/native_sim/program.exe --viewport 296x128 --script "confirm,confirm,confirm,confirm,confirm" --out reader.pbm
./.pio/build/native_sim/program.exe --viewport 296x128 --script "app:clock,confirm" --out weather.pbm
```

- **可用指令**：`prev`、`next`、`confirm`、`back`、`home`；快捷跳转 `app:clock`、`app:weather`、`app:transfer`、`app:settings`、`settings:hw`、`settings:sw`。
- **JSON 字段**：`activeApp`（0–6 依次为首页、阅读、文件、时钟、天气、传书、设置）、`flushes`、`lastMode`、`lastDirty`、`inkPixels`、`frameHash`。模拟器使用内存文件系统，每次运行重置。

## 嵌入式构建与资源预算

```sh
cd firmware
python -m platformio run -e esp8266
python -m platformio run -e esp32 -e esp32c3 -e esp32s3
cd ..
python tools/check_budget.py esp8266 --check --top 10
python tools/check_budget.py esp32 --check --top 10
python tools/check_budget.py esp32c3 --check --top 10
python tools/check_budget.py esp32s3 --check --top 10
```

预算脚本基于 `firmware.bin` 字节数与 ELF 段检查门禁，对比前后请保持环境与工具链一致，上限见[架构蓝图](architecture-v2.md#资源预算)。

## Web 控制台

在仓库根目录执行（仓库不跟踪 `package-lock.json`）：

```sh
npm --prefix web install --no-package-lock
npm --prefix web run typecheck
npm --prefix web test
npm --prefix web run build:fw
node tools/check_web.mjs
```

`build:fw` 生成离线单文件并更新 `firmware/src/net/web_ui_html.h`（严禁手改）；`check_web.mjs` 校验单文件内联、gzip < 60 KB 预算及固件头同步。

## 提交前检查

1. 核对 `git status --short` 与 `git diff --check`，按[仓库约定](../AGENTS.md)运行受影响范围的全部检查（HAL / 跨平台改动须覆盖四个嵌入式目标）。
2. 边界、格式或架构取舍变更时同步[术语表](../GLOSSARY.md)、[ADR 索引](adr/README.md)与[架构蓝图](architecture-v2.md)，不覆盖历史实测数据。
3. 报告验证结果时区分 `PASS` / `FAIL` / `BLOCKED` / `NOT RUN` / `PENDING HARDWARE VALIDATION`；切勿提交 `.pio/`、设备备份或含凭据的截图。
4. 提交信息遵循 Conventional Commits：`<type>(<scope>): <中文动词开头的摘要>`（<= 72 字符，无句末标点）。

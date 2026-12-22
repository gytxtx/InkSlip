---
status: accepted
---

# 配置命名规范、Schema v5 迁移与设置信息架构

[ADR-0027](README.md) | [架构蓝图](../architecture-v2.md) | [设备使用](../user-guide.md)

## 背景

v2 早期字段按开发顺序命名，存在同义前缀不一致（`activeFontPath` / `activeUiFontPath`）、布尔字段缺少统一极性（`enableKinsoku`、`wrapAsciiWords`、`showSystemBar`）、缩写不统一（`batteryCalMv`、`sdMaxFreq`、`wifiPass`）以及枚举值含斜杠（`Asia/Shanghai`、`Europe/Berlin`）等问题。设备设置与 Web 控制台的设置分组也不同步，部分多选配置在设备上隐藏为原地循环切换，难以发现和确认当前值。

## 决策

1. **字段命名**
   - 所有配置字段使用 lowerCamelCase，语义按子系统加前缀：`reading*`、`ui*`、`reader*`、`systemBar*`、`clock*`、`sd*`、`wifi*`。
   - 带单位的数值字段以单位结尾：`Px`、`Pages`、`Minutes`、`Seconds`、`Mv`。
   - 所有布尔开关以 `Enabled` 结尾，统一表达“开启即启用”，不再混用 `enable*`、`show*`、裸动词或裸形容词。
   - 路径字段以 `Path` 结尾；网络凭据使用 `Ssid` / `Password`；枚举类型名使用 PascalCase。
   - 枚举值使用小写 snake_case ASCII，不含空格和斜杠：`timeRegion` 取 `fixed`、`shanghai`、`berlin`。`locale` 等有外部标准的字段保留标准写法（如 `zh-CN`）。
   - 生成器 `tools/gen_schema.py` 校验布尔后缀、枚举值格式、分组合法性和 `legacyId` 唯一性。

2. **分组与界面信息架构**
   - Schema 使用固定分组：`reading`、`display`、`time`、`power`、`hardware`、`network`、`system`、`internal`；`internal` 只能承载 `access: internal` 字段。
   - 设备设置保留 5 个根分组以适配 296×128 小屏：阅读与排版、显示与状态栏、时间与时钟、电源与待机、系统与硬件。根列表汇总只显示每组最有代表性的一项当前值。
   - Web 控制台设置分为 7 个页签：阅读与排版、显示与状态栏、时间与时钟、网络与校时、电源与待机、硬件与存储、系统与偏好，与设备分组语义一致。
   - 设备设置中，布尔项直接切换；所有枚举项统一打开 `OptionPicker` 单选；数值项使用 `StepperDialog`；立即动作与确认动作保持独立。Web 设置对数值和文本长度做本地校验，错误显示在字段下方且禁止保存，字段说明放在控件下方。

3. **Schema v5 与兼容迁移**
   - `schemaVersion` 升至 5。`ConfigStore` 接受 v2 至 v5 文件；旧键名通过 schema 中的 `legacyId` 生成的只读 `PROGMEM` 映射表解析，旧枚举别名写入生成的选项表。保存时统一写回 v5 和新键名。
   - HTTP `PATCH /api/config` 只接受新字段名和规范枚举值；旧名称仅在本地配置文件迁移时接受。
   - `Config` 结构体成员名称随字段同步更新，保持所有成员可零初始化并驻留 `.bss`。

| 旧字段 | v5 字段 |
| --- | --- |
| `fontPixelSize` | `readingFontSizePx` |
| `layout` | `readingLayout` |
| `orientation` | `readingOrientation` |
| `enableKinsoku` | `kinsokuEnabled` |
| `wrapAsciiWords` | `asciiWordWrapEnabled` |
| `showSystemBar` | `readerStatusBarEnabled` |
| `activeFontPath` | `readingFontPath` |
| `activeUiFontPath` | `uiFontPath` |
| `autoTurnSeconds` | `autoTurnIntervalSeconds` |
| `fullCleanEveryPages` | `fullCleanIntervalPages` |
| `invertDisplay` | `invertDisplayEnabled` |
| `showBarClock` | `systemBarClockEnabled` |
| `showBarStorage` | `systemBarSdEnabled` |
| `showBarNetwork` | `systemBarNetworkEnabled` |
| `showBarBattery` | `systemBarBatteryEnabled` |
| `timeRegion`（`Asia/Shanghai` / `Europe/Berlin`） | `timeRegion`（`shanghai` / `berlin`） |
| `clock12Hour` | `clock12HourEnabled` |
| `clockMinimal` | `clockMinimalEnabled` |
| `clockCleanMinutes` | `clockFullCleanMinutes` |
| `autoSyncTime` | `autoTimeSyncEnabled` |
| `lowPowerIdle` | `lowPowerIdleEnabled` |
| `batteryCalMv` | `batteryCalibrationMv` |
| `sdMaxFreq` | `sdMaxFrequency` |
| `wifiPass` | `wifiPassword` |

较早的 ADR 中保留的是当时生效的字段名，对应关系以上表为准。

## 备选方案

- **保留旧字段并增加别名接口**：会让配置读写、Web 表单和文档长期存在两套名称，且生成代码和测试无法获得单一真相；改为仅允许本地配置迁移。
- **设备设置继续用原地循环切换枚举**：减少一个弹窗，但用户无法看到可选值，也容易误触改值。
- **Web 设置继续 4 个混合页签**：网络、时间、硬件和电源混在一起，字段增多后查找成本高。

## 影响

- 旧机升级后首份 v2–v4 配置会按新默认值补齐并映射旧键，下一次保存写为 v5；未知键或损坏版本仍走 `.bak` 回退。
- HTTP API 客户端与脚本需改用新字段名和枚举值；本分支仍处于开发期，按[接口文档](../api.md)同步更新。
- ESP8266 Flash 增加一张只读旧键映射表（约 0.6 KB）和少量枚举别名，均位于 `PROGMEM`；静态 RAM 不变，仍由 `check_budget.py` 和实机构建复核。
- 设备设置列表的选项弹窗和 Web 设置校验逻辑成为后续新增配置的默认接入方式。

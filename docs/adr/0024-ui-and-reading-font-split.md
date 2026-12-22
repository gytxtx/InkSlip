---
status: accepted
---

# 分离 UI 字库与阅读字库

[ADR-0024](README.md) | [架构蓝图](../architecture-v2.md) | [ADR-0002](0002-external-full-cjk-font.md) | [ADR-0012](0012-mode-scoped-work-arena.md) | [ADR-0013](0013-resource-budget-and-telemetry.md)

> 本 ADR 中“界面默认保持 Emergency Font”与“界面字库不回退 `/usr/fonts/`”两项由 [ADR-0025](0025-default-ui-external-font.md) 修订：`activeUiFontPath` 为空时先尝试 `/usr/fonts/fusion12.rfnt`，失败或缺字时再回退 Emergency Font。双字库缓存、独立分页身份和常驻工作区决策不变。

## 背景

界面文字与正文排版需要独立选择外置 `.rfnt` 字库。阅读字库仍由 `activeFontPath` 控制，界面默认保持内嵌 Emergency Font，以便缺卡、坏字库或文件读取失败时菜单、配对、错误提示和恢复路径始终可读。ESP8266 的静态 RAM 余量有限，不能为界面再常驻一套 36 槽阅读字库缓存；同时阅读分页的 `fontIdentity` 只能反映正文布局字库，不能随界面字库变化而失效。

## 决策

- 配置使用独立字段 `activeUiFontPath`（空值使用 Emergency Font），保留 `activeFontPath` 表示阅读字库（空值回退 `/usr/fonts/fusion12.rfnt`）。配置 schema 升至 v3；`ConfigStore` 接受 v2，由默认值补齐 `activeUiFontPath`，下次保存写为 v3。
- `AppRuntime` 持有常驻的 `UiFontWorkspace`，包含轻量 `BasicStreamRfntFont<8, 72>` 与 `VfsReadStream`。阅读字库继续由 `ReaderWorkspace` 的 36 槽实例持有，因此同时打开的字库流最多为 2 个，且界面字库不占用模式互斥的 `WorkArena`。
- 主渲染链固定为 `UI External Font (valid) -> Emergency Font`。阅读正文和分页独立构造 `Reading External Font (selected or system default) -> Emergency Font`，不使用 UI 字库；`ReaderWorkspace::fontId` 仅由阅读路径计算，`PageIndex` 因此不受界面字库影响。阅读菜单摘要中的书名、章节等正文用户文本优先阅读字库，再回退 UI 链与 Emergency Font。
- 启动加载配置后以及每次保存或重置配置时重载界面字库。路径未变且加载成功时不重复打开；上次失败后用户再次保存会重试。打开失败、文件损坏或读失败由 `FontRenderer` 回退 Emergency Font。
- 设置页、文件浏览器、`GET /api/fonts`（新增 `activeUiPath`）与 `PUT /api/fonts/active`（`target: reading | ui`，缺省 `reading`）都支持分别选择两种字库。

## 备选方案

- **在 `AppRuntime` 常驻第二套 36 槽 `StreamRfntFont`**：静态 RAM 约增加 3.2 KB，超过 ESP8266 基线预算余量。
- **界面与阅读共用一个字库源**：无法独立切换，并会让界面字库变化触发阅读分页缓存失效或错误回退。
- **界面字库读取失败时退回 `/usr/fonts/`**：缺少用户区字库时仍可显示，但会掩盖坏字库并增加额外 Flash 访问；默认直接使用 Emergency Font 更可预测。

## 影响

- ESP8266 基线构建静态 RAM 从 51,640 B 增至 52,768 B，仍低于 53,248 B 预算上限（余量 480 B）；新增约 1.1 KB 常驻 RAM 已计入 `StaticMemoryLayout::uiFontWorkspaceBytes` 和 `runtimeTotalBytes`。
- 界面字库缓存较小，极端情况下会多于阅读字库的存储访问；切换时延、SD 热拔插和长文本硬件可读性仍需按硬件验证清单记录。
- 配置 v2 可无损加载并在后续保存时升级为 v3；未知或损坏版本仍由现有 `.bak` 回退路径处理。

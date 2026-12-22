---
status: accepted
---

# 1-bit 墨水屏 0px 锐利分割线设计体系与双键交互规范

[ADR-0022](README.md) | [架构蓝图](../architecture-v2.md)

> 此处记录交互设计目标。双键默认持续按右键执行休眠，快捷动作可配置。现有文件删除和恢复语义见[设备使用指南](../user-guide.md)。

## 决策

在不改变 v2 四层 `Compositor`、单帧缓冲、`OverlaySlot`（<= 512 B）、`AppRegistry` 与零堆内存预算的前提下，正式继承并升级 `archive/v0.1` 的 1-bit 墨水屏视觉语言与双键交互模型，全面改造为支持 `296×128`（2.9"）与 `400×300`（4.2"）双分辨率的视口自适应界面体系：

1. **0px 锐利直角与分割线层级**：全系统（`Screen`、`SystemBar`、`Overlay`、`Toast`）统一采用 0px 锐利直角、1 px 实线/点状分割线与整行反色选中态，取消厚重嵌套外框；模态 `Overlay` 使用 3 px 白色护城河 + 2 px 实心黑框 + 可选 16×16 标题图标，`Toast` 使用 0px 反色黑条 + 2 px 白色外护城河。
2. **顶栏与底栏分工**：全局 `SystemBar` 升级为自适应高度（2.9" 18 px / 4.2" 22 px）、内缩底线与 `18×9` 图形电池；移除全局常驻底部 `KeyHintBar`（仅在连接中或空状态等强引导场景内联提示）。`ReaderScreen` 始终禁用 `L1 SystemBar`（`wantsSystemBar() = false`），统一由底部 16 px `ReaderStatusBar` 承载书签/自动翻页微图标、页码/章节、进度条、时间与电量，并由 `showSystemBar` 配置项控制其显隐。
3. **双键优先的扁平交互**：
   - 首页主视角为单排 5 个 `AppModule`（`Files`、`Clock`、`Weather`、`Transfer`、`Settings`，默认聚焦首项 `Files`），底部固定一条带反色 `[阅读]` 徽章的续读条（环形焦点反向一步直达；无最近书籍时保留占位并引导进入 `Files`）。
   - `FilesScreen` 目录 `kConfirm` 直接进入，文件 `kConfirm` 弹出带 16×16 图标的 `ActionSheet`（支持打开、启用字库、恢复已有 `.del` 文件和删除），不再依赖未映射的物理 `kQuick`。
   - `ReaderScreen` 菜单采用横屏底部 5 格 `20×20` 图标条 / 竖屏底部 5 行 `16×16` 图标抽屉；书签与书库 1 步直达，目录（完整可滚动）、跳转与排版（单层原地切换）严格控制在 2 层以内，且全部继承阅读页当前横/竖屏方向。
   - `ClockScreen` 与 `WeatherScreen` 之间按 `kConfirm` 原地互切（`replaceTop`），手动全刷可通过显示设置或配置为全刷的 `kQuickHold` 触发。
4. **双分辨率自适应**：非阅读界面统一横屏自适应，仅 `Reader` 与 `StandbyScreen` 响应横/竖屏设置；`400×300` 视口保持相同骨架并在纵向自然扩展列表行数、续读摘要与 QR 缩放倍率，不另写独立页面。

## 备选方案

- **保留当前 v2 圆角卡片 + 双栏夹心（16 px `SystemBar` + 16 px `KeyHintBar`）+ 3 层纯文字阅读弹窗**：在 1-bit 墨水屏上圆角易锯齿，2.9" 净内容高度仅剩 96 px，且 `Reader` 顶底双栏重复显示时间电量、`OptionPicker` 截断超过 8 章的目录、`FilesScreen` 依赖未映射的 `kQuick` 导致双键无法删除文件。
- **采用高密度 Bento 圆角卡片或另增第二套内嵌中文字号**：额外内嵌字号会侵占 ESP8266 <= 65% 的 Flash 预算，圆角与多框在 296×128 下反而降低可读性与局刷整洁度。
- **为双键引入硬件双键同按组合键触发 `kQuick`**：增加用户记忆负担且受硬件电路限制，不如 `ActionSheet` 稳定普适。

## 影响

- `296×128` 净内容高度由 96 px 提升至 ~110 px，列表与首页不再拥挤，且复用现已编入 `PROGMEM` 的 `20×20`、`16×16`、`12×12` Lucide 图标与大号 `display_numerals`，不增加额外字库 Flash 开销。
- 后续开发与审校需遵循 `ReaderScreen` 不使用 `L1 SystemBar`、而由 `showSystemBar` 控制底部 `ReaderStatusBar` 的约定，避免再次引入顶底双状态栏。
- 落地实现后需同步更新双分辨率 `native_sim` 界面回归测试（`296×128` 与 `400×300`），并校验 `Compositor` 局部重绘与全屏重绘逐字节一致。

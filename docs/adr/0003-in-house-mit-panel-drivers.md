---
status: accepted
---

# 移除 GxEPD2，采用自研 MIT 许可轻量面板驱动

放弃对 `GxEPD2` 与 `Adafruit_GFX` 的依赖，建立极简、可插拔的面板驱动抽象（`IPanel`），按具体控制器 IC（首期 IL3820 / SSD1608）维护薄层 SPI 驱动，同时将 `Canvas` 与 UI 布局升级为分辨率无关的参数化模型。

## Considered Options

- **保留 GxEPD2**：可直接复用社区大量现成屏幕驱动，但带来显著 Flash 体积开销与 GPLv3 传染性许可约束，且 InkSlip 实际已经绕过了其图形层和缓冲层。

## Consequences

- 项目固件彻底回归纯 MIT 许可，消除 GPLv3 组合分发限制。
- 坐标旋转、边框波形与双 RAM 同步规则完全封装在对应面板驱动内，不再泄漏到 `hal_if`。
- 适配新控制器 IC 时需按数据手册编写对应薄层驱动（约 150–250 行）。

---
status: accepted
---

# 按板型参数化的单帧全缓冲 Canvas（不引入分块重绘）

[ADR-0006](README.md) | [架构蓝图](../architecture-v2.md)

## 决策

`Canvas` 改为按板型编译期分辨率（`board::kDisplayWidth` × `board::kDisplayHeight`）分配的 1-bit 单帧全缓冲，UI 与排版全部基于逻辑视口尺寸动态计算；不引入 `GxEPD2` 风格的分块重绘（Paged Drawing）循环。

## 备选方案

- **分块重绘（Paged Drawing）**：可让 80 KB RAM 的 ESP8266 驱动 4.2"/7.5" 大屏，但所有界面与组件都必须支持多次条带重绘，显著增加渲染与脏矩形局刷复杂度。

## 影响

- 渲染管线保持单次绘制与精确 8 px 对齐脏矩形局刷，代码极简且易于测试。
- 屏幕最大分辨率受目标芯片 RAM 约束：ESP8266 板型适配小尺寸墨水屏，4.2" 及以上大屏由 ESP32 系列承载。

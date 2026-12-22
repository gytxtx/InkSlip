---
status: accepted
---

# 零额外显存 Z-Order 分层合成器与静态 Overlay 复用池

[ADR-0008](README.md) | [架构蓝图](../architecture-v2.md)

> 具体所有权由 [ADR-0014](0014-screen-lifecycle-and-arena-ownership.md) 细化。AppRuntime 持有 OverlaySlot，Compositor 借用浮层，ReaderScreen 自行持有阅读菜单。

## 决策

采用类 Wayland 脏区追踪与 DRM 原子提交思想，在共享唯一一份 `Canvas` 帧缓冲的前提下实现 4 层 Z-Order 合成器（`L0 Screen`、`L1 SystemBar`、`L2 Overlay`、`L3 Toast`）；所有通用弹窗由运行时集中持有的单个静态 `OverlaySlot` 按需就地构造，UI Kit 组件统一基于视口 `Rect` 绘制并支持焦点行级局部脏区刷新。

## 备选方案

- **多 Surface 离屏合成器**：为每个图层分配独立像素缓冲，但每多一层就会占用 4.7 KB（2.9"）至 15 KB（4.2"）RAM，超出 ESP8266 内存上限。
- **各 Screen 自行持有弹窗状态与背景重绘逻辑**：导致弹窗与界面强耦合，且静态 RAM 随界面数量线性增长。

## 影响

- 关闭 `Overlay` 或 `Toast` 时，合成器自动按受损矩形重绘下层 `Screen` 并执行单次原子刷屏，业务界面无需管理背景恢复。
- 弹窗内存开销恒定等于最大单个 Dialog，不会随界面增加而膨胀。

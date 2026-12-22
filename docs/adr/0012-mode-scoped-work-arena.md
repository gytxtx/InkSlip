---
status: accepted
---

# 模式感知的互斥静态工作区（WorkArena）

[ADR-0012](README.md) | [架构蓝图](../architecture-v2.md)

> [ADR-0014](0014-screen-lifecycle-and-arena-ownership.md) 细化了所有权。现有界面通过进入、挂起、恢复和退出回调管理工作区。

## 决策

高内存消耗的互斥子系统（阅读器的章节表与外置字库 LRU 缓存、文件浏览的目录项缓存、`TransferMode` 的 HTTP 流式读写缓冲）不各自永久常驻静态 RAM，而是通过 `IAppModule` 的 `onActivate` / `onDeactivate` 生命周期共享同一块静态 `WorkArena`（或按需互斥挂载）；进入 `TransferMode` 时强制卸载阅读与目录缓存，为 ESP8266 Wi-Fi 堆峰值留出最大安全边际。

## 备选方案

- **各模块永久独立常驻静态 RAM**：实现最直接，但在 ESP8266 80 KB DRAM 限制下，随着新增应用模块静态占用线性增长，极易挤压 Wi-Fi/TLS/OTA 运行期堆与 4 KB 栈空间。

## 影响

- 静态 RAM 占用不再随新增应用线性膨胀，为未来扩展功能留出确定性余量。
- 切换到互斥模式（如进入 `TransferMode`）时，阅读缓存会在下次重新进入阅读器时按需恢复，需保证退出前完成 `BookState` 落盘。

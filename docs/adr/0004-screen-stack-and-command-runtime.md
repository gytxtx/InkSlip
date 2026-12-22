---
status: accepted
---

# 零堆静态 Screen 栈与单向 Event/Command 运行时

[ADR-0004](README.md) | [架构蓝图](../architecture-v2.md)

> 当前模拟器运行共享 AppRuntime。脚本实际覆盖的动作和断言见[模拟器说明](../development.md#模拟器)。

## 决策

在 v2 全新架构骨架中，废弃原 `AppController` 巨型类与 `main.cpp` 的全局 `bind*()` / `consume*()` 轮询模式；改为基于静态分配的 `Screen` 栈、只读 `AppState` 视图与定长环形 `CommandQueue` 的统一 `AppRuntime`，PC 模拟器（`native_sim`）与嵌入式设备运行同一份运行时循环。

## 备选方案

- **在旧 `AppController` 基础上增量分文件重构**：旧类的 52 个共享状态字段与 `main.cpp` 的两阶段轮询依然强耦合，难以消除模拟器与真机主循环的分叉。
- **扁平枚举 `switch` 状态机**：略省少量虚表开销，但各界面私有状态容易再次泄漏回单一上帝结构体。

## 影响

- 每个界面与功能模块边界清晰，仅通过 `Event` 输入与 `Command` 输出交互，零动态堆分配。
- `native_sim` 可通过语义动作驱动实际运行时，便于验证跨界面导航和局部刷新。
- 实机已验证的底层硬件时序（总线仲裁、传感器寄存器序列、SD 降频、解码边界测试）作为规格精准迁入新骨架，避免重复踩硬件坑。

---
status: accepted
---

# 单线程协作式分片任务机制与硬件刷新完成边界

[ADR-0016](README.md) | [架构蓝图](../architecture-v2.md)

在不引入 RTOS、线程池或通用协程框架的前提下，为大文件章节扫描、分页索引构建及后续上传/字库校验建立有界分片执行机制，同时在 `IPanel` / `Compositor` 层区分刷新提交与硬件完成边界。

## 决策

1. **轻量协作任务接口（`firmware/lib/core/cooperative_task.h`）**：
   - `ICooperativeTask` 定义 `step(TaskBudget, TaskProgress&)`、`isDone()`、`cancel()` 与 `name()`，零堆分配。
   - `TaskRunner` 在 `AppRuntime` 中维护定长 2 槽位（`.bss` 零初始化安全），每次 `AppRuntime::tick()` 轮转执行一个有界工作片（默认 4,096 单位 / 8 ms 提示），不阻塞按键采样、网络服务与看门狗喂狗。
   - 每个任务绑定创建时的 `ownerScreenGen`；在切屏、退栈、回首页或休眠时自动 `cancelForScreenGen()` / `cancelAll()` 释放资源，彻底避免悬挂后台任务访问已释放的 `WorkArena`。
   - `TaskRunner::hasPendingWork()` 直接接入 `AppRuntime::computePowerPlan()`，有后台分片任务时保持全速运行，任务完成后自动恢复空闲降频。
2. **消除阅读器章节扫描长阻塞**：
   - `ReaderScreen` 不再在用户打开目录时同步调用阻塞式 `ChapterScanner::scanAll()`；改为在开书时注册 `ChapterScanTask` 由 `TaskRunner` 分片推进，每片最多扫描 512 B。打开目录时若尚无章节且扫描仍在进行，则提示扫描进度并继续后台扫描。
3. **区分刷新提交与硬件完成边界**：
   - `core::IPanel` 提供默认同步实现的 `isBusy()` 与 `pollComplete()` 钩子；`Compositor::commit()` 在面板仍忙时直接让出并完整保留 `dirty_` 脏区，绝不覆盖尚未传完的帧缓冲。
   - IL3820 在发送激活命令后释放 `BusGuard`。等待期间保持帧缓冲不变，完成后重新取得总线同步第二 RAM。异步超时也要恢复脏区与刷新调度状态。

## 备选方案

- **在 ESP32 上启用独立后台 FreeRTOS 任务扫描文件**：会破坏 ESP8266 与 ESP32 单套 `AppRuntime` 同构性，并引入共享 `VFS` / `WorkArena` 跨线程锁复杂度。
- **使用 C++20 协程或第三方事件循环库**：超出 C++17 基线并引入动态协程帧堆分配。

## 影响

- `AppRuntime` 保持单线程确定性调度，所有长时间扫描任务均受单 tick 预算约束。
- 新增静态内存开销极小（`TaskRunner` 约 40 B `.bss`）。

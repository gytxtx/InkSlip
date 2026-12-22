---
status: accepted
---

# 零堆核心错误处理与故障恢复策略

[ADR-0015](README.md) | [架构蓝图](../architecture-v2.md)

建立轻量、类型安全、零堆分配、不依赖 C++ 异常的核心错误模型，并统一队列溢出、刷屏失败、总线竞争与存储故障的恢复边界。

## 决策

1. **核心错误模型（`firmware/lib/core/status.h`）**：
   - 定义 11 个机器可读错误码 `core::ErrorCode`：`kOk`、`kInvalidArgument`、`kNotFound`、`kIoError`、`kNoSpace`、`kCorrupted`、`kBusy`、`kTimeout`、`kUnsupported`、`kResourceExhausted`、`kCancelled`。
   - 定义三类严重度 `core::ErrorSeverity`：`kRecoverable`（可恢复/可重试）、`kUserActionRequired`（需用户干预，如清理空间、重插 SD、上传字库）、`kFatal`（不可恢复故障）。
   - `core::Status` 仅占 4 B、可平凡拷贝、零初始化安全；`core::Result<T>` 使用对齐内联存储，零堆分配，不依赖异常。
   - 错误码通过 `errorCodeTag()` 提供稳定英文 ASCII 机器标识，与界面多语言本地化文案严格解耦；不为简单布尔查询函数强行套壳。
2. **有界 `CommandQueue` 溢出策略**：
   - 将 `kSleep`、`kExitTransfer`、`kGoHome`、`kSaveConfig`、`kStorageClear`、`kReboot`、`kPopScreen` 归为关键命令，将 `kShowToast`、`kFullRefresh` 归为可丢弃提示命令。
   - 队列满时递增 `overflowCount_`；若新命令为关键命令，则淘汰队内最旧的可丢弃命令以保全关键状态变更，若无可淘汰项则 `push()` 返回 `false`，调用方需显式处理失败。
3. **刷屏失败与 BUSY 超时恢复**：
   - `PanelIl3820` 在复位时由 `waitBusy()` 限时等待 1,000 ms，刷新激活后由 `pollComplete()` 检查 4,000 ms BUSY 超时；超时时置 `initialized_ = false` 触发下次安全重初始化，并经 RAII `BusGuard` 释放总线回 `kIdle`。
   - `Compositor::commit()` 若收到 `IPanel::flush() == false`，自动恢复提交前的 `dirty_`、`forceFullClean_` 与 `RefreshScheduler` 局刷计数，递增 `flushFailureCount_` 并记录 `ErrorCode::kTimeout`，确保下次刷新重试完整不丢脏区。
4. **阅读介质异常与配置回退**：
   - SD 卡读中拔出或书籍文件消失时，`TextPaginator` 置 `PageLayout::readError`，`ReaderScreen` 显示可恢复提示并保持 `Back` / `Home` 可用。
   - 存储满或主备双副本均损坏时，保留已有有效副本或安全回退至 Schema 默认值，绝不阻塞启动或进入不可操作界面。

## 备选方案

- **启用 C++ 异常（`-fexceptions`）**：在 ESP8266 与 ESP32-C3 上增加显著 Flash 与栈展开表开销，且与 `-fno-exceptions` 编译配置冲突。
- **全局 `errno` 整数**：缺乏类型安全、严重度分类与子系统上下文隔离。

## 影响

- 全部 11 类典型嵌入式异常路径通过 Fake HAL / Mock VFS 注入测试覆盖，验证清理与后续恢复能力。
- 仅增加极小静态与代码体积开销，保持 `firmware/lib/` 零堆零异常。

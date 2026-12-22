---
status: accepted
---

# 界面生命周期、WorkArena 所有权与世代校验

[ADR-0014](README.md) | [架构蓝图](../architecture-v2.md)

> 当前实现还会在切换前通过 `persistTop()` 检查保存结果，并在释放工作区前取消原世代任务。详见[运行时](../../firmware/lib/runtime/app_runtime.cpp)。

明确 `ScreenStack`、`AppRuntime`、`AppRegistry`、`OverlaySlot` 与 `WorkArena` 之间的单向所有权边界与确定性生命周期执行顺序，在零堆分配、无 `shared_ptr` / 引用计数 / DI 容器的前提下消除悬空指针、状态丢失与过期事件串扰。

## 决策

1. **四阶段界面生命周期（`runtime::IScreen`）**：
   - `onEnter(ctx)`：界面首次压栈或被 `replaceScreen()` 替换进入时调用。
   - `onSuspend(ctx)`：上层压入新界面、进入 `TransferMode` 或休眠前调用；释放 `WorkArena` 句柄，但保留界面局部状态（如当前目录、阅读偏移、未落盘标记）。
   - `onResume(ctx)`：上层界面弹出或退出挂起恢复为栈顶时调用；按需重新获取 `WorkArena` 并重建可丢弃缓存（字库、分页索引、目录列表）。
   - `onExit(ctx)`：界面从 `ScreenStack` 永久弹出、替换或 `goHome` 清理时调用；释放工作区并重置界面局部状态。
   - `persistBeforeModeChange(ctx)`：在进入 `TransferMode` 或常规休眠、释放工作区**之前**调用；若关键持久状态（如 `BookState`）落盘失败则返回 `false`，`AppRuntime` 中止模式切换并保留当前可恢复状态与提示，避免静默丢失进度（低电紧急休眠除外）。
2. **明确的状态分层**：
   - **持久状态**：`/etc/config.cfg`、`/var/state/books/*.state`、`weather.bin`、`memo.bin`。
   - **界面局部状态**：驻留在各 `IScreen` 实例内（如 `ReaderScreen::bookPath_`、`currentOffset_`、`progressDirty_`；`FilesScreen::savedDir_`、`savedSelected_`）。
   - **可重建缓存与临时工作区**：全部归属于 `WorkArena`（`TxtDocument`、`PageIndex`、`ChapterScanner`、`StreamRfntFont`、目录项数组、传书 I/O 缓冲）。
3. **确定性切换顺序**：
   - **Push**：校验非空/未满栈（若目标单例已在栈中则先退栈至该层）→ 关闭活跃 `Overlay` → 递增 `activeScreenGen_` → 栈顶 `onSuspend` + 模块 `onDeactivate` → 压栈 → 模块 `onActivate` + 新栈顶 `onEnter` → 同步合成器。
   - **Pop**：校验 `stackDepth > 1` → 关闭 `Overlay` → 递增 `activeScreenGen_` → 栈顶 `onExit` + 模块 `onDeactivate` → 新栈顶模块 `onActivate` + `onResume` → 同步合成器。
   - **Replace**：关闭 `Overlay` → 递增 `activeScreenGen_` → 原栈顶 `onExit` + `onDeactivate` → 替换槽位 → 新栈顶 `onActivate` + `onEnter`。
   - **GoHome**：关闭 `Overlay` → 递增 `activeScreenGen_` → 自顶向下对 `stack[1..top]` 依次 `onExit` + `onDeactivate` → `stack[0]` 执行 `onActivate` + `onResume`。
   - **Open / Close Overlay**：**不**触发下层 `Screen` 的 `onSuspend` / `onResume`，**不**释放 `WorkArena`；打开时绑定 `overlayOwnerGen_ = activeScreenGen_`，关闭投递 `DialogResultEvent` 时携带 `targetScreenGen`。
   - **Enter / Leave TransferMode**：先调用 `persistBeforeModeChange` → 成功后压入 `TransferScreen`（释放原工作区并独占 `TransferWorkspace`）；按返回退出 `TransferMode` 时弹出 `TransferScreen` 恢复原界面，按 `Home` 时先退出 `TransferMode` 再回到首页。
4. **`WorkArena` 单一所有权与世代句柄（`ArenaHandle<T>`）**：
   - `WorkArena` 记录当前 `mode_`、`owner_`（`core::AppId`）与单调递增 `generation_`；每次切换工作区前显式调用旧对象析构函数后再 placement `new`（单元测试构建在释放时以 `0xDD` 覆写存储以立即暴露野指针）。
   - 界面仅持有 `ArenaHandle<T>{mode, generation}` 并通过 `arena.resolve(handle)` 访问工作区；失效句柄必返回 `nullptr`，且旧持有者调用 `arena.release(handle)` 不会误释放新持有者的工作区。
5. **过期事件拦截与栈边界保护**：
   - `AppRuntime` 对任何 `targetScreenGen != 0 && targetScreenGen != activeScreenGen_` 的 `DialogResultEvent` 直接丢弃并累加 `staleEventsDropped_`。
   - `ScreenStack` 满栈或空/底层弹出失败时保持原栈与图层绑定完整，不产生悬空指针或不可操作界面。

## 备选方案

- **仅保留 `onEnter` / `onExit`**：无法区分“临时压入设置/文件页”与“永久退出界面”，导致每次打开设置或文件浏览器都丢失界面局部上下文。
- **使用 `std::shared_ptr` 管理工作区与回调生命周期**：引入控制块动态堆分配与原子计数开销，违背零堆核心铁律。

## 影响

- `Reader <-> Files / Settings / Transfer / Overlay` 全路径往返具备确定性资源释放与恢复语义。
- 界面不再持有裸 `WorkArena` 内部指针，跨模式悬空访问在运行期被世代校验阻断。

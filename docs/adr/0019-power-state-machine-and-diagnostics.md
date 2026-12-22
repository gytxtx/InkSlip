---
status: accepted
---

# 电源状态机、深睡收尾序列与轻量运行诊断

[ADR-0019](README.md) | [架构蓝图](../architecture-v2.md)

> 实际返回的诊断字段见 [systemInfo](../../schema/api.json)，更多水位和复位观察见[单板记录](../hardware-validation.md)。

确立显式电源状态机、深睡前硬件与状态收尾序列、深睡唤醒无 RAM 依赖恢复原则以及零 Flash 磨损的轻量运行诊断快照。

## 决策

1. **显式电源状态机（`services::PowerState`）**：
   - 状态集合：`kActive`（活跃交互/后台任务运行）→ `kIdle`（空闲降频 80 MHz 与拉长轮询间隔）→ `kTransfer`（Wi-Fi 与 HTTP 传书服务活跃）→ `kPreparingSleep`（执行落盘与外设收尾）→ `kDeepSleep`（芯片深睡）。
2. **深睡前确定性收尾序列**：
   - **运行时层（`AppRuntime::prepareForSleep`）**：
     1. 置状态为 `kPreparingSleep`。
     2. 调用当前界面 `persistBeforeModeChange()` 落盘阅读进度与书签；常规/空闲休眠下若落盘失败则中止休眠并恢复 `kActive` 状态提示重试（`kLowBattery` 低电紧急休眠除外）。
     3. 取消全部协作后台任务（`tasks_.cancelAll()`）。
     4. 调用栈顶界面 `onSuspend()` 与模块 `onDeactivate()`，释放 `WorkArena` 及活动流引用。
     5. 在 `kPreparingSleep` 调用硬件收尾，只有成功或低电量紧急兜底才进入深睡。普通休眠或 StorageClear 收尾失败时终止 TransferMode，恢复可用 Screen、重建工作区、全刷并提示重试。
   - **硬件层（`main.cpp::handleSleep`）**：
     1. 关闭 Wi-Fi / 网络服务（`platform::stopNetwork()`）。
     2. 取消未完成的上传并等待共享按键释放和已有刷新完成，限制等待时间。
     3. 渲染 `StandbyScreen` 或 StorageClear 白屏，限时刷屏并检查面板休眠命令提交结果。成功后卸载 MicroSD，确保失败恢复时仍可读取书籍。
     4. 确保共享总线回到 `kIdle`（`gBus.release()`）。
     5. 进入芯片深度休眠（`platform::deepSleepForever()`）。
3. **深睡唤醒恢复原则**：
   - 严禁假设 ESP8266 深睡唤醒后普通 DRAM 数据依然有效；每次冷启或深睡唤醒均从 LittleFS（`/etc/config.cfg`、`/var/state/books/`、`weather.bin`）与硬件 RTC（UTC）重建状态。
4. **轻量只读诊断快照（`services::DiagnosticsSnapshot`）**：
   - 汇总复位原因（`ResetReason`）、构建版本号、运行期堆/栈水位、最近错误码与时间戳、命令队列溢出计数、局刷/全刷次数与面板故障次数。
   - 全部诊断计数仅驻留 RAM（无周期性 Flash 日志写入），可通过串口启动摘要或 M3 的 `GET /api/system` 按需读取。

## 备选方案

- **将运行日志周期写入 LittleFS**：在 ESP8266 小容量 Flash 上显著加剧磨损并拖慢翻页响应。
- **依赖 ESP8266 RTC User Memory 保存阅读上下文**：容量仅 512 B 且断电丢失，仍需完整 LittleFS 持久化路径，维护两套恢复逻辑徒增复杂度。

## 影响

- 深睡前状态落盘与硬件收尾顺序明确可测；唤醒路径与冷启动完全一致。
- 诊断支持几乎零额外静态内存开销（复用现有运行时计数器，仅新增复位原因字段）。

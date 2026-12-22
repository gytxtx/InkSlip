---
status: accepted
---

# 资源预算分层、.bss 强制校验与轻量运行时遥测

[ADR-0013](README.md) | [架构蓝图](../architecture-v2.md)

> 构建门槛和设备测量应分别记录。部分 ESP8266 单板数据见[硬件记录](../hardware-validation.md)。

为避免 ESP8266（80 KB DRAM、4 KB 系统栈）与 ESP32 系列在功能演进过程中出现静默内存膨胀或大缓冲误落 `.data` 浪费 Flash，建立按 Capability Profile 分层的可复现资源预算体系与平台无关的轻量遥测接口。

## 决策

1. **三档编译期资源预算（`firmware/lib/core/resource_budget.h`）**：
   - `kBaseline8266`（296×128，1,044,464 B 程序区上限，80 KB DRAM，4 KB 栈）：Flash 上限 <= 65%（678,900 B），静态 RAM 上限 <= 65%（53,248 B，为 4 KB 栈与 Wi-Fi/HTTP 堆预留 >= 28 KB 边际），单帧缓冲 <= 4,736 B，`WorkArena` <= 8,704 B，`OverlaySlot` <= 512 B，`CommandQueue<8>` <= 1,280 B，单局部栈缓冲 <= 256 B。
   - `kCompactEsp32`（296×128，ESP32-C3，4 MB 双 OTA）：Flash 上限 <= 70%（1,055,130 B），静态 RAM 上限 <= 35%（114,688 B）。
   - `kLargeEsp32`（400×300，ESP32 / ESP32-S3，4 MB 双 OTA）：Flash 上限 <= 70%，静态 RAM 上限 <= 35%，单帧缓冲 <= 15,000 B。
2. **互斥 `WorkArena` 单次计量**：
   - `AppRuntime::staticMemoryLayout()` 直接基于 `sizeof(...)` 输出静态内存分布，`WorkArena` 仅按其最大单个互斥居民（当前为 `ReaderWorkspace`）计入一次，绝不将 `ReaderWorkspace`、`FilesWorkspace` 与 `TransferWorkspace` 重复累加。
3. **强制 `.bss` 零初始化与 CI 门禁（`tools/check_budget.py`）**：
   - `Compositor` 内嵌的 `SystemBar` 与 `Toast` 采用非虚值类型且全零默认初始化，`RefreshScheduler` 与 `AppState` 采用全零默认初始化，确保全局 `gRuntime` 完整落入 `.bss` 而非 `.data`（避免 ~10.6 KB Flash 无效初始化镜像）。
   - CI 在每次嵌入式构建后运行 `tools/check_budget.py <env> --check`，同时校验 Flash 上限、静态 RAM 上限及 ESP8266 `.data` 段不得出现 > 1,024 B 的大型对象。
4. **轻量运行时遥测接口（`core::IResourceTelemetry`）**：
   - 通过窄接口按 `RuntimePhase`（`Boot` / `Idle` / `Reading` / `Files` / `Transfer` / `Ota`）上报 `freeHeapBytes`、`largestFreeBlockBytes`、`minFreeHeapBytes` 与 `stackHeadroomBytes`，核心层零芯片头文件、零动态堆分配。
   - 运行期真实堆/栈安全阈值须结合实机测量结果（`PENDING HARDWARE VALIDATION`）标定，不在未上板前凭空编造。

## 备选方案

- **仅依赖 PlatformIO 最终百分比输出**：无法识别 `.data` vs `.bss` 异常放置，也无法在 CI 中按目标配置回归门禁。
- **在 `firmware/lib/` 内直接调用 `ESP.getFreeHeap()`**：破坏纯平台无关与零芯片头文件约束。

## 影响

- `esp8266` 的 `gRuntime` 从 `.data` 迁移至 `.bss` 后立即节省约 10.6 KB Flash。
- 所有关键固定容量结构具备编译期 `static_assert` 与 CI 链接产物双层保护。

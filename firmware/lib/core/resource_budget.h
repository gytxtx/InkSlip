#pragma once

#include <cstddef>
#include <cstdint>
#include "types.h"

namespace core {

// Compile-time Capability Profile tiers (ADR-0001, ADR-0013).
enum class CapabilityProfile : uint8_t {
    kBaseline8266 = 0,  // ESP8266 80 KB DRAM, 4 KB stack, 296x128 panel
    kCompactEsp32 = 1,  // ESP32-C3 / 296x128 panel, 320 KB DRAM
    kLargeEsp32 = 2,    // ESP32 / ESP32-S3 / 400x300+ panel, 320 KB DRAM
};

// Runtime operating phases for memory telemetry & hardware validation (ADR-0013).
enum class RuntimePhase : uint8_t {
    kBoot = 0,
    kIdle = 1,
    kReading = 2,
    kFiles = 3,
    kTransfer = 4,
    kOta = 5,
};

// Compile-time Flash / static RAM / stack budgets per Capability Profile.
struct ProfileBudget {
    CapabilityProfile profile;
    uint32_t flashLimitBytes;
    uint32_t flashTargetCeilingBytes;
    uint32_t dramLimitBytes;
    uint32_t staticRamCeilingBytes;
    uint16_t maxStackLocalBufBytes;
    uint16_t maxFramebufferBytes;
    uint16_t maxWorkArenaBytes;
    uint16_t maxOverlaySlotBytes;
    uint16_t maxCommandQueueBytes;
};

inline constexpr ProfileBudget kBudgetBaseline8266 = {
    CapabilityProfile::kBaseline8266,
    1044464u,  // 4m2m usable sketch slot
    678900u,   // <= 65% Flash
    81920u,    // 80 KB DRAM
    53248u,    // <= 65% static RAM (leaves >= 28 KB for 4 KB stack + Wi-Fi/HTTP heap)
    256u,      // 4 KB stack local buffer cap (ADR-0011)
    4736u,     // 296x128 1-bit single framebuffer
    8704u,     // WorkArena max(Reader, Files, Transfer)
    512u,      // OverlaySlot max single Dialog
    1280u,     // CommandQueue<8>
};

inline constexpr ProfileBudget kBudgetCompactEsp32 = {
    CapabilityProfile::kCompactEsp32,
    1507328u,  // 4 MB dual-OTA slot
    1055130u,  // <= 70% Flash
    327680u,   // 320 KB DRAM
    114688u,   // <= 35% static RAM
    256u,
    4736u,
    8704u,
    512u,
    1280u,
};

inline constexpr ProfileBudget kBudgetLargeEsp32 = {
    CapabilityProfile::kLargeEsp32,
    1507328u,  // 4 MB dual-OTA slot
    1055130u,  // <= 70% Flash
    327680u,   // 320 KB DRAM
    114688u,   // <= 35% static RAM
    256u,
    15000u,    // 400x300 1-bit single framebuffer
    8704u,
    512u,
    1280u,
};

// Reproducible static memory breakdown built directly from sizeof(...) (ADR-0013).
// WorkArena is counted ONCE in runtimeTotalBytes; individual exclusive workspaces
// (readerWorkspaceBytes, filesWorkspaceBytes, transferWorkspaceBytes) are reported
// separately for capacity visibility and MUST NOT be summed on top of workArenaBytes.
struct StaticMemoryLayout {
    size_t framebufferBytes;
    size_t runtimeTotalBytes;
    size_t screenStackBytes;
    size_t overlaySlotBytes;
    size_t commandQueueBytes;
    size_t appStateBytes;
    size_t configBytes;
    size_t compositorBytes;
    size_t workArenaBytes;
    // Exclusive inhabitants sharing workArenaBytes (do NOT add to runtimeTotalBytes):
    size_t readerWorkspaceBytes;
    size_t filesWorkspaceBytes;
    size_t transferWorkspaceBytes;
    // Sub-components inside ReaderWorkspace (informational breakdown):
    size_t fontCacheBytes;
    size_t pageIndexBytes;
    size_t chapterTableBytes;
    // Permanent compact UI font source (inside AppRuntime, separate from ReaderWorkspace):
    size_t uiFontWorkspaceBytes;
};

// Lightweight, zero-heap runtime memory & headroom snapshot (platform-independent).
struct RuntimeMemoryTelemetry {
    RuntimePhase phase;
    bool heapValid;
    bool stackValid;
    uint8_t reserved;
    uint32_t freeHeapBytes;
    uint32_t largestFreeBlockBytes;
    uint32_t minFreeHeapBytes;
    uint32_t stackHeadroomBytes;
};

// Narrow platform-independent seam for runtime resource telemetry (ADR-0013).
class IResourceTelemetry {
public:
    virtual ~IResourceTelemetry() = default;
    virtual RuntimeMemoryTelemetry sample(RuntimePhase phase) const = 0;
};

}  // namespace core

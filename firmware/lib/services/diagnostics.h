#pragma once

#include <cstdint>
#include "resource_budget.h"
#include "status.h"

namespace runtime {

// Static board/platform identity populated by main.cpp (or native_sim).
// String pointers reference PROGMEM / static storage (copy with INKSLIP_PGM_STRNCPY
// before formatting so PROGMEM text is never passed to RAM-only snprintf/font paths).
struct BoardInfo {
    const char* boardName = "";
    const char* mcuName = "";
    const char* panelDriver = "";
    const char* buildTime = "";
    uint32_t flashBytes = 0u;
    uint32_t flashSpeedHz = 0u;
    uint16_t cpuFreqMhz = 0u;
    uint16_t panelWidth = 0u;
    uint16_t panelHeight = 0u;
    uint16_t panelPhysWidth = 0u;
    uint16_t panelPhysHeight = 0u;
    uint8_t hwFeatures = 0u;  // bitmask of HwFeature below
};

enum HwFeature : uint8_t {
    kHwSdSlot = 1u << 0,
    kHwRtc = 1u << 1,
    kHwTempHumi = 1u << 2,
    kHwBatteryAdc = 1u << 3,
};

}  // namespace runtime

namespace services {

// Platform-independent reset cause mapped by platform HAL (ADR-0019).
enum class ResetReason : uint8_t {
    kUnknown = 0,
    kPowerOn = 1,
    kDeepSleepWake = 2,
    kSoftwareReset = 3,
    kWatchdog = 4,
    kException = 5,
    kExternalReset = 6,
};

constexpr const char* resetReasonTag(ResetReason r) {
    switch (r) {
        case ResetReason::kPowerOn: return "power_on";
        case ResetReason::kDeepSleepWake: return "deep_sleep_wake";
        case ResetReason::kSoftwareReset: return "software_reset";
        case ResetReason::kWatchdog: return "watchdog";
        case ResetReason::kException: return "exception";
        case ResetReason::kExternalReset: return "external_reset";
        case ResetReason::kUnknown:
        default: return "unknown";
    }
}

// Lightweight RAM-only runtime diagnostics snapshot (zero heap, zero periodic Flash wear).
struct DiagnosticsSnapshot {
    ResetReason resetReason = ResetReason::kUnknown;
    const char* buildVersion = "2.0.0-m2";
    core::RuntimeMemoryTelemetry memory{};
    core::Status lastError{};
    uint32_t lastErrorMs = 0u;
    uint32_t commandQueueOverflows = 0u;
    uint32_t staleEventsDropped = 0u;
    uint32_t partialRefreshes = 0u;
    uint32_t fullRefreshes = 0u;
    uint32_t panelFailures = 0u;
    uint32_t readingRunSeconds = 0u;
    uint32_t readingRunPages = 0u;
};

}  // namespace services

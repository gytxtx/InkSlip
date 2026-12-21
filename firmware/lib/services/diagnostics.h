#pragma once

#include <cstdint>
#include "resource_budget.h"
#include "status.h"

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

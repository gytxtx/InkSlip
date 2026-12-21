#pragma once

#include <cstdint>
#include "types.h"

namespace services {

// Explicit system power state machine (ADR-0019).
enum class PowerState : uint8_t {
    kActive = 0,
    kIdle = 1,
    kTransfer = 2,
    kPreparingSleep = 3,
    kDeepSleep = 4,
};

constexpr PowerState derivePowerState(bool transferActive, bool preparingSleep,
                                      bool deepSleeping, bool cpuLowPower) {
    if (deepSleeping) return PowerState::kDeepSleep;
    if (preparingSleep) return PowerState::kPreparingSleep;
    if (transferActive) return PowerState::kTransfer;
    return cpuLowPower ? PowerState::kIdle : PowerState::kActive;
}

// Compute idle auto-sleep timeout in ms from the active AppModule's SleepPolicy (ADR-0010).
// Transfer expiry is driven by authenticated HTTP session activity, not button idle time.
constexpr uint32_t idleTimeoutMs(core::SleepPolicy policy, uint16_t autoSleepMinutes) {
    switch (policy) {
        case core::SleepPolicy::kNever:
        case core::SleepPolicy::kDesk:
        case core::SleepPolicy::kTransfer:
            return 0u;
        case core::SleepPolicy::kReader:
            return static_cast<uint32_t>(autoSleepMinutes) * 60000u;
        case core::SleepPolicy::kFiles:
            return static_cast<uint32_t>(autoSleepMinutes < 5u ? autoSleepMinutes : 5u) * 60000u;
        case core::SleepPolicy::kMenu:
        default:
            return static_cast<uint32_t>(autoSleepMinutes < 3u ? autoSleepMinutes : 3u) * 60000u;
    }
}

struct IdlePowerPlan {
    bool cpuLowPower = false;          // Drop MCU clock (e.g. 80 MHz on ESP8266) when idle
    uint16_t pollDelayMs = 10u;        // Button poll cadence (<= 25ms debounce safe)
    uint32_t batteryIntervalMs = 3000u;
    uint32_t clockTickMs = 1000u;
    uint32_t sensorIntervalMs = 30000u;
};

constexpr IdlePowerPlan computeIdlePowerPlan(core::SleepPolicy policy, uint32_t idleMs,
                                             bool lowPowerEnabled, bool wifiActive,
                                             bool bgWorkPending, bool keyDown) {
    if (!lowPowerEnabled || wifiActive || bgWorkPending || keyDown || idleMs < 2000u) {
        return {};
    }
    if (policy == core::SleepPolicy::kDesk) {
        return {
            true,
            25u,
            idleMs >= 10000u ? 15000u : 3000u,
            idleMs >= 5000u ? 3000u : 1000u,
            idleMs >= 60000u ? 60000u : 30000u,
        };
    }
    return {
        true,
        20u,
        idleMs >= 10000u ? 15000u : 3000u,
        idleMs >= 5000u ? 3000u : 1000u,
        30000u,
    };
}

}  // namespace services

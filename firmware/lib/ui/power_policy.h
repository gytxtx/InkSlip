#pragma once
#include <cstdint>
#include "navigation_router.h"

namespace ui {

// The configured reading timeout is also an upper bound for short-lived menus.
// Transfer expiry is driven by authenticated HTTP activity, not by button time.
constexpr uint32_t idleTimeoutMs(PageId page, uint16_t minutes) {
    switch (page) {
        case PageId::kClock:
        case PageId::kWeather:
        case PageId::kTransfer: return 0;
        case PageId::kReader: return minutes * 60000u;
        case PageId::kLibrary: return (minutes < 5 ? minutes : 5) * 60000u;
        default: return (minutes < 3 ? minutes : 3) * 60000u;
    }
}

// Adaptive power plan while the e-ink display holds a static image with zero panel power.
struct IdlePowerPlan {
    bool cpuLowPower = false;          // Drop MCU to 80 MHz when idle
    uint16_t pollDelayMs = 10u;        // Button poll cadence (<=25ms debounce safe)
    uint32_t batteryIntervalMs = 3000u;
    uint32_t clockTickMs = 1000u;
    uint32_t sensorIntervalMs = 30000u;
};

constexpr IdlePowerPlan computeIdlePowerPlan(PageId page, uint32_t idleMs,
                                             bool lowPowerEnabled, bool wifiActive,
                                             bool bgWorkPending, bool keyDown) {
    if (!lowPowerEnabled || wifiActive || bgWorkPending || keyDown || idleMs < 2000u) {
        return {};
    }
    const bool staticDeskPage = (page == PageId::kClock || page == PageId::kWeather);
    if (staticDeskPage) {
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

}  // namespace ui

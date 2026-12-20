#pragma once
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

}  // namespace ui

#pragma once

#include <cstdint>
#include "display_types.h"

namespace display_sched {

enum class RefreshHint : uint8_t {
    kAuto = 0,       // Partial rect if small dirty area, else partial full
    kPageTurn,       // Increments page-turn counter; triggers full clean every N turns
    kForceFullClean, // Mode switch, book open, font/layout change, manual clean
    kRegionPartial,  // Focus move, menu open/close, clock digit update
};

struct Policy {
    uint16_t fullCleanEveryPages = 10;  // V1.4 balanced default: 10 pages
};

class RefreshScheduler {
public:
    explicit RefreshScheduler(Policy policy = {});

    void setPolicy(Policy policy) { policy_ = policy; }
    Policy policy() const { return policy_; }

    // Wait for a short quiet period but bound the delay of a sustained burst.
    void enqueuePageDelta(int16_t delta, uint32_t now = 0) {
        if (!pendingPageDelta_) burstStart_ = now;
        lastTurn_ = now;
        const int32_t value = pendingPageDelta_ + delta;
        pendingPageDelta_ = value < -64 ? -64 : (value > 64 ? 64 : value);
    }
    bool pageTurnDue(uint32_t now) const {
        return hasPendingPageDelta() && (now - lastTurn_ >= 150 || now - burstStart_ >= 400);
    }
    int16_t consumePendingPageDelta() {
        const int16_t d = pendingPageDelta_;
        pendingPageDelta_ = 0;
        return d;
    }
    bool hasPendingPageDelta() const { return pendingPageDelta_ != 0; }

    // Decide actual hardware refresh mode given hint and dirty rect.
    hal::RefreshMode decide(RefreshHint hint, const hal::Rect& dirty);

    uint16_t partialCountSinceClean() const { return partialSinceClean_; }
    uint32_t totalFullRefreshes() const { return totalFull_; }
    uint32_t totalPartialRefreshes() const { return totalPartial_; }
    void resetCounters() {
        partialSinceClean_ = 0;
        pendingPageDelta_ = 0;
    }

private:
    Policy policy_{};
    uint16_t partialSinceClean_ = 0;
    uint32_t totalFull_ = 0;
    uint32_t totalPartial_ = 0;
    uint32_t burstStart_ = 0, lastTurn_ = 0;
    int16_t pendingPageDelta_ = 0;
};

}  // namespace display_sched

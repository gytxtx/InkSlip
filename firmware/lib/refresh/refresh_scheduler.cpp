#include "refresh_scheduler.h"

namespace display_sched {

RefreshScheduler::RefreshScheduler(Policy policy) : policy_(policy) {}

hal::RefreshMode RefreshScheduler::decide(RefreshHint hint, const hal::Rect& dirty) {
    if (dirty.empty() && hint != RefreshHint::kForceFullClean) {
        return hal::RefreshMode::kNone;
    }

    switch (hint) {
        case RefreshHint::kForceFullClean:
            partialSinceClean_ = 0;
            ++totalFull_;
            return hal::RefreshMode::kFullClean;

        case RefreshHint::kPageTurn:
            ++partialSinceClean_;
            if (policy_.fullCleanEveryPages > 0 &&
                partialSinceClean_ >= policy_.fullCleanEveryPages) {
                partialSinceClean_ = 0;
                ++totalFull_;
                return hal::RefreshMode::kFullClean;
            }
            ++totalPartial_;
            return hal::RefreshMode::kPartialFull;

        case RefreshHint::kRegionPartial:
            ++totalPartial_;
            return hal::RefreshMode::kPartialRect;

        case RefreshHint::kAuto:
        default:
            ++totalPartial_;
            return hal::RefreshMode::kPartialRect;
    }
}

}  // namespace display_sched

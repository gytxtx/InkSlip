#pragma once

#include <cstdint>
#include "types.h"

namespace compositor {

// Aligns damage rectangles to 8px e-paper byte boundaries and decides Partial vs FullClean waveform.
class RefreshScheduler {
public:
    void setFullCleanInterval(uint16_t everyNPartials) {
        fullCleanEvery_ = everyNPartials > 0u ? everyNPartials : 1u;
    }

    uint16_t fullCleanInterval() const { return fullCleanEvery_ > 0u ? fullCleanEvery_ : 10u; }
    uint16_t partialCount() const { return partialCount_; }
    void setPartialCount(uint16_t count) { partialCount_ = count; }
    void resetPartialCount() { partialCount_ = 0u; }
    void setPeriodicFullCleanEnabled(bool enabled) {
        if (periodicFullCleanEnabled_ != enabled) {
            periodicFullCleanEnabled_ = enabled;
            partialCount_ = 0u;
        }
    }
    bool periodicFullCleanEnabled() const { return periodicFullCleanEnabled_; }
    void setLargeDamageFullCleanEnabled(bool enabled) { largeDamageFullCleanEnabled_ = enabled; }

    static core::Rect alignTo8(core::Rect dirty, core::Rect viewport) {
        core::Rect r = dirty.intersect(viewport);
        if (r.empty()) return {};
        const int16_t x0 = static_cast<int16_t>(r.x & ~7);
        const int16_t x1 = static_cast<int16_t>((r.right() + 7) & ~7);
        const int16_t y0 = static_cast<int16_t>(r.y & ~7);
        const int16_t y1 = static_cast<int16_t>((r.bottom() + 7) & ~7);
        const int16_t cx1 = x1 < viewport.right() ? x1 : viewport.right();
        const int16_t cy1 = y1 < viewport.bottom() ? y1 : viewport.bottom();
        return {x0, y0, static_cast<int16_t>(cx1 - x0), static_cast<int16_t>(cy1 - y0)};
    }

    core::RefreshMode plan(core::Rect& dirtyInOut, core::Rect viewport, bool forceFullClean) {
        if (forceFullClean) {
            dirtyInOut = viewport;
            partialCount_ = 0u;
            return core::RefreshMode::kFullClean;
        }
        dirtyInOut = alignTo8(dirtyInOut, viewport);
        if (dirtyInOut.empty()) {
            return core::RefreshMode::kNone;
        }
        if (periodicFullCleanEnabled_) {
            ++partialCount_;
            if (partialCount_ >= fullCleanInterval()) {
                partialCount_ = 0u;
                dirtyInOut = viewport;
                return core::RefreshMode::kFullClean;
            }
        }
        const uint32_t dirtyArea = static_cast<uint32_t>(dirtyInOut.w) * static_cast<uint32_t>(dirtyInOut.h);
        const uint32_t totalArea = static_cast<uint32_t>(viewport.w) * static_cast<uint32_t>(viewport.h);
        if (totalArea > 0u && dirtyArea * 4u >= totalArea * 3u) {
            dirtyInOut = viewport;
            if (largeDamageFullCleanEnabled_) {
                // A nearly full-screen partial waveform leaves more residual
                // charge than it saves in flicker. Use a clean waveform.
                partialCount_ = 0u;
                return core::RefreshMode::kFullClean;
            }
            return core::RefreshMode::kPartialFull;
        }
        return core::RefreshMode::kPartialRect;
    }

private:
    uint16_t fullCleanEvery_ = 0u;  // 0 == default 10 partials (keeps static instances in .bss)
    uint16_t partialCount_ = 0u;
    bool periodicFullCleanEnabled_ = true;
    bool largeDamageFullCleanEnabled_ = true;
};

}  // namespace compositor

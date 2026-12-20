#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace services {

// Tracks active reading duration and pages turned in the current wake session.
// Automatically pauses accumulation after 3 minutes without interaction (V1.4).
class ReadingStats {
public:
    static constexpr uint32_t kIdlePauseMs = 180000u;

    void onEnterReader(uint32_t nowMs) {
        if (inReader_) return;
        inReader_ = true;
        lastTickMs_ = nowMs;
        lastInteractionMs_ = nowMs;
    }

    void onLeaveReader(uint32_t nowMs) {
        if (!inReader_) return;
        tick(nowMs);
        inReader_ = false;
    }

    void onPageTurn(uint32_t nowMs, uint32_t pagesDelta = 1u) {
        if (inReader_) {
            tick(nowMs);
        } else {
            inReader_ = true;
            lastTickMs_ = nowMs;
        }
        lastInteractionMs_ = nowMs;
        pagesTurned_ += pagesDelta;
    }

    void tick(uint32_t nowMs) {
        if (!inReader_) return;
        const uint32_t elapsed = nowMs - lastTickMs_;
        if (elapsed == 0u) return;

        // Only credit elapsed time before the 3-minute idle cutoff.
        const uint32_t sinceLast = lastTickMs_ - lastInteractionMs_;
        if (sinceLast < kIdlePauseMs) {
            const uint32_t budget = kIdlePauseMs - sinceLast;
            const uint32_t credit = elapsed < budget ? elapsed : budget;
            activeMs_ += credit;
        }
        lastTickMs_ = nowMs;
    }

    uint32_t activeSeconds() const { return activeMs_ / 1000u; }
    uint32_t sessionPages() const { return pagesTurned_; }
    bool inReader() const { return inReader_; }

    void formatDurationWith(char* out, size_t cap,
                            const char* minutesFmt, const char* hoursMinutesFmt) const {
        if (!out || cap == 0) return;
        const uint32_t totalMin = activeSeconds() / 60u;
        if (totalMin < 60u) {
            std::snprintf(out, cap, (minutesFmt && minutesFmt[0]) ? minutesFmt : "%um",
                          static_cast<unsigned>(totalMin));
        } else {
            std::snprintf(out, cap,
                          (hoursMinutesFmt && hoursMinutesFmt[0]) ? hoursMinutesFmt : "%uh%02um",
                          static_cast<unsigned>(totalMin / 60u),
                          static_cast<unsigned>(totalMin % 60u));
        }
    }

    void formatDuration(char* out, size_t cap, bool english) const {
        formatDurationWith(out, cap, english ? "%um" : "%u分",
                           english ? "%uh%02um" : "%u时%02u分");
    }

    void reset() {
        inReader_ = false;
        activeMs_ = 0;
        pagesTurned_ = 0;
        lastTickMs_ = 0;
        lastInteractionMs_ = 0;
    }

private:
    bool inReader_ = false;
    uint32_t activeMs_ = 0;
    uint32_t pagesTurned_ = 0;
    uint32_t lastTickMs_ = 0;
    uint32_t lastInteractionMs_ = 0;
};

}  // namespace services

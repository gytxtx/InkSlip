#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace services {

// Tracks active reading duration and pages turned in the current wake cycle (GLOSSARY: ReadingRun).
// Automatically pauses accumulation after 3 minutes without interaction.
class ReadingRun {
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
    uint32_t activeMinutes() const { return activeSeconds() / 60u; }
    uint32_t pagesTurned() const { return pagesTurned_; }
    bool inReader() const { return inReader_; }

    void formatDurationWith(char* out, size_t cap,
                            const char* minutesFmt, const char* hoursMinutesFmt) const {
        if (!out || cap == 0u) return;
        const uint32_t totalMin = activeMinutes();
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

    void reset() {
        inReader_ = false;
        activeMs_ = 0u;
        pagesTurned_ = 0u;
        lastTickMs_ = 0u;
        lastInteractionMs_ = 0u;
    }

private:
    bool inReader_ = false;
    uint32_t activeMs_ = 0u;
    uint32_t pagesTurned_ = 0u;
    uint32_t lastTickMs_ = 0u;
    uint32_t lastInteractionMs_ = 0u;
};

}  // namespace services

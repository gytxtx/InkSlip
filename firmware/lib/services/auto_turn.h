#pragma once

#include <cstdint>

namespace services {

// V1.4 Auto-Page-Turn controller:
// - Default off (0s); supports presets (15/30/45/60s) or custom 10..120s.
// - Pauses automatically when outside the Reader body (menus, library, etc.).
// - Resets countdown on manual turn.
// - Enforces a 30-minute continuous safety cap so normal auto-sleep resumes.
// - Stops cleanly at end-of-book; low-battery protection always takes priority.
class AutoTurnController {
public:
    static constexpr uint32_t kMaxContinuousMs = 1800000u;  // 30 minutes

    void setIntervalSeconds(uint16_t seconds, uint32_t nowMs) {
        intervalSec_ = (seconds >= 10u && seconds <= 120u) ? seconds : 0u;
        pausedByCap_ = false;
        pausedByEof_ = false;
        wasInReader_ = false;
        lastTurnMs_ = nowMs;
        runStartMs_ = nowMs;
    }

    uint16_t intervalSeconds() const { return intervalSec_; }

    // Manual turn resets the countdown and clears a prior continuous-run cap.
    void onManualInteraction(uint32_t nowMs) {
        lastTurnMs_ = nowMs;
        if (pausedByCap_) {
            pausedByCap_ = false;
            runStartMs_ = nowMs;
        }
        pausedByEof_ = false;
    }

    // Active only while enabled, inside the Reader, and not stopped by EOF or cap.
    bool isRunning() const {
        return intervalSec_ > 0u && wasInReader_ && !pausedByCap_ && !pausedByEof_;
    }

    bool stoppedByCap() const { return pausedByCap_; }

    // Poll periodically from main loop. Returns true when a forward turn should fire.
    bool poll(uint32_t nowMs, bool inReader, bool atEof) {
        if (intervalSec_ == 0u) {
            wasInReader_ = false;
            return false;
        }
        if (!inReader) {
            wasInReader_ = false;
            return false;
        }
        if (!wasInReader_) {
            wasInReader_ = true;
            lastTurnMs_ = nowMs;
            if (!pausedByCap_) runStartMs_ = nowMs;
            return false;
        }
        if (pausedByCap_ || pausedByEof_) {
            return false;
        }
        if (atEof) {
            pausedByEof_ = true;
            return false;
        }
        if (nowMs - runStartMs_ >= kMaxContinuousMs) {
            pausedByCap_ = true;
            return false;
        }
        if (nowMs - lastTurnMs_ >= static_cast<uint32_t>(intervalSec_) * 1000u) {
            lastTurnMs_ = nowMs;
            return true;
        }
        return false;
    }

private:
    uint16_t intervalSec_ = 0;
    uint32_t lastTurnMs_ = 0;
    uint32_t runStartMs_ = 0;
    bool wasInReader_ = false;
    bool pausedByCap_ = false;
    bool pausedByEof_ = false;
};

}  // namespace services

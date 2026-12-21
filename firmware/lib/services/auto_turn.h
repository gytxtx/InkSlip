#pragma once

#include <cstddef>
#include <cstdint>

namespace services {

// Auto-Page-Turn controller (zero-heap, pure C++17):
// - Default off (0s); supports presets (0/15/30/45/60s) or custom 10..120s.
// - Pauses automatically when outside the Reader body (menus, overlays, other screens).
// - Resets countdown on manual interaction.
// - Enforces a 30-minute continuous safety cap so normal auto-sleep resumes.
// - Stops cleanly at end-of-book; low-battery protection always takes priority.
class AutoTurnController {
public:
    static constexpr uint32_t kMaxContinuousMs = 1800000u;  // 30 minutes
    static constexpr uint16_t kPresets[5] = {0u, 15u, 30u, 45u, 60u};
    static constexpr size_t kPresetCount = 5u;

    void setIntervalSeconds(uint16_t seconds, uint32_t nowMs) {
        intervalSec_ = (seconds >= 10u && seconds <= 120u) ? seconds : 0u;
        pausedByCap_ = false;
        pausedByEof_ = false;
        wasInReader_ = false;
        lastTurnMs_ = nowMs;
        runStartMs_ = nowMs;
    }

    uint16_t intervalSeconds() const { return intervalSec_; }

    // Manual interaction resets the countdown and clears prior cap/EOF latches.
    void onManualInteraction(uint32_t nowMs) {
        lastTurnMs_ = nowMs;
        if (pausedByCap_) {
            pausedByCap_ = false;
            runStartMs_ = nowMs;
        }
        pausedByEof_ = false;
    }

    // Active only while enabled, inside the Reader body, and not stopped by EOF or cap.
    bool isRunning() const {
        return intervalSec_ > 0u && wasInReader_ && !pausedByCap_ && !pausedByEof_;
    }

    bool stoppedByCap() const { return pausedByCap_; }
    bool stoppedByEof() const { return pausedByEof_; }

    // Poll periodically from tick(). Returns true when a forward page turn should fire.
    bool poll(uint32_t nowMs, bool inReaderBody, bool atEof) {
        if (intervalSec_ == 0u || !inReaderBody) {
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

    void reset() {
        intervalSec_ = 0u;
        lastTurnMs_ = 0u;
        runStartMs_ = 0u;
        wasInReader_ = false;
        pausedByCap_ = false;
        pausedByEof_ = false;
    }

private:
    uint16_t intervalSec_ = 0u;
    uint32_t lastTurnMs_ = 0u;
    uint32_t runStartMs_ = 0u;
    bool wasInReader_ = false;
    bool pausedByCap_ = false;
    bool pausedByEof_ = false;
};

}  // namespace services

#pragma once

#include <cstdint>

namespace input {

enum class ButtonId : uint8_t {
    kMid = 0,    // GPIO0 (shared with EPD DC)
    kRight = 1,  // GPIO3 on V2.41+ / GPIO5 on V2.3x
};

enum class InputEvent : uint8_t {
    kNone = 0,
    // Middle button 3-tier press (V1.4 confirmed):
    // < 500ms release      -> kMidShort
    // 500ms..1999ms release -> kMidLong
    // >= 2000ms hold       -> kMidHold2s (fires immediately once; release ignored)
    kMidShort,
    kMidLong,
    kMidHold2s,
    // Right button 3-tier press (V1.4 confirmed):
    // < 500ms release      -> kRightShort
    // 500ms..1999ms release -> kRightLong
    // >= 2000ms hold       -> kRightHold2s (fires immediately once; release ignored)
    kRightShort,
    kRightLong,
    kRightHold2s,
};

struct TimingConfig {
    uint32_t debounceMs = 25;
    uint32_t longPressMs = 500;
    uint32_t hold2sMs = 2000;
};

class InputStateMachine {
public:
    explicit InputStateMachine(TimingConfig cfg = {});

    // Feed raw active-low-normalized pressed state (true = pressed) with monotonic ms.
    InputEvent update(ButtonId id, bool rawPressed, uint32_t nowMs);

    void reset();

private:
    struct BtnState {
        bool rawLast = false;
        bool stablePressed = false;
        bool hold2sFired = false;
        uint32_t rawChangedMs = 0;
        uint32_t pressedStartMs = 0;
    };

    TimingConfig cfg_;
    BtnState states_[2]{};
};

// Silent runtime right-key pin auto-detector (Scheme A):
// - When lockedPin == 0 (Auto), monitors both GPIO3 (V2.41+) and GPIO5 (V2.3x).
// - The first exclusive active-low press held >= debounceMs locks that pin and
//   returns the newly detected pin (3 or 5) once so the caller can persist it.
// - outPressed stays active during the first press so zero clicks are lost.
class RightKeyAutoDetector {
public:
    explicit RightKeyAutoDetector(uint32_t debounceMs = 25) : debounceMs_(debounceMs) {}

    void setLockedPin(uint8_t pin);
    uint8_t lockedPin() const { return lockedPin_; }

    // Returns newly locked pin (3 or 5) on the exact tick it locks, otherwise 0.
    uint8_t update(bool gpio3Low, bool gpio5Low, uint32_t nowMs, bool& outPressed);

private:
    uint32_t debounceMs_ = 25;
    uint8_t lockedPin_ = 0;   // 0=Auto, 3=GPIO3, 5=GPIO5
    uint8_t candPin_ = 0;
    uint32_t candStartMs_ = 0;
};

}  // namespace input

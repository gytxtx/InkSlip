#include "input_state_machine.h"

namespace input {

InputStateMachine::InputStateMachine(TimingConfig cfg) : cfg_(cfg) {}

void InputStateMachine::reset() {
    states_[0] = {};
    states_[1] = {};
}

InputEvent InputStateMachine::update(ButtonId id, bool rawPressed, uint32_t nowMs) {
    BtnState& s = states_[static_cast<uint8_t>(id)];

    if (rawPressed != s.rawLast) {
        s.rawLast = rawPressed;
        s.rawChangedMs = nowMs;
    }

    // Apply debounce before accepting a level transition.
    if (s.rawLast != s.stablePressed &&
        static_cast<uint32_t>(nowMs - s.rawChangedMs) >= cfg_.debounceMs) {
        s.stablePressed = s.rawLast;
        if (s.stablePressed) {
            s.pressedStartMs = nowMs;
            s.hold2sFired = false;
            return InputEvent::kNone;
        } else {
            // Released: if 2s hold already fired, suppress release event (V1.4 rule).
            if (s.hold2sFired) {
                s.hold2sFired = false;
                return InputEvent::kNone;
            }
            const uint32_t heldMs = static_cast<uint32_t>(nowMs - s.pressedStartMs);
            if (heldMs >= cfg_.longPressMs) {
                return (id == ButtonId::kMid) ? InputEvent::kMidLong : InputEvent::kRightLong;
            }
            return (id == ButtonId::kMid) ? InputEvent::kMidShort : InputEvent::kRightShort;
        }
    }

    // While continuously pressed, trigger 2s hold exactly once.
    if (s.stablePressed && !s.hold2sFired) {
        const uint32_t heldMs = static_cast<uint32_t>(nowMs - s.pressedStartMs);
        if (heldMs >= cfg_.hold2sMs) {
            s.hold2sFired = true;
            return (id == ButtonId::kMid) ? InputEvent::kMidHold2s : InputEvent::kRightHold2s;
        }
    }

    return InputEvent::kNone;
}

void RightKeyAutoDetector::setLockedPin(uint8_t pin) {
    lockedPin_ = (pin == 3u || pin == 5u) ? pin : 0u;
    candPin_ = 0;
    candStartMs_ = 0;
}

uint8_t RightKeyAutoDetector::update(bool gpio3Low, bool gpio5Low, uint32_t nowMs, bool& outPressed) {
    if (lockedPin_ == 3u) {
        outPressed = gpio3Low;
        return 0;
    }
    if (lockedPin_ == 5u) {
        outPressed = gpio5Low;
        return 0;
    }

    // Auto mode: pass through any press immediately so the first click is never lost.
    outPressed = (gpio3Low || gpio5Low);

    uint8_t active = 0;
    if (gpio3Low && !gpio5Low) {
        active = 3u;
    } else if (gpio5Low && !gpio3Low) {
        active = 5u;
    }

    if (active == 0u) {
        candPin_ = 0;
        return 0;
    }

    if (candPin_ != active) {
        candPin_ = active;
        candStartMs_ = nowMs;
        return 0;
    }

    if (static_cast<uint32_t>(nowMs - candStartMs_) >= debounceMs_) {
        lockedPin_ = active;
        candPin_ = 0;
        return lockedPin_;
    }

    return 0;
}

}  // namespace input

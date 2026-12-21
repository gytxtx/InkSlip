#include "key_state_machine.h"

namespace input {

void KeyStateMachine::reset() {
    for (uint8_t i = 0; i < kMaxKeys; ++i) {
        keys_[i] = {};
    }
}

RawKeyEvent KeyStateMachine::update(RawKeyId key, bool rawPressed, uint32_t nowMs) {
    const uint8_t idx = static_cast<uint8_t>(key);
    if (idx >= kMaxKeys) return {};

    KeyTrack& k = keys_[idx];
    if (rawPressed != k.lastRaw) {
        k.lastRaw = rawPressed;
        k.rawChangedMs = nowMs;
    }

    const uint32_t sinceChange = nowMs - k.rawChangedMs;
    if (sinceChange >= kDebounceMs && k.stablePressed != k.lastRaw) {
        k.stablePressed = k.lastRaw;
        if (k.stablePressed) {
            k.pressedAtMs = nowMs;
            k.hold2sFired = false;
        } else {
            // Released: emit Short or Long unless Hold2s already fired while held.
            if (!k.hold2sFired) {
                const uint32_t heldMs = nowMs - k.pressedAtMs;
                const RawPressKind kind =
                    heldMs >= kLongPressMs ? RawPressKind::kLong : RawPressKind::kShort;
                return {key, kind, nowMs};
            }
            k.hold2sFired = false;
        }
    }

    // Fire Hold2s immediately once the key stays stably pressed >= 2000ms.
    if (k.stablePressed && !k.hold2sFired) {
        const uint32_t heldMs = nowMs - k.pressedAtMs;
        if (heldMs >= kHold2sMs) {
            k.hold2sFired = true;
            return {key, RawPressKind::kHold2s, nowMs};
        }
    }

    return {};
}

bool KeyStateMachine::isAnyKeyDown() const {
    for (uint8_t i = 0; i < kMaxKeys; ++i) {
        if (keys_[i].stablePressed) return true;
    }
    return false;
}

bool KeyStateMachine::isKeyDown(RawKeyId key) const {
    const uint8_t idx = static_cast<uint8_t>(key);
    return idx < kMaxKeys && keys_[idx].stablePressed;
}

}  // namespace input

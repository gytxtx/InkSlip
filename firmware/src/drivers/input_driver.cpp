#include "input_driver.h"

#include "boards/board_select.h"

#if INKSLIP_TARGET_EMBEDDED
#include <Arduino.h>

namespace drivers {

namespace {
inline bool readActive(int8_t pin) {
    if (pin < 0) return false;
    const int v = digitalRead(pin);
    return board::kKeyActiveLow ? (v == LOW) : (v == HIGH);
}
}  // namespace

InputDriver::InputDriver(BusManager& bus) : bus_(bus), keymap_(input::Keymap::dualKeyBoard()) {}

void InputDriver::setRightKeyMode(uint8_t rightKeyPinMode) {
    if constexpr (board::kHasDualRightKeyAutoDetect) {
        sm_.reset();
        lockedRightPin_ = (rightKeyPinMode == 1u)
                              ? board::kPinKeyRightGpio3
                              : (rightKeyPinMode == 2u ? board::kPinKeyRightGpio5 : 0u);
        bus_.setRightKeyPin(lockedRightPin_);
    } else {
        (void)rightKeyPinMode;
    }
}

core::Action InputDriver::poll(uint32_t nowMs, bool& anyKeyDownOut) {
    anyKeyDownOut = false;

    if constexpr (board::kHasMidKey && board::kPinKeyMid >= 0) {
        if (bus_.isMiddleKeySafeToRead()) {
            const bool pressed = readActive(board::kPinKeyMid);
            if (pressed) anyKeyDownOut = true;
            const auto ev = sm_.update(input::RawKeyId::kMid, pressed, nowMs);
            if (ev.valid()) return keymap_.translate(ev);
        }
    }

    if constexpr (board::kHasDualRightKeyAutoDetect) {
        if (bus_.isRightKeySafeToRead()) {
            const bool g3 = (lockedRightPin_ == 0u || lockedRightPin_ == board::kPinKeyRightGpio3)
                                ? (digitalRead(board::kPinKeyRightGpio3) == LOW)
                                : false;
            const bool g5 = (lockedRightPin_ == 0u || lockedRightPin_ == board::kPinKeyRightGpio5)
                                ? (digitalRead(board::kPinKeyRightGpio5) == LOW)
                                : false;
            if (g3 || g5) anyKeyDownOut = true;
            // Debounce each candidate independently so alternating glitches
            // cannot add up to a press. Both low is ambiguous in auto mode.
            using Key = input::RawKeyId;
            auto ev = sm_.update(Key::kRight, g3 && !g5, nowMs);
            const auto gpio5 = sm_.update(Key::kAux1, g5 && !g3, nowMs);
            if (lockedRightPin_ == 0u && g3 != g5 &&
                sm_.isKeyDown(g3 ? Key::kRight : Key::kAux1)) {
                lockedRightPin_ = g3 ? board::kPinKeyRightGpio3 : board::kPinKeyRightGpio5;
                bus_.setRightKeyPin(lockedRightPin_);
            }
            if (lockedRightPin_ == board::kPinKeyRightGpio5) {
                ev = gpio5;
                ev.key = Key::kRight;
            }
            if (ev.valid()) return keymap_.translate(ev);
        }
    } else if constexpr (board::kHasRightKey && board::kPinKeyRight >= 0) {
        if (bus_.isRightKeySafeToRead()) {
            const bool pressed = readActive(board::kPinKeyRight);
            if (pressed) anyKeyDownOut = true;
            const auto ev = sm_.update(input::RawKeyId::kRight, pressed, nowMs);
            if (ev.valid()) return keymap_.translate(ev);
        }
    }

    return core::Action::kNone;
}

}  // namespace drivers
#endif

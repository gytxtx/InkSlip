#include "input_driver.h"

#include "board_config.h"
#include "platform/platform_hal.h"

#if INKSLIP_TARGET_EMBEDDED
#include <Arduino.h>

namespace drivers {

namespace {

inline bool readPinPressed(int8_t pin) {
    if (pin < 0) return false;
    const int level = digitalRead(pin);
    return board::kKeyActiveLow ? (level == LOW) : (level == HIGH);
}

}  // namespace

InputDriver::InputDriver(BusManager& bus) : bus_(bus) {}

InputDriver::BootShortcut InputDriver::sampleBootShortcut() const {
    BootShortcut out{};
    if constexpr (board::kHasDualRightKeyAutoDetect) {
        const bool first3 = (digitalRead(board::kPinKeyRightGpio3) == LOW);
        const bool first5 = (digitalRead(board::kPinKeyRightGpio5) == LOW);
        platform::delayMs(25);
        out.rightHeldPrimary = first3 && (digitalRead(board::kPinKeyRightGpio3) == LOW);
        out.rightHeldAlt = first5 && (digitalRead(board::kPinKeyRightGpio5) == LOW);
    } else if constexpr (board::kHasRightKey && board::kPinKeyRight >= 0) {
        const bool first = readPinPressed(board::kPinKeyRight);
        platform::delayMs(25);
        out.rightHeldPrimary = first && readPinPressed(board::kPinKeyRight);
    }
    return out;
}

bool InputDriver::resolveBootShortcut(const BootShortcut& boot, uint8_t& inOutRightKeyPin) {
    if constexpr (board::kHasDualRightKeyAutoDetect) {
        const bool forceModeSelect =
            (boot.rightHeldPrimary && inOutRightKeyPin != board::kPinKeyRightGpio5) ||
            (boot.rightHeldAlt && inOutRightKeyPin != board::kPinKeyRightGpio3);
        if (inOutRightKeyPin == 0u && boot.rightHeldPrimary != boot.rightHeldAlt) {
            inOutRightKeyPin = boot.rightHeldPrimary ? board::kPinKeyRightGpio3
                                                     : board::kPinKeyRightGpio5;
        }
        return forceModeSelect;
    } else {
        (void)inOutRightKeyPin;
        return boot.rightHeldPrimary;
    }
}

void InputDriver::setLockedRightPin(uint8_t pin) {
    if constexpr (board::kHasDualRightKeyAutoDetect) {
        rightAuto_.setLockedPin(pin);
    } else {
        (void)pin;
    }
}

InputDriver::PollResult InputDriver::poll(uint32_t nowMs) {
    PollResult res{};

    if constexpr (board::kHasMidKey && board::kPinKeyMid >= 0) {
        if (bus_.isMiddleKeySafeToRead()) {
            const bool midPressed = readPinPressed(board::kPinKeyMid);
            if (midPressed) res.anyKeyDown = true;
            res.midEvent = machine_.update(input::ButtonId::kMid, midPressed, nowMs);
        }
    }

    if constexpr (board::kHasDualRightKeyAutoDetect) {
        if (bus_.isRightKeySafeToRead()) {
            const uint8_t locked = rightAuto_.lockedPin();
            const bool g3 = (locked == 0u || locked == board::kPinKeyRightGpio3)
                                ? (digitalRead(board::kPinKeyRightGpio3) == LOW)
                                : false;
            const bool g5 = (locked == 0u || locked == board::kPinKeyRightGpio5)
                                ? (digitalRead(board::kPinKeyRightGpio5) == LOW)
                                : false;
            bool rightPressed = false;
            res.newlyLockedRightPin = rightAuto_.update(g3, g5, nowMs, rightPressed);
            if (rightPressed) res.anyKeyDown = true;
            res.rightEvent = machine_.update(input::ButtonId::kRight, rightPressed, nowMs);
        }
    } else if constexpr (board::kHasRightKey && board::kPinKeyRight >= 0) {
        if (bus_.isRightKeySafeToRead()) {
            const bool rightPressed = readPinPressed(board::kPinKeyRight);
            if (rightPressed) res.anyKeyDown = true;
            res.rightEvent = machine_.update(input::ButtonId::kRight, rightPressed, nowMs);
        }
    }

    return res;
}

}  // namespace drivers
#endif  // INKSLIP_TARGET_EMBEDDED

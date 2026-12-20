#include "bus_manager.h"

#include "board_config.h"
#include "platform/platform_hal.h"

#if INKSLIP_TARGET_EMBEDDED
#include <Arduino.h>

namespace drivers {

bool BusManager::usesSharedGpio5() const {
    if constexpr (board::kHasDualRightKeyAutoDetect) {
        return rightKeyPin_ != board::kPinKeyRightGpio3;
    } else {
        return false;
    }
}

bool BusManager::isMiddleKeySafeToRead() const {
    if constexpr (!board::kHasMidKey || board::kPinKeyMid < 0) {
        return false;
    } else if constexpr (board::kHasDisplayPanel && board::kPinKeyMid == board::kPinEpdDc) {
        return mode_ != BusMode::kSpiEpd;
    } else {
        return true;
    }
}

bool BusManager::isRightKeySafeToRead() const {
    if constexpr (!board::kHasRightKey) {
        return false;
    } else if constexpr (board::kHasDualRightKeyAutoDetect) {
        return rightKeyPin_ == board::kPinKeyRightGpio3 || mode_ != BusMode::kSpiSd;
    } else {
        return board::kPinKeyRight >= 0;
    }
}

void BusManager::applyIdleKeyPins() {
    if constexpr (board::kHasMidKey && board::kPinKeyMid >= 0) {
        pinMode(board::kPinKeyMid, board::kKeyActiveLow ? INPUT_PULLUP : INPUT);
    }
    if constexpr (board::kHasDualRightKeyAutoDetect) {
        if (rightKeyPin_ == 0u || rightKeyPin_ == board::kPinKeyRightGpio3) {
            pinMode(board::kPinKeyRightGpio3, INPUT_PULLUP);
        }
        if (usesSharedGpio5()) {
            // Shared with SD_CS on V2.3x or during auto-detect: keep INPUT_PULLUP while idle
            // so SD_CS remains deselected HIGH via pull-up without shorting OUTPUT HIGH on key press.
            pinMode(board::kPinSdCs, INPUT_PULLUP);
        } else if constexpr (board::kHasSdSlot && board::kPinSdCs >= 0) {
            pinMode(board::kPinSdCs, OUTPUT);
            digitalWrite(board::kPinSdCs, HIGH);
        }
    } else {
        if constexpr (board::kHasRightKey && board::kPinKeyRight >= 0) {
            pinMode(board::kPinKeyRight, board::kKeyActiveLow ? INPUT_PULLUP : INPUT);
        }
        if constexpr (board::kHasSdSlot && board::kPinSdCs >= 0) {
            pinMode(board::kPinSdCs, OUTPUT);
            digitalWrite(board::kPinSdCs, HIGH);
        }
    }
}

void BusManager::init(uint8_t rightKeyPin) {
    if constexpr (board::kHasDualRightKeyAutoDetect) {
        rightKeyPin_ = (rightKeyPin == board::kPinKeyRightGpio3 || rightKeyPin == board::kPinKeyRightGpio5)
                           ? rightKeyPin
                           : 0u;
    } else {
        rightKeyPin_ = 0u;
    }

    // Deselect EPD first if present
    if constexpr (board::kHasDisplayPanel && board::kPinEpdCs >= 0) {
        pinMode(board::kPinEpdCs, OUTPUT);
        digitalWrite(board::kPinEpdCs, HIGH);
    }

    // Ensure gated sensor/ADC power rail starts OFF and high-Z to avoid leakage
    if constexpr (board::kPinSensorPwrEn >= 0) {
        pinMode(board::kPinSensorPwrEn, OUTPUT);
        digitalWrite(board::kPinSensorPwrEn, LOW);
        pinMode(board::kPinSensorPwrEn, INPUT);
    }

    applyIdleKeyPins();
    spiStarted_ = false;
    i2cStarted_ = false;
    mode_ = BusMode::kIdle;
}

void BusManager::setRightKeyPin(uint8_t pin) {
    if constexpr (!board::kHasDualRightKeyAutoDetect) {
        (void)pin;
        return;
    } else {
        rightKeyPin_ = (pin == board::kPinKeyRightGpio3 || pin == board::kPinKeyRightGpio5) ? pin : 0u;
        if (mode_ != BusMode::kSpiSd && mode_ != BusMode::kSpiEpd) {
            applyIdleKeyPins();
        } else if (mode_ != BusMode::kSpiSd) {
            if (rightKeyPin_ == 0u || rightKeyPin_ == board::kPinKeyRightGpio3) {
                pinMode(board::kPinKeyRightGpio3, INPUT_PULLUP);
            }
            if (usesSharedGpio5()) {
                pinMode(board::kPinSdCs, INPUT_PULLUP);
            } else {
                pinMode(board::kPinSdCs, OUTPUT);
                digitalWrite(board::kPinSdCs, HIGH);
            }
        }
    }
}

void BusManager::leaveCurrentMode() {
    switch (mode_) {
        case BusMode::kSpiEpd:
            if constexpr (board::kHasDisplayPanel && board::kPinEpdCs >= 0) {
                digitalWrite(board::kPinEpdCs, HIGH);
            }
            // Restore middle button pin when shared with EPD DC
            if constexpr (board::kHasMidKey && board::kPinKeyMid >= 0 &&
                          board::kPinKeyMid == board::kPinEpdDc) {
                pinMode(board::kPinKeyMid, board::kKeyActiveLow ? INPUT_PULLUP : INPUT);
            }
            break;

        case BusMode::kSpiSd:
            if constexpr (board::kHasSdSlot && board::kPinSdCs >= 0) {
                digitalWrite(board::kPinSdCs, HIGH);
                if (usesSharedGpio5()) {
                    pinMode(board::kPinSdCs, INPUT_PULLUP);
                }
            }
            break;

        case BusMode::kI2cRtc:
        case BusMode::kI2cSht:
        case BusMode::kAdcBattery:
            if constexpr (board::kPinSensorPwrEn >= 0) {
                if (mode_ != BusMode::kI2cRtc) {
                    digitalWrite(board::kPinSensorPwrEn, LOW);
                    pinMode(board::kPinSensorPwrEn, INPUT);
                }
            }
            if constexpr (board::kHasSharedSpiI2cBus) {
                // Neither device is selected. Restore HSPI without clocking a shared SD_CS key.
                platform::spiBegin(board::kPinSpiClk, board::kPinSpiMiso, board::kPinSpiMosi, -1);
                spiStarted_ = true;
            }
            break;

        case BusMode::kIdle:
        default:
            break;
    }
    mode_ = BusMode::kIdle;
}

void BusManager::acquire(BusMode next) {
    if (mode_ == next) return;
    leaveCurrentMode();

    switch (next) {
        case BusMode::kSpiEpd:
            if constexpr (board::kHasSdSlot && board::kPinSdCs >= 0) {
                if (!usesSharedGpio5()) {
                    digitalWrite(board::kPinSdCs, HIGH);
                }
            }
            if constexpr (board::kHasDisplayPanel && board::kPinEpdDc >= 0) {
                pinMode(board::kPinEpdDc, OUTPUT);
            }
            if (!spiStarted_) {
                if constexpr (board::kHasSharedSpiI2cBus) {
                    platform::spiBegin(board::kPinSpiClk, board::kPinSpiMiso, board::kPinSpiMosi, -1);
                    spiStarted_ = true;
                } else if (board::kPinSpiClk >= 0 && board::kPinSpiMosi >= 0) {
                    platform::spiBegin(board::kPinSpiClk, board::kPinSpiMiso, board::kPinSpiMosi, -1);
                    spiStarted_ = true;
                }
            }
            break;

        case BusMode::kSpiSd:
            if constexpr (board::kHasDisplayPanel && board::kPinEpdCs >= 0) {
                digitalWrite(board::kPinEpdCs, HIGH);
            }
            if constexpr (board::kHasSdSlot && board::kPinSdCs >= 0) {
                pinMode(board::kPinSdCs, OUTPUT);
                digitalWrite(board::kPinSdCs, HIGH);
            }
            if (!spiStarted_) {
                if constexpr (board::kHasSharedSpiI2cBus) {
                    platform::spiBegin(board::kPinSpiClk, board::kPinSpiMiso, board::kPinSpiMosi, -1);
                    spiStarted_ = true;
                } else if (board::kPinSpiClk >= 0 && board::kPinSpiMosi >= 0) {
                    platform::spiBegin(board::kPinSpiClk, board::kPinSpiMiso, board::kPinSpiMosi, -1);
                    spiStarted_ = true;
                }
            }
            break;

        case BusMode::kI2cRtc:
        case BusMode::kI2cSht:
        case BusMode::kAdcBattery:
            if constexpr (board::kHasDisplayPanel && board::kPinEpdCs >= 0) {
                digitalWrite(board::kPinEpdCs, HIGH);
            }
            if constexpr (board::kHasSdSlot && board::kPinSdCs >= 0) {
                if (!usesSharedGpio5()) digitalWrite(board::kPinSdCs, HIGH);
            }
            if constexpr (board::kHasSharedSpiI2cBus) {
                platform::spiEnd();
                spiStarted_ = false;
            }
            if constexpr (board::kPinSensorPwrEn >= 0) {
                if (next != BusMode::kI2cRtc) {
                    pinMode(board::kPinSensorPwrEn, OUTPUT);
                    digitalWrite(board::kPinSensorPwrEn, HIGH);
                    platform::delayMs(next == BusMode::kI2cSht ? 2 : 5);
                }
            }
            if (next != BusMode::kAdcBattery && board::kPinI2cSda >= 0 && board::kPinI2cScl >= 0) {
                if constexpr (board::kHasSharedSpiI2cBus) {
                    platform::i2cBegin(board::kPinI2cSda, board::kPinI2cScl, 100000u);
                    i2cStarted_ = true;
                } else if (!i2cStarted_) {
                    platform::i2cBegin(board::kPinI2cSda, board::kPinI2cScl, 100000u);
                    i2cStarted_ = true;
                } else {
                    platform::i2cSetClock(100000u);
                }
            }
            break;

        case BusMode::kIdle:
        default:
            break;
    }
    mode_ = next;
}

bool BusManager::trySensor(BusMode mode) {
    if (mode_ != BusMode::kIdle) return false;
    if constexpr (board::kHasDualRightKeyAutoDetect && board::kPinSdCs >= 0) {
        if (usesSharedGpio5() && digitalRead(board::kPinSdCs) == LOW) {
            return false;
        }
    }
    acquire(mode);
    if (mode != BusMode::kAdcBattery && !platform::i2cBusReady()) {
        release();
        return false;
    }
    return true;
}

void BusManager::release() {
    leaveCurrentMode();
}

}  // namespace drivers
#endif  // INKSLIP_TARGET_EMBEDDED

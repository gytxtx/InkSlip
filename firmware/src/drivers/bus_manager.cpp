#include "bus_manager.h"

#if defined(FIRMWARE_TARGET_ESP8266)
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include "board_config.h"

namespace drivers {

void BusManager::applyIdleKeyPins() {
    pinMode(board::kPinKeyMid, INPUT_PULLUP);
    if (rightKeyPin_ == 0u || rightKeyPin_ == board::kPinKeyRightGpio3) {
        pinMode(board::kPinKeyRightGpio3, INPUT_PULLUP);
    }
    if (usesSharedGpio5()) {
        // Shared with SD_CS on V2.3x or during auto-detect: keep INPUT_PULLUP while idle
        // so SD_CS remains deselected HIGH via pull-up without shorting OUTPUT HIGH on key press.
        pinMode(board::kPinSdCs, INPUT_PULLUP);
    } else {
        pinMode(board::kPinSdCs, OUTPUT);
        digitalWrite(board::kPinSdCs, HIGH);
    }
}

void BusManager::init(uint8_t rightKeyPin) {
    rightKeyPin_ = (rightKeyPin == board::kPinKeyRightGpio3 || rightKeyPin == board::kPinKeyRightGpio5)
                       ? rightKeyPin
                       : 0u;

    // Deselect EPD first
    pinMode(board::kPinEpdCs, OUTPUT);
    digitalWrite(board::kPinEpdCs, HIGH);

    // Ensure GPIO12 (ADC & SHT30 power enable) starts OFF and high-Z to avoid leakage
    pinMode(board::kPinSpiMiso, OUTPUT);
    digitalWrite(board::kPinSpiMiso, LOW);
    pinMode(board::kPinSpiMiso, INPUT);

    applyIdleKeyPins();
    mode_ = BusMode::kIdle;
}

void BusManager::setRightKeyPin(uint8_t pin) {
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

void BusManager::leaveCurrentMode() {
    switch (mode_) {
        case BusMode::kSpiEpd:
            digitalWrite(board::kPinEpdCs, HIGH);
            // Restore GPIO0 for middle button sampling
            pinMode(board::kPinKeyMid, INPUT_PULLUP);
            break;

        case BusMode::kSpiSd:
            digitalWrite(board::kPinSdCs, HIGH);
            if (usesSharedGpio5()) {
                pinMode(board::kPinSdCs, INPUT_PULLUP);
            }
            break;

        case BusMode::kI2cRtc:
        case BusMode::kI2cSht:
        case BusMode::kAdcBattery:
            if (mode_ != BusMode::kI2cRtc) {
                digitalWrite(board::kPinSpiMiso, LOW);
                pinMode(board::kPinSpiMiso, INPUT);
            }
            // Neither device is selected. Restore HSPI without clocking a shared SD_CS key.
            SPI.begin();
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
            if (!usesSharedGpio5()) {
                digitalWrite(board::kPinSdCs, HIGH);
            }
            pinMode(board::kPinEpdDc, OUTPUT);
            SPI.begin();
            break;

        case BusMode::kSpiSd:
            digitalWrite(board::kPinEpdCs, HIGH);
            pinMode(board::kPinSdCs, OUTPUT);
            digitalWrite(board::kPinSdCs, HIGH);
            SPI.begin();
            break;

        case BusMode::kI2cRtc:
        case BusMode::kI2cSht:
        case BusMode::kAdcBattery:
            digitalWrite(board::kPinEpdCs, HIGH);
            if (!usesSharedGpio5()) digitalWrite(board::kPinSdCs, HIGH);
            SPI.end();
            if (next != BusMode::kI2cRtc) {
                pinMode(board::kPinSpiMiso, OUTPUT);
                digitalWrite(board::kPinSpiMiso, HIGH);
                delay(next == BusMode::kI2cSht ? 2 : 5);
            }
            if (next != BusMode::kAdcBattery) {
                Wire.begin(board::kPinSpiMosi, board::kPinSpiClk);
                Wire.setClock(100000);
                Wire.setClockStretchLimit(2000);
            }
            break;

        case BusMode::kIdle:
        default:
            break;
    }
    mode_ = next;
}

bool BusManager::trySensor(BusMode mode) {
    if (mode_ != BusMode::kIdle || (usesSharedGpio5() && digitalRead(board::kPinSdCs) == LOW))
        return false;
    acquire(mode);
    // ESP8266 Wire.status() clocks out a stuck SDA with SCL released/open drain.
    if (mode != BusMode::kAdcBattery && Wire.status() != 0) {
        release();
        return false;
    }
    return true;
}

void BusManager::release() {
    leaveCurrentMode();
}

}  // namespace drivers
#endif

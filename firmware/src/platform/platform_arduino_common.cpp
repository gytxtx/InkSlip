#include "platform_hal.h"

#if INKSLIP_TARGET_EMBEDDED
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>

namespace platform {

uint32_t millisNow() { return millis(); }

void delayMs(uint32_t ms) { delay(ms); }

void yieldCpu() { yield(); }

void i2cSetClock(uint32_t hz) { Wire.setClock(hz); }

bool i2cBusReady() {
    if constexpr (board::kPinI2cSda >= 0 && board::kPinI2cScl >= 0) {
        return digitalRead(board::kPinI2cSda) == HIGH && digitalRead(board::kPinI2cScl) == HIGH;
    }
    return false;
}

void reboot() { ESP.restart(); }

uint32_t freeHeapBytes() { return ESP.getFreeHeap(); }

}  // namespace platform
#endif

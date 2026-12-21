#include "platform_hal.h"

#if defined(FIRMWARE_TARGET_ESP8266)
#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <cstddef>
#include <SPI.h>
#include <Wire.h>
#include <user_interface.h>

namespace platform {

void earlyInit() {
    WiFi.persistent(false);
    WiFi.mode(WIFI_OFF);
    WiFi.forceSleepBegin();
    delay(1);
}

void initSerial(uint32_t baud, bool txOnly) {
    if (txOnly) {
        Serial.begin(baud, SERIAL_8N1, SERIAL_TX_ONLY);
    } else {
        Serial.begin(baud);
    }
}

void setCpuLowPower(bool lowPower) {
    system_update_cpu_freq(lowPower ? 80 : 160);
}

void stopNetwork() {
    WiFi.mode(WIFI_OFF);
    WiFi.forceSleepBegin();
    delay(1);
}

void deepSleepForever() {
    stopNetwork();
    delay(2);
    ESP.deepSleep(0);
}

uint8_t resetReasonCode() {
    const rst_info* info = ESP.getResetInfoPtr();
    if (!info) return 0u;
    switch (info->reason) {
        case REASON_DEFAULT_RST: return 1u;      // kPowerOn
        case REASON_DEEP_SLEEP_AWAKE: return 2u; // kDeepSleepWake
        case REASON_SOFT_RESTART: return 3u;     // kSoftwareReset
        case REASON_WDT_RST:
        case REASON_SOFT_WDT_RST: return 4u;     // kWatchdog
        case REASON_EXCEPTION_RST: return 5u;    // kException
        case REASON_EXT_SYS_RST: return 6u;      // kExternalReset
        default: return 0u;
    }
}

void spiBegin(int8_t /*sck*/, int8_t /*miso*/, int8_t /*mosi*/, int8_t /*ss*/) {
    SPI.begin();
}

void spiEnd() {
    SPI.end();
}

void i2cBegin(int8_t sda, int8_t scl, uint32_t hz) {
    Wire.begin(sda, scl);
    Wire.setClock(hz);
}

void i2cEnd() {
    // Release Soft-I2C lines cleanly back to input
    if constexpr (board::kPinI2cSda >= 0) pinMode(board::kPinI2cSda, INPUT);
    if constexpr (board::kPinI2cScl >= 0) pinMode(board::kPinI2cScl, INPUT);
}

float readBatteryVolts() {
    uint32_t sum = 0;
    for (int i = 0; i < 4; ++i) {
        sum += static_cast<uint32_t>(analogRead(A0));
        delay(1);
    }
    const float avg = static_cast<float>(sum) / 4.0f;
    return (avg / 1023.0f) * board::kBatteryDividerScale;
}

uint32_t randomU32() {
    return ESP.random();
}

uint32_t maxFreeBlockBytes() {
    return ESP.getMaxFreeBlockSize();
}

uint32_t freeStackBytes() {
    return ESP.getFreeContStack();
}

bool otaSupported() { return false; }
bool otaBegin(size_t) { return false; }
size_t otaWrite(const uint8_t*, size_t) { return 0u; }
bool otaEnd() { return false; }
void otaAbort() {}

}  // namespace platform
#endif

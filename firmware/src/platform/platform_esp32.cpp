#include "platform_hal.h"

#if INKSLIP_TARGET_ESP32_FAMILY
#include <Arduino.h>
#include <SPI.h>
#include <WiFi.h>
#include <Wire.h>
#include <esp_random.h>
#include <esp_sleep.h>

namespace platform {

void earlyInit() {
    WiFi.persistent(false);
    WiFi.mode(WIFI_OFF);
}

void initSerial(uint32_t baud, bool /*txOnly*/) {
    Serial.begin(baud);
}

void setCpuLowPower(bool lowPower) {
    setCpuFrequencyMhz(lowPower ? 80 : 160);
}

void deepSleepForever() {
    WiFi.mode(WIFI_OFF);
    esp_deep_sleep_start();
}

void spiBegin(int8_t sck, int8_t miso, int8_t mosi, int8_t ss) {
    SPI.begin(sck, miso, mosi, ss);
}

void spiEnd() {
    SPI.end();
}

void i2cBegin(int8_t sda, int8_t scl, uint32_t hz) {
    Wire.begin(sda, scl, hz);
}

void i2cEnd() {
    Wire.end();
}

float readBatteryVolts() {
    if constexpr (board::kPinBatteryAdc >= 0) {
        const uint32_t mv = analogReadMilliVolts(board::kPinBatteryAdc);
        return (static_cast<float>(mv) / 1000.0f) * board::kBatteryDividerScale;
    }
    return 0.0f;
}

uint32_t randomU32() {
    return esp_random();
}

uint32_t maxFreeBlockBytes() {
    return ESP.getMaxAllocHeap();
}

uint32_t freeStackBytes() {
    return static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr)) * sizeof(StackType_t);
}

}  // namespace platform
#endif

#include "platform_hal.h"

#if defined(FIRMWARE_TARGET_ESP8266)
#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <cstddef>
#include <SPI.h>
#include <Wire.h>
#include <user_interface.h>
#include <pgmspace.h>
#include <cstdio>
#include "diagnostics.h"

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
    // BatteryFilter averages three scheduled readings. Rapid reads can repeat
    // the Wi-Fi ADC cache and hold the shared sensor rail unnecessarily.
    return (static_cast<float>(analogRead(A0)) / 1023.0f) * board::kBatteryDividerScale;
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

void fillBoardInfo(::runtime::BoardInfo& out) {
    static char s_mcu[28] PROGMEM;
    static char s_built[20] PROGMEM;
    snprintf_P(s_mcu, sizeof(s_mcu), PSTR("ESP8266EX %s"), system_get_sdk_version());
    snprintf_P(s_built, sizeof(s_built), PSTR("%.6s %s"), PSTR(__DATE__), PSTR(__TIME__));
    static const char kBoardTag[] PROGMEM = "esp8266_gdem029a01";
    static const char kPanelTag[] PROGMEM = "IL3820";
    out.boardName = kBoardTag;
    out.mcuName = s_mcu;
    out.panelDriver = kPanelTag;
    out.buildTime = s_built;
    out.flashBytes = ESP.getFlashChipSize();
    out.flashSpeedHz = ESP.getFlashChipSpeed();
    out.cpuFreqMhz = static_cast<uint16_t>(ESP.getCpuFreqMHz());
    out.panelWidth = board::kDisplayWidth;
    out.panelHeight = board::kDisplayHeight;
    out.panelPhysWidth = board::kPanelPhysicalWidth;
    out.panelPhysHeight = board::kPanelPhysicalHeight;
    out.hwFeatures = static_cast<uint8_t>(
        (board::kHasSdSlot ? static_cast<uint8_t>(runtime::kHwSdSlot) : 0u) |
        (board::kHasRtc ? static_cast<uint8_t>(runtime::kHwRtc) : 0u) |
        (board::kHasSht30 ? static_cast<uint8_t>(runtime::kHwTempHumi) : 0u) |
        (board::kHasBatteryAdc ? static_cast<uint8_t>(runtime::kHwBatteryAdc) : 0u));
}

bool otaSupported() { return false; }
bool otaBegin(size_t) { return false; }
size_t otaWrite(const uint8_t*, size_t) { return 0u; }
bool otaEnd() { return false; }
void otaAbort() {}

}  // namespace platform
#endif

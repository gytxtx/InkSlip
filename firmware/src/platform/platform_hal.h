#pragma once

#include <cstddef>
#include <cstdint>
#include "platform_types.h"

#if defined(FIRMWARE_TARGET_ESP32) || defined(FIRMWARE_TARGET_ESP32C3) || defined(FIRMWARE_TARGET_ESP32S3)
#define INKSLIP_TARGET_ESP32_FAMILY 1
#else
#define INKSLIP_TARGET_ESP32_FAMILY 0
#endif

#if defined(FIRMWARE_TARGET_ESP8266) || INKSLIP_TARGET_ESP32_FAMILY
#define INKSLIP_TARGET_EMBEDDED 1
#else
#define INKSLIP_TARGET_EMBEDDED 0
#endif

#if INKSLIP_TARGET_EMBEDDED
#include <Arduino.h>
#include <FS.h>
#if defined(FIRMWARE_TARGET_ESP8266)
#include <ESP8266WebServer.h>
#include <ESP8266WiFi.h>
#else
#include <WebServer.h>
#include <WiFi.h>
#endif
#endif

namespace platform {

#if INKSLIP_TARGET_EMBEDDED

#if defined(FIRMWARE_TARGET_ESP8266)
using HttpServer = ESP8266WebServer;
#else
using HttpServer = WebServer;
#endif

// --- System lifecycle, watchdog, timing, diagnostics, RNG, power ---
void earlyInit();
void initSerial(uint32_t baud, bool txOnly);
void endSerial();

void wdtFeed();
void wdtSuspend();
void wdtResume(uint32_t timeoutMs);

inline uint32_t millisNow() { return millis(); }
inline void delayMs(uint32_t ms) { delay(ms); }
inline void yieldTask() { yield(); }

uint32_t freeHeapBytes();
uint32_t maxAllocBlockBytes();
hal::SystemInfo systemInfo();

void fillRandom(uint8_t* dst, size_t len);
uint32_t randomU32();

[[noreturn]] void restart();
[[noreturn]] void enterDeepSleep(int8_t wakePin, bool wakeActiveLow);
void setCpuLowPower(bool lowPower);

// --- Bus primitives (SPI / I2C / ADC) ---
void spiBegin(int8_t sck, int8_t miso, int8_t mosi, int8_t ss);
void spiEnd();

void i2cBegin(int8_t sda, int8_t scl, uint32_t clockHz);
void i2cSetClock(uint32_t clockHz);
bool i2cBusReady();

bool readBatteryAdcVolts(int8_t adcPin, float dividerScale, float& outVolts);

// --- Internal Flash filesystem (LittleFS), SD filesystem & directory iteration ---
fs::FS& internalFs();
bool mountLittleFsNoFormat();
hal::StorageSpace littleFsSpace();
bool fsTruncateFile(fs::FS& fs, const char* path, uint32_t newSize);

fs::FS& sdFs();
bool sdMountWithFallback(int8_t csPin, const uint32_t* freqsHz, size_t freqCount,
                         char* diagOut, size_t diagCap);
void sdUnmount();
hal::StorageSpace sdSpace();

// Portable directory iterator hiding ESP8266 fs::Dir vs ESP32 File::openNextFile().
// Always writes a clean entry basename (without leading directory path) into nameOut.
class DirIterator {
public:
    DirIterator() = default;
    ~DirIterator() { close(); }

    bool open(fs::FS& fs, const char* dirPath);
    bool next(char* nameOut, size_t nameCap, bool& isDirOut, uint32_t& fileSizeOut);
    void close();

private:
#if defined(FIRMWARE_TARGET_ESP8266)
    fs::Dir dir_{};
    bool open_ = false;
#else
    fs::File dir_{};
#endif
};

// --- Network (Wi-Fi / HTTP / SNTP / OTA) ---
void httpCollectHeaders(HttpServer& server, const char* keys[], size_t count);
void httpOptimizeServer(HttpServer& server);
void wifiSleep();
void wifiWake();
void wifiStartSta(const char* ssid, const char* pass);
bool wifiIsConnected();
bool wifiStartAp(const char* ssid, const char* pass);
void wifiDisconnectAll();
void wifiFormatLocalIp(char* out, size_t cap);
void wifiFormatApIp(char* out, size_t cap);
void wifiPrepareApScan();
bool wifiScanNetworkEncrypted(int index);

void sntpStartUtc(const char* primary, const char* secondary, void (*onSynced)());
void sntpClearCallback();

uint32_t otaMaxFirmwareBytes();
bool otaBegin(uint32_t maxSpace);
bool otaValidateHeader(const uint8_t* data, size_t len);
size_t otaWrite(uint8_t* data, size_t len);
bool otaEnd(bool evenIfRemaining);
uint8_t otaErrorCode();

#endif  // INKSLIP_TARGET_EMBEDDED

}  // namespace platform

#include "platform_hal.h"

#if INKSLIP_TARGET_EMBEDDED
#include <LittleFS.h>
#include <SPI.h>
#if defined(FIRMWARE_TARGET_ESP8266)
#include <Updater.h>
#else
#include <Update.h>
#endif
#include <cstdio>

namespace platform {

namespace {

void formatIpAddress(const IPAddress& ip, char* out, size_t cap) {
    if (!out || cap == 0u) return;
    std::snprintf(out, cap, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}

}  // namespace

void endSerial() {
    Serial.end();
}

uint32_t freeHeapBytes() {
    return ESP.getFreeHeap();
}

void restart() {
    ESP.restart();
    for (;;) {
        delay(100);
    }
}

void spiEnd() {
    SPI.end();
}

fs::FS& internalFs() {
    return LittleFS;
}

void httpCollectHeaders(HttpServer& server, const char* keys[], size_t count) {
    server.collectHeaders(keys, count);
}

void wifiStartSta(const char* ssid, const char* pass) {
    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, pass);
}

bool wifiIsConnected() {
    return WiFi.status() == WL_CONNECTED;
}

void wifiFormatLocalIp(char* out, size_t cap) {
    formatIpAddress(WiFi.localIP(), out, cap);
}

void wifiFormatApIp(char* out, size_t cap) {
    formatIpAddress(WiFi.softAPIP(), out, cap);
}

void wifiPrepareApScan() {
    WiFi.mode(WIFI_AP_STA);
    delay(20);
}

size_t otaWrite(uint8_t* data, size_t len) {
    return Update.write(data, len);
}

bool otaEnd(bool evenIfRemaining) {
    return Update.end(evenIfRemaining);
}

uint8_t otaErrorCode() {
    return static_cast<uint8_t>(Update.getError());
}

}  // namespace platform
#endif  // INKSLIP_TARGET_EMBEDDED

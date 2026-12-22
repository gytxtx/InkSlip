#pragma once

#include "Arduino.h"
#include <array>
#include <cstdio>

#define PSTR(x) x
#define snprintf_P std::snprintf

using IPAddress = std::array<uint8_t, 4>;
enum { WIFI_STA, WIFI_AP, WL_CONNECTED, ENC_TYPE_NONE };
inline struct FakeWiFi {
    bool connected = false;
    bool apAvailable = true;
    void forceSleepWake() {}
    void persistent(bool) {}
    void mode(int) {}
    void begin(const char*, const char*) {}
    void disconnect(bool) { connected = false; }
    int status() const { return connected ? WL_CONNECTED : 0; }
    IPAddress localIP() const { return {192, 168, 1, 42}; }
    IPAddress softAPIP() const { return {192, 168, 4, 1}; }
    bool softAP(const char*, const char*, int, int, int) { return apAvailable; }
    int scanNetworks(bool, bool) { return 0; }
    void scanDelete() {}
    String SSID(int) const { return {}; }
    int RSSI(int) const { return 0; }
    int channel(int) const { return 0; }
    int encryptionType(int) const { return ENC_TYPE_NONE; }
} WiFi;

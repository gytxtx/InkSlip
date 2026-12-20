#pragma once

#include <cstddef>
#include <cstdint>
#include "telemetry.h"

namespace services {

struct LunarDate {
    uint16_t year = 0;
    uint8_t month = 0;      // 1..12
    uint8_t day = 0;        // 1..30
    bool isLeap = false;
    bool isEve = false;     // Last day of lunar 12th month (除夕)
    bool valid = false;
};

// Offline Gregorian-to-Chinese-Lunar conversion for 2020-01-01..2099-12-31.
// Uses a 324-byte table stored in Flash (PROGMEM on ESP8266, 0 bytes DRAM).
LunarDate gregorianToLunar(const telemetry::DateTime& localDate);

// Format lunar date or traditional festival (e.g. "冬月十一", "闰二月初五", "中秋节", "L11-11").
void formatLunar(const LunarDate& lunar, char* out, size_t cap, bool english = false);

}  // namespace services

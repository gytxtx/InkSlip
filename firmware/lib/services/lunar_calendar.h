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

enum class LunarFestivalId : uint8_t {
    kNone = 0,
    kEve = 1,
    kSpring = 2,
    kLantern = 3,
    kDragonBoat = 4,
    kQixi = 5,
    kMidAutumn = 6,
    kDoubleNinth = 7,
};

// Offline Gregorian-to-Chinese-Lunar conversion for 2020-01-01..2099-12-31.
// Uses a 324-byte table stored in Flash (PROGMEM on ESP8266, 0 bytes DRAM).
LunarDate gregorianToLunar(const telemetry::DateTime& localDate);

// Identify major traditional lunar festival (kNone if regular day).
LunarFestivalId lunarFestivalOf(const LunarDate& lunar);

// Format lunar date using caller-supplied localized labels (from unified i18n catalog).
void formatLunarWith(const LunarDate& lunar, char* out, size_t cap,
                     const char* leapPrefix, const char* festivalName,
                     const char* monthName, const char* dayName);

// Legacy convenience formatter (used by standalone service tests).
void formatLunar(const LunarDate& lunar, char* out, size_t cap, bool english = false);

}  // namespace services

#include "lunar_calendar.h"

#include <cstdio>
#include "progmem.h"

#define LUNAR_PROGMEM INKSLIP_PROGMEM
#define LUNAR_READ_U32(addr) INKSLIP_PGM_READ_U32((addr))

namespace services {

namespace {

// Authoritative Chinese lunar year descriptors for 2019..2099 (81 entries = 324 B).
// Bit 16: leap month length (1=30d, 0=29d)
// Bits 15..4: month 1..12 length (bit 15 = M1 .. bit 4 = M12; 1=30d, 0=29d)
// Bits 3..0: leap month number (0 = none, 1..12)
// Epoch: 2019-02-05 is Lunar 2019-01-01; 2020-01-25 is Lunar 2020-01-01.
static constexpr uint16_t kFirstLunarYear = 2019u;
static constexpr uint16_t kLastLunarYear = 2099u;

static const uint32_t kLunarInfo[kLastLunarYear - kFirstLunarYear + 1] LUNAR_PROGMEM = {
    0x0a930u,                                                                                     // 2019
    0x07954u, 0x06aa0u, 0x0ad50u, 0x05b52u, 0x04b60u, 0x0a6e6u, 0x0a4e0u, 0x0d260u, 0x0ea65u, 0x0d530u,  // 2020-2029
    0x05aa0u, 0x076a3u, 0x096d0u, 0x04afbu, 0x04ad0u, 0x0a4d0u, 0x1d0b6u, 0x0d250u, 0x0d520u, 0x0dd45u,  // 2030-2039
    0x0b5a0u, 0x056d0u, 0x055b2u, 0x049b0u, 0x0a577u, 0x0a4b0u, 0x0aa50u, 0x1b255u, 0x06d20u, 0x0ada0u,  // 2040-2049
    0x14b63u, 0x09370u, 0x049f8u, 0x04970u, 0x064b0u, 0x168a6u, 0x0ea50u, 0x06b20u, 0x1a6c4u, 0x0aae0u,  // 2050-2059
    0x0a2e0u, 0x0d2e3u, 0x0c960u, 0x0d557u, 0x0d4a0u, 0x0da50u, 0x05d55u, 0x056a0u, 0x0a6d0u, 0x055d4u,  // 2060-2069
    0x052d0u, 0x0a9b8u, 0x0a950u, 0x0b4a0u, 0x0b6a6u, 0x0ad50u, 0x055a0u, 0x0aba4u, 0x0a5b0u, 0x052b0u,  // 2070-2079
    0x0b273u, 0x06930u, 0x07337u, 0x06aa0u, 0x0ad50u, 0x14b55u, 0x04b60u, 0x0a570u, 0x054e4u, 0x0d160u,  // 2080-2089
    0x0e968u, 0x0d520u, 0x0daa0u, 0x16aa6u, 0x056d0u, 0x04ae0u, 0x0a9d4u, 0x0a2d0u, 0x0d150u, 0x0f252u,  // 2090-2099
};

uint32_t lunarCode(uint16_t year) {
    return LUNAR_READ_U32(&kLunarInfo[year - kFirstLunarYear]);
}

uint8_t leapMonth(uint32_t code) {
    return static_cast<uint8_t>(code & 0x0Fu);
}

uint8_t leapDays(uint32_t code) {
    if (!leapMonth(code)) return 0;
    return (code & 0x10000u) ? 30u : 29u;
}

uint8_t monthDays(uint32_t code, uint8_t month) {
    return (code & (0x10000u >> month)) ? 30u : 29u;
}

uint16_t yearDays(uint32_t code) {
    uint16_t sum = 348u;
    for (uint32_t mask = 0x8000u; mask > 0x0008u; mask >>= 1) {
        if (code & mask) ++sum;
    }
    return static_cast<uint16_t>(sum + leapDays(code));
}

// Days since 2019-02-05 (Lunar 2019-01-01).
// 2019-02-05 to 2020-01-01 is 330 days (2019 is non-leap: 23+31+30+31+30+31+31+30+31+30+31 = 330).
int32_t daysSinceLunar2019(const telemetry::DateTime& d) {
    static constexpr uint32_t kDaySec = 86400u;
    // Reuse telemetry::DateTime::seconds() which counts from 2020-01-01.
    const telemetry::DateTime midnight{d.year, d.month, d.day, 0, 0, 0};
    return 330 + static_cast<int32_t>(midnight.seconds() / kDaySec);
}

}  // namespace

LunarDate gregorianToLunar(const telemetry::DateTime& localDate) {
    LunarDate out{};
    if (!localDate.valid()) return out;

    int32_t offset = daysSinceLunar2019(localDate);
    if (offset < 0) return out;

    uint16_t y = kFirstLunarYear;
    uint32_t code = 0;
    for (; y <= kLastLunarYear; ++y) {
        code = lunarCode(y);
        const uint16_t yd = yearDays(code);
        if (offset < static_cast<int32_t>(yd)) break;
        offset -= yd;
    }
    if (y > kLastLunarYear) return out;

    const uint8_t leap = leapMonth(code);
    bool isLeap = false;
    uint8_t m = 1;
    uint8_t md = 0;
    for (; m <= 12; ++m) {
        if (leap > 0 && m == leap + 1 && !isLeap) {
            --m;
            isLeap = true;
            md = leapDays(code);
        } else {
            md = monthDays(code, m);
        }
        if (offset < static_cast<int32_t>(md)) break;
        offset -= md;
        if (isLeap && m == leap) {
            isLeap = false;
        }
    }

    out.year = y;
    out.month = m;
    out.day = static_cast<uint8_t>(offset + 1);
    out.isLeap = isLeap;
    out.isEve = (!isLeap && m == 12 && out.day == md);
    out.valid = true;
    return out;
}

LunarFestivalId lunarFestivalOf(const LunarDate& lunar) {
    if (!lunar.valid) return LunarFestivalId::kNone;
    if (lunar.isEve) return LunarFestivalId::kEve;
    if (!lunar.isLeap) {
        if (lunar.month == 1 && lunar.day == 1) return LunarFestivalId::kSpring;
        if (lunar.month == 1 && lunar.day == 15) return LunarFestivalId::kLantern;
        if (lunar.month == 5 && lunar.day == 5) return LunarFestivalId::kDragonBoat;
        if (lunar.month == 7 && lunar.day == 7) return LunarFestivalId::kQixi;
        if (lunar.month == 8 && lunar.day == 15) return LunarFestivalId::kMidAutumn;
        if (lunar.month == 9 && lunar.day == 9) return LunarFestivalId::kDoubleNinth;
    }
    return LunarFestivalId::kNone;
}

void formatLunarWith(const LunarDate& lunar, char* out, size_t cap,
                     const char* leapPrefix, const char* festivalName,
                     const char* monthName, const char* dayName) {
    if (!out || cap == 0) return;
    if (!lunar.valid) {
        out[0] = '\0';
        return;
    }
    if (festivalName && festivalName[0] != '\0') {
        std::snprintf(out, cap, "%s", festivalName);
        return;
    }
    std::snprintf(out, cap, "%s%s%s",
                  (lunar.isLeap && leapPrefix) ? leapPrefix : "",
                  monthName ? monthName : "",
                  dayName ? dayName : "");
}

void formatLunar(const LunarDate& lunar, char* out, size_t cap, bool english) {
    if (!out || cap == 0) return;
    if (!lunar.valid) {
        out[0] = '\0';
        return;
    }
    if (english) {
        std::snprintf(out, cap, "L%02u%s%02u",
                      static_cast<unsigned>(lunar.month),
                      lunar.isLeap ? "*" : "-",
                      static_cast<unsigned>(lunar.day));
        return;
    }

    static const char kFestivals[7][10] INKSLIP_PROGMEM = {
        "除夕", "春节", "元宵节", "端午节", "七夕", "中秋节", "重阳节",
    };
    const auto fest = lunarFestivalOf(lunar);
    char festBuf[10]{};
    const char* festName = nullptr;
    if (fest != LunarFestivalId::kNone) {
        INKSLIP_PGM_STRNCPY(festBuf, kFestivals[static_cast<size_t>(fest) - 1u], sizeof(festBuf) - 1u);
        festName = festBuf;
    }

    static const char kMonths[12][7] INKSLIP_PROGMEM = {
        "正月", "二月", "三月", "四月", "五月", "六月",
        "七月", "八月", "九月", "十月", "冬月", "腊月",
    };
    static const char kDays[30][7] INKSLIP_PROGMEM = {
        "初一", "初二", "初三", "初四", "初五", "初六", "初七", "初八", "初九", "初十",
        "十一", "十二", "十三", "十四", "十五", "十六", "十七", "十八", "十九", "二十",
        "廿一", "廿二", "廿三", "廿四", "廿五", "廿六", "廿七", "廿八", "廿九", "三十",
    };
    char monthBuf[7]{};
    char dayBuf[7]{};
    if (lunar.month >= 1 && lunar.month <= 12) {
        INKSLIP_PGM_STRNCPY(monthBuf, kMonths[lunar.month - 1], sizeof(monthBuf) - 1u);
    }
    if (lunar.day >= 1 && lunar.day <= 30) {
        INKSLIP_PGM_STRNCPY(dayBuf, kDays[lunar.day - 1], sizeof(dayBuf) - 1u);
    }
    formatLunarWith(lunar, out, cap, "闰", festName, monthBuf, dayBuf);
}

}  // namespace services

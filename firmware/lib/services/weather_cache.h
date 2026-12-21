#pragma once

#include <cstddef>
#include <cstdint>
#include "interfaces.h"
#include "record_store.h"

namespace services {

enum class WeatherCondCode : uint8_t {
    kCustom = 0,
    kClear = 1,
    kCloudy = 2,
    kOvercast = 3,
    kFog = 4,
    kDrizzle = 5,
    kRain = 6,
    kHeavyRain = 7,
    kSnow = 8,
    kShowers = 9,
    kSnowShowers = 10,
    kStorm = 11,
    kWindy = 12,
    kCount = 13,
};

enum class WeatherDaySlot : uint8_t {
    kCustom = 0,
    kToday = 1,
    kTomorrow = 2,
    kDay3 = 3,
    kCount = 4,
};

#pragma pack(push, 1)
struct WeatherForecastDay {
    char label[8] = {0};     // e.g. "Mon", "明天", "12/20"
    char cond[12] = {0};     // e.g. "Clear", "晴", "小雨"
    int8_t lowC = 0;
    int8_t highC = 0;
};

struct WeatherSnapshot {
    static constexpr uint16_t kVersion = 2;
    static constexpr int16_t kTempUnset = -32768;

    // Zero-initialized by default so static containers stay in .bss (ADR-0011).
    // Call empty() for an initialized blank snapshot, or WeatherStore::save() to stamp magic/version.
    char magic[4]{};
    uint16_t version = 0;
    uint8_t forecastCount = 0;  // 0..3
    uint8_t humidityPct = 0;    // 0..100 (0xFF = unknown)
    int16_t tempTenths = 0;
    int16_t minTenths = 0;
    int16_t maxTenths = 0;
    uint32_t updatedUtcSec = 0;  // telemetry::DateTime::seconds()
    char city[24]{};
    char condition[20]{};
    WeatherForecastDay days[3]{};
    // v2 structured codes (keep v1 prefix intact for seamless migration)
    uint8_t condCode = 0;             // WeatherCondCode (0 = custom text)
    uint8_t dayCondCodes[3]{};
    uint8_t dayLabelSlots[3]{};  // WeatherDaySlot (0 = custom label)
    uint32_t checksum = 0;

    static WeatherSnapshot empty() {
        WeatherSnapshot s{};
        s.magic[0] = 'R';
        s.magic[1] = 'W';
        s.magic[2] = 'T';
        s.magic[3] = 'H';
        s.version = kVersion;
        s.tempTenths = kTempUnset;
        s.minTenths = kTempUnset;
        s.maxTenths = kTempUnset;
        return s;
    }

    bool hasData() const {
        return tempTenths != kTempUnset && (condition[0] != '\0' || condCode != 0u);
    }
    bool isStale(uint32_t nowUtcSec, uint32_t maxAgeSec = 21600u) const {
        if (!hasData() || updatedUtcSec == 0 || nowUtcSec < updatedUtcSec) return false;
        return (nowUtcSec - updatedUtcSec) >= maxAgeSec;
    }
};
#pragma pack(pop)

// Checksummed, dual-copy durable outdoor weather cache (/var/state/weather.bin).
class WeatherStore {
public:
    static uint32_t computeChecksum(const WeatherSnapshot& snap);
    static bool validate(const WeatherSnapshot& snap);
    static bool load(const core::IRecordStore& store, WeatherSnapshot& out);
    static bool save(core::IRecordStore& store, WeatherSnapshot snap);

    static int roundTenths(int16_t tenths) {
        return (tenths >= 0) ? ((tenths + 5) / 10) : ((tenths - 5) / 10);
    }
    // Parse a decimal temperature string (e.g. "-0.5", "+23.45", "18") into tenths of a degree
    // within [-600, 700] without pulling libc strtof/strtod into Flash.
    static bool parseTenths(const char* text, int16_t& outTenths);
    // Format tenths of a degree with accurate sign for (-1.0, 0.0) (e.g. -5 -> "-0.5" + suffix).
    static void formatTenths(int16_t tenths, char* out, size_t cap, const char* suffix = "");

    static void formatSummary(const WeatherSnapshot& snap, char* out, size_t cap,
                              bool stale = false, const char* condOverride = nullptr);
    static void formatDetail(const WeatherSnapshot& snap, char* out, size_t cap,
                             bool stale = false, const char* condOverride = nullptr);
};

// Tracks daily indoor temperature & humidity extremes, resetting automatically on local day rollover.
class IndoorRangeTracker {
public:
    void observe(uint16_t localDayKey, float tempC, float humiPct) {
        if (!hasData_ || (localDayKey != 0 && dayKey_ != localDayKey)) {
            dayKey_ = localDayKey;
            minTemp_ = maxTemp_ = tempC;
            minHumi_ = maxHumi_ = humiPct;
            hasData_ = true;
            return;
        }
        if (tempC < minTemp_) minTemp_ = tempC;
        if (tempC > maxTemp_) maxTemp_ = tempC;
        if (humiPct < minHumi_) minHumi_ = humiPct;
        if (humiPct > maxHumi_) maxHumi_ = humiPct;
    }

    bool hasData() const { return hasData_; }
    float minTemp() const { return minTemp_; }
    float maxTemp() const { return maxTemp_; }
    float minHumi() const { return minHumi_; }
    float maxHumi() const { return maxHumi_; }

private:
    uint16_t dayKey_ = 0;
    float minTemp_ = 0;
    float maxTemp_ = 0;
    float minHumi_ = 0;
    float maxHumi_ = 0;
    bool hasData_ = false;
};

}  // namespace services

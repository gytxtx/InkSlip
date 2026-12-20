#pragma once

#include <cstddef>
#include <cstdint>
#include "stream_if.h"

namespace services {

#pragma pack(push, 1)
struct WeatherForecastDay {
    char label[8] = {0};     // e.g. "Mon", "明天", "12/20"
    char cond[12] = {0};     // e.g. "Clear", "晴", "小雨"
    int8_t lowC = 0;
    int8_t highC = 0;
};

struct WeatherSnapshot {
    static constexpr uint16_t kVersion = 1;
    static constexpr int16_t kTempUnset = -32768;

    char magic[4] = {'R', 'W', 'T', 'H'};
    uint16_t version = kVersion;
    uint8_t forecastCount = 0;  // 0..3
    uint8_t humidityPct = 0;    // 0..100 (0xFF = unknown)
    int16_t tempTenths = kTempUnset;
    int16_t minTenths = kTempUnset;
    int16_t maxTenths = kTempUnset;
    uint32_t updatedUtcSec = 0;  // telemetry::DateTime::seconds()
    char city[24] = {0};
    char condition[20] = {0};
    WeatherForecastDay days[3]{};
    uint32_t checksum = 0;

    bool hasData() const { return tempTenths != kTempUnset && condition[0] != '\0'; }
    bool isStale(uint32_t nowUtcSec, uint32_t maxAgeSec = 21600u) const {
        if (!hasData() || updatedUtcSec == 0 || nowUtcSec < updatedUtcSec) return false;
        return (nowUtcSec - updatedUtcSec) >= maxAgeSec;
    }
};
#pragma pack(pop)

// Checksummed, dual-copy durable outdoor weather cache (LittleFS /config/weather.bin).
class WeatherStore {
public:
    static uint32_t computeChecksum(const WeatherSnapshot& snap);
    static bool validate(const WeatherSnapshot& snap);
    static bool load(const hal::IIndexStore& store, WeatherSnapshot& out);
    static bool save(hal::IIndexStore& store, WeatherSnapshot snap);

    static void formatSummary(const WeatherSnapshot& snap, char* out, size_t cap, bool stale = false);
    static void formatDetail(const WeatherSnapshot& snap, char* out, size_t cap, bool stale = false);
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

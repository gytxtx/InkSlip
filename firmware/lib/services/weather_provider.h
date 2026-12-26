#pragma once

#include <cstddef>
#include <cstdint>
#include "config_generated.h"
#include "weather_cache.h"

namespace services {

enum class WeatherSyncState : uint8_t {
    kIdle = 0,
    kSyncing = 1,
    kOk = 2,
    kError = 3,
};

enum class WeatherSyncError : uint8_t {
    kNone = 0,
    kDisabled = 1,
    kMissingConfig = 2,
    kHttpsUnsupported = 3,
    kNoWifiCreds = 4,
    kWifiTimeout = 5,
    kHttpConnect = 6,
    kHttpStatus = 7,
    kHttpTimeout = 8,
    kResponseTooLarge = 9,
    kParseFailed = 10,
    kStorageFailed = 11,
    kCanceled = 12,
};

// Zero-initialized runtime sync status so static AppRuntime stays in .bss.
struct WeatherSyncStatus {
    WeatherSyncState state = WeatherSyncState::kIdle;
    WeatherSyncError error = WeatherSyncError::kNone;
    uint8_t consecutiveFailures = 0u;
    uint32_t lastAttemptUtcSec = 0u;
    uint32_t lastSuccessUtcSec = 0u;
};

struct HttpRequestSpec {
    char host[64]{};
    uint16_t port = 0u;  // Zero-initialized to prevent GCC emitting a 258 B .rodata template in DRAM.
    char path[192]{};
};

const char* weatherSyncStateTag(WeatherSyncState state);
const char* weatherSyncErrorTag(WeatherSyncError error);
uint8_t weatherProviderStepCount(WeatherProvider provider);

// Exponential backoff for automatic retries: 1st fail -> 5 min, 2nd -> 15 min, >=3rd -> 60 min
// (capped by configured intervalMinutes when intervalMinutes < 60).
uint32_t weatherSyncRetryDelayMs(uint16_t intervalMinutes, uint8_t consecutiveFailures);

// Percent-encodes UTF-8 query parameter bytes into dst[dstCap]. Returns false on truncation.
bool urlEncodePercent(const char* src, char* dst, size_t dstCap);

// Builds pure-HTTP request parameters for step 0..(stepCount-1).
bool buildWeatherRequest(WeatherProvider provider, const char* location, const char* apiKey,
                         uint8_t step, HttpRequestSpec& out, WeatherSyncError& err);

WeatherCondCode mapSeniverseCode(int code);
WeatherCondCode mapChineseWeatherText(const char* utf8Text);

// Zero-heap parsers for supported pure-HTTP providers (ADR-0029).
// Multi-step providers accumulate into a staged WeatherSnapshot and only commit atomically
// after finalizeSyncedWeather() succeeds.
bool parseSeniverseNow(const char* json, WeatherSnapshot& inout);
bool parseSeniverseDaily(const char* json, WeatherSnapshot& inout);
bool parseAmapLive(const char* json, WeatherSnapshot& inout);
bool parseAmapForecast(const char* json, WeatherSnapshot& inout);
bool parseCustomHttpWeather(const char* json, uint32_t utcSec, WeatherSnapshot& out);

bool finalizeSyncedWeather(WeatherSnapshot& snap, uint32_t utcSec);

}  // namespace services

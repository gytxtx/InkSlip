#pragma once

#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "api_contract_generated.h"
#include "chunked_json_writer.h"
#include "config_generated.h"
#include "memo_slip.h"
#include "progmem.h"
#include "weather_cache.h"
#include "weather_provider.h"
#include "telemetry.h"

namespace services {

namespace json_detail {

// Single-pass, zero-heap JSON cursor for flat and 1-level nested payloads.
class Cursor {
public:
    explicit Cursor(const char* src) : p_(src ? src : "") {}

    void skipWs() {
        while (*p_ == ' ' || *p_ == '\t' || *p_ == '\r' || *p_ == '\n') ++p_;
    }

    char peek() const { return *p_; }

    bool consume(char ch) {
        skipWs();
        if (*p_ != ch) return false;
        ++p_;
        return true;
    }

    bool atEnd() {
        skipWs();
        return *p_ == '\0';
    }

    // Decodes a JSON string into dst[cap]. Supports standard single-char escapes.
    bool readString(char* dst, size_t cap) {
        skipWs();
        if (*p_ != '"' || !dst || cap == 0u) return false;
        ++p_;
        size_t n = 0u;
        while (*p_ != '"') {
            unsigned char c = static_cast<unsigned char>(*p_);
            if (c == '\0' || c < 0x20u) return false;
            if (c == '\\') {
                ++p_;
                switch (*p_) {
                    case '"': c = '"'; break;
                    case '\\': c = '\\'; break;
                    case '/': c = '/'; break;
                    case 'n': c = '\n'; break;
                    case 'r': c = '\r'; break;
                    case 't': c = '\t'; break;
                    case 'b': c = '\b'; break;
                    case 'f': c = '\f'; break;
                    default: return false;
                }
            }
            if (n + 1u >= cap) return false;
            dst[n++] = static_cast<char>(c);
            ++p_;
        }
        ++p_;
        dst[n] = '\0';
        return true;
    }

    bool readBool(bool& out) {
        skipWs();
        if (std::strncmp(p_, "true", 4u) == 0 && isDelim(p_[4])) {
            p_ += 4;
            out = true;
            return true;
        }
        if (std::strncmp(p_, "false", 5u) == 0 && isDelim(p_[5])) {
            p_ += 5;
            out = false;
            return true;
        }
        return false;
    }

    bool readUint32(uint32_t& out) {
        skipWs();
        if (*p_ < '0' || *p_ > '9') return false;
        if (*p_ == '0' && p_[1] >= '0' && p_[1] <= '9') return false;  // leading zero
        uint32_t v = 0u;
        while (*p_ >= '0' && *p_ <= '9') {
            const uint32_t d = static_cast<uint32_t>(*p_ - '0');
            if (v > (UINT32_MAX - d) / 10u) return false;
            v = v * 10u + d;
            ++p_;
        }
        if (!isDelim(*p_)) return false;
        out = v;
        return true;
    }

    bool readInt32(int32_t& out) {
        skipWs();
        bool neg = false;
        if (*p_ == '-') {
            neg = true;
            ++p_;
        }
        if (*p_ < '0' || *p_ > '9') return false;
        if (*p_ == '0' && p_[1] >= '0' && p_[1] <= '9') return false;
        const uint32_t limit = neg ? (static_cast<uint32_t>(INT32_MAX) + 1u)
                                   : static_cast<uint32_t>(INT32_MAX);
        uint32_t mag = 0u;
        while (*p_ >= '0' && *p_ <= '9') {
            const uint32_t d = static_cast<uint32_t>(*p_ - '0');
            if (mag > (limit - d) / 10u) return false;
            mag = mag * 10u + d;
            ++p_;
        }
        if (!isDelim(*p_)) return false;
        out = neg ? static_cast<int32_t>(0u - mag) : static_cast<int32_t>(mag);
        return true;
    }

private:
    static bool isDelim(char c) {
        return c == '\0' || c == ',' || c == '}' || c == ']' ||
               c == ' ' || c == '\t' || c == '\r' || c == '\n';
    }

    const char* p_;
};

template <size_t N>
inline void writeKeyPgm(ChunkedJsonWriter<N>& w, const char* pgmKey) {
    char key[24];
    INKSLIP_PGM_STRNCPY(key, pgmKey, sizeof(key));
    key[sizeof(key) - 1u] = '\0';
    w.key(key);
}

}  // namespace json_detail

// System API uses Unix seconds. Runtime/RTC calendar arithmetic starts in 2020.
inline constexpr uint32_t kUnix2020 = 1577836800u;
inline uint32_t systemUnixSeconds(uint32_t seconds) { return kUnix2020 + seconds; }

// Check the full platform timestamp before narrowing a 64-bit SNTP result.
inline bool runtimeUtcSeconds(int64_t unixTime, uint32_t& seconds) {
    if (unixTime < kUnix2020 || unixTime > UINT32_MAX) return false;
    const auto utc = static_cast<uint32_t>(unixTime) - kUnix2020;
    if (!telemetry::DateTime::fromSeconds(utc).valid()) return false;
    seconds = utc;
    return true;
}

inline bool parseSystemTimeJson(const char* json, uint32_t& seconds) {
    if (!json) return false;
    json_detail::Cursor cur(json);
    char key[24];
    uint32_t unixTime;
    if (!cur.consume('{') || !cur.readString(key, sizeof(key)) ||
        INKSLIP_PGM_STRCMP(key, api::kModelSystemTimeRequestUtcSeconds) != 0 ||
        !cur.consume(':') || !cur.readUint32(unixTime) || !cur.consume('}') || !cur.atEnd()) {
        return false;
    }
    return runtimeUtcSeconds(unixTime, seconds);
}

// Serializes all ConfigAccess::kPublic fields into a JSON object.
template <size_t N>
inline bool writePublicConfigJson(const Config& cfg, ChunkedJsonWriter<N>& w) {
    w.objectStart();
    char val[100];
    const size_t count = configFieldCount();
    for (size_t i = 0; i < count; ++i) {
        const ConfigFieldMeta meta = configFieldAt(i);
        if (meta.access != ConfigAccess::kPublic) continue;
        w.key(meta.id);
        const auto* base = reinterpret_cast<const uint8_t*>(&cfg) + meta.offset;
        switch (meta.type) {
            case ConfigType::kText:
            case ConfigType::kChoice:
                if (!configFormatField(cfg, i, val, sizeof(val))) return false;
                w.str(val);
                break;
            case ConfigType::kBool: {
                bool v = false;
                std::memcpy(&v, base, sizeof(v));
                w.boolean(v);
                break;
            }
            case ConfigType::kU8:
                w.u32(*base);
                break;
            case ConfigType::kU16: {
                uint16_t v = 0;
                std::memcpy(&v, base, sizeof(v));
                w.u32(v);
                break;
            }
            case ConfigType::kI16: {
                int16_t v = 0;
                std::memcpy(&v, base, sizeof(v));
                w.i32(v);
                break;
            }
            case ConfigType::kU32: {
                uint32_t v = 0;
                std::memcpy(&v, base, sizeof(v));
                w.u32(v);
                break;
            }
        }
    }
    w.objectEnd();
    return w.ok();
}

// Applies a JSON object patch to scratch (a caller-owned copy of Config).
// Accepts ConfigAccess::kPublic and kWriteOnly fields; rejects kInternal, unknown keys,
// type mismatches, and out-of-range values. Caller commits scratch only when true is returned.
inline bool applyConfigPatchJson(const char* json, Config& scratch) {
    if (!json) return false;
    json_detail::Cursor cur(json);
    if (!cur.consume('{')) return false;
    cur.skipWs();
    if (cur.peek() == '}') {
        (void)cur.consume('}');
        return cur.atEnd();
    }

    char key[24];
    char val[96];
    for (;;) {
        if (!cur.readString(key, sizeof(key))) return false;
        if (!cur.consume(':')) return false;

        const size_t idx = findConfigField(key);
        if (idx >= configFieldCount()) return false;
        const ConfigFieldMeta meta = configFieldAt(idx);
        if (meta.access == ConfigAccess::kInternal) return false;

        switch (meta.type) {
            case ConfigType::kText:
            case ConfigType::kChoice:
                if (!cur.readString(val, sizeof(val))) return false;
                if (!configParseField(scratch, idx, val)) return false;
                break;
            case ConfigType::kBool: {
                bool b = false;
                if (!cur.readBool(b)) return false;
                if (!configParseField(scratch, idx, b ? "true" : "false")) return false;
                break;
            }
            case ConfigType::kU8:
            case ConfigType::kU16:
            case ConfigType::kU32: {
                uint32_t u = 0;
                if (!cur.readUint32(u)) return false;
                std::snprintf(val, sizeof(val), "%lu", static_cast<unsigned long>(u));
                if (!configParseField(scratch, idx, val)) return false;
                break;
            }
            case ConfigType::kI16: {
                int32_t s = 0;
                if (!cur.readInt32(s)) return false;
                std::snprintf(val, sizeof(val), "%ld", static_cast<long>(s));
                if (!configParseField(scratch, idx, val)) return false;
                break;
            }
        }

        cur.skipWs();
        if (cur.peek() == ',') {
            (void)cur.consume(',');
            continue;
        }
        if (cur.peek() == '}') {
            (void)cur.consume('}');
            break;
        }
        return false;
    }
    return cur.atEnd();
}

template <size_t N>
inline bool writeMemoSlipJson(const MemoSlip& slip, ChunkedJsonWriter<N>& w) {
    w.objectStart();
    json_detail::writeKeyPgm(w, api::kModelMemoSlipTitle);
    w.str(slip.title);
    json_detail::writeKeyPgm(w, api::kModelMemoSlipBody);
    w.str(slip.body);
    json_detail::writeKeyPgm(w, api::kModelMemoSlipQrPayload);
    w.str(slip.qrPayload);
    w.objectEnd();
    return w.ok();
}

inline bool parseMemoSlipJson(const char* json, MemoSlip& out) {
    out.clear();
    if (!json) return false;
    json_detail::Cursor cur(json);
    if (!cur.consume('{')) return false;
    cur.skipWs();
    if (cur.peek() == '}') {
        (void)cur.consume('}');
        return cur.atEnd();
    }

    char key[24];
    for (;;) {
        if (!cur.readString(key, sizeof(key))) return false;
        if (!cur.consume(':')) return false;

        if (INKSLIP_PGM_STRCMP(key, api::kModelMemoSlipTitle) == 0) {
            if (!cur.readString(out.title, sizeof(out.title))) return false;
        } else if (INKSLIP_PGM_STRCMP(key, api::kModelMemoSlipBody) == 0) {
            if (!cur.readString(out.body, sizeof(out.body))) return false;
        } else if (INKSLIP_PGM_STRCMP(key, api::kModelMemoSlipQrPayload) == 0) {
            if (!cur.readString(out.qrPayload, sizeof(out.qrPayload))) return false;
        } else {
            return false;
        }

        cur.skipWs();
        if (cur.peek() == ',') {
            (void)cur.consume(',');
            continue;
        }
        if (cur.peek() == '}') {
            (void)cur.consume('}');
            break;
        }
        return false;
    }
    return cur.atEnd();
}

template <size_t N>
inline bool writeWeatherStatusJson(const WeatherSnapshot& snap, bool stale,
                                   bool indoorSupported, bool indoorValid,
                                   int16_t indoorTempTenths, uint8_t indoorHumiPct,
                                   const IndoorRangeTracker& indoorRange,
                                   const WeatherSyncStatus& sync,
                                   ChunkedJsonWriter<N>& w) {
    w.objectStart();
    const bool hasW = snap.hasData();
    json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseHasWeather);
    w.boolean(hasW);
    json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseStale);
    w.boolean(hasW && stale);
    if (hasW) {
        json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseCity);
        w.str(snap.city);
        json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseCondition);
        w.str(snap.condition);
        json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseCondCode);
        w.u32(snap.condCode);
        json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseTempTenths);
        w.i32(snap.tempTenths);
        if (snap.minTenths != WeatherSnapshot::kTempUnset) {
            json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseMinTenths);
            w.i32(snap.minTenths);
        }
        if (snap.maxTenths != WeatherSnapshot::kTempUnset) {
            json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseMaxTenths);
            w.i32(snap.maxTenths);
        }
        if (snap.humidityPct <= 100u) {
            json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseHumidityPct);
            w.u32(snap.humidityPct);
        }
        if (snap.windScale <= 17u) {
            json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseWindScale);
            w.u32(snap.windScale);
        }
        json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseUpdatedUtcSec);
        w.u32(snap.updatedUtcSec);
        json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseDays);
        w.arrayStart();
        for (uint8_t i = 0u; i < snap.forecastCount && i < 3u; ++i) {
            w.objectStart();
            json_detail::writeKeyPgm(w, api::kModelWeatherDayLabel);
            w.str(snap.days[i].label);
            json_detail::writeKeyPgm(w, api::kModelWeatherDayCond);
            w.str(snap.days[i].cond);
            json_detail::writeKeyPgm(w, api::kModelWeatherDayLowC);
            w.i32(snap.days[i].lowC);
            json_detail::writeKeyPgm(w, api::kModelWeatherDayHighC);
            w.i32(snap.days[i].highC);
            json_detail::writeKeyPgm(w, api::kModelWeatherDayCondCode);
            w.u32(snap.dayCondCodes[i]);
            json_detail::writeKeyPgm(w, api::kModelWeatherDayLabelSlot);
            w.u32(snap.dayLabelSlots[i]);
            if (snap.dayPopPct[i] <= 100u) {
                json_detail::writeKeyPgm(w, api::kModelWeatherDayPopPct);
                w.u32(snap.dayPopPct[i]);
            }
            w.objectEnd();
        }
        w.arrayEnd();
    }
    json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseIndoorSupported);
    w.boolean(indoorSupported);
    json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseIndoorValid);
    w.boolean(indoorValid);
    if (indoorValid) {
        json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseIndoorTempTenths);
        w.i32(indoorTempTenths);
        json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseIndoorHumiPct);
        w.u32(indoorHumiPct);
    }
    json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseIndoorRangeValid);
    w.boolean(indoorRange.hasData());
    if (indoorRange.hasData()) {
        auto toTenths = [](float c) -> int32_t {
            return static_cast<int32_t>(c >= 0.0f ? (c * 10.0f + 0.5f) : (c * 10.0f - 0.5f));
        };
        auto toPct = [](float h) -> uint32_t {
            if (h < 0.0f) return 0u;
            if (h > 100.0f) return 100u;
            return static_cast<uint32_t>(h + 0.5f);
        };
        json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseIndoorMinTempTenths);
        w.i32(toTenths(indoorRange.minTemp()));
        json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseIndoorMaxTempTenths);
        w.i32(toTenths(indoorRange.maxTemp()));
        json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseIndoorMinHumiPct);
        w.u32(toPct(indoorRange.minHumi()));
        json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseIndoorMaxHumiPct);
        w.u32(toPct(indoorRange.maxHumi()));
    }
    json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseSyncState);
    w.str(weatherSyncStateTag(sync.state));
    json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseSyncLastAttemptUtcSec);
    w.u32(sync.lastAttemptUtcSec);
    json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseSyncLastSuccessUtcSec);
    w.u32(sync.lastSuccessUtcSec);
    json_detail::writeKeyPgm(w, api::kModelWeatherStatusResponseSyncError);
    w.str(weatherSyncErrorTag(sync.error));
    w.objectEnd();
    return w.ok();
}

template <size_t N>
inline bool writeWeatherJson(const WeatherSnapshot& snap, ChunkedJsonWriter<N>& w) {
    w.objectStart();
    json_detail::writeKeyPgm(w, api::kModelWeatherPayloadCity);
    w.str(snap.city);
    json_detail::writeKeyPgm(w, api::kModelWeatherPayloadCondition);
    w.str(snap.condition);
    json_detail::writeKeyPgm(w, api::kModelWeatherPayloadCondCode);
    w.u32(snap.condCode);
    json_detail::writeKeyPgm(w, api::kModelWeatherPayloadTempTenths);
    w.i32(snap.tempTenths);
    json_detail::writeKeyPgm(w, api::kModelWeatherPayloadMinTenths);
    w.i32(snap.minTenths);
    json_detail::writeKeyPgm(w, api::kModelWeatherPayloadMaxTenths);
    w.i32(snap.maxTenths);
    if (snap.humidityPct <= 100u) {
        json_detail::writeKeyPgm(w, api::kModelWeatherPayloadHumidityPct);
        w.u32(snap.humidityPct);
    }
    if (snap.windScale <= 17u) {
        json_detail::writeKeyPgm(w, api::kModelWeatherPayloadWindScale);
        w.u32(snap.windScale);
    }
    json_detail::writeKeyPgm(w, api::kModelWeatherPayloadUpdatedUtcSec);
    w.u32(snap.updatedUtcSec);
    json_detail::writeKeyPgm(w, api::kModelWeatherPayloadDays);
    w.arrayStart();
    for (uint8_t i = 0u; i < snap.forecastCount && i < 3u; ++i) {
        w.objectStart();
        json_detail::writeKeyPgm(w, api::kModelWeatherDayLabel);
        w.str(snap.days[i].label);
        json_detail::writeKeyPgm(w, api::kModelWeatherDayCond);
        w.str(snap.days[i].cond);
        json_detail::writeKeyPgm(w, api::kModelWeatherDayLowC);
        w.i32(snap.days[i].lowC);
        json_detail::writeKeyPgm(w, api::kModelWeatherDayHighC);
        w.i32(snap.days[i].highC);
        json_detail::writeKeyPgm(w, api::kModelWeatherDayCondCode);
        w.u32(snap.dayCondCodes[i]);
        json_detail::writeKeyPgm(w, api::kModelWeatherDayLabelSlot);
        w.u32(snap.dayLabelSlots[i]);
        if (snap.dayPopPct[i] <= 100u) {
            json_detail::writeKeyPgm(w, api::kModelWeatherDayPopPct);
            w.u32(snap.dayPopPct[i]);
        }
        w.objectEnd();
    }
    w.arrayEnd();
    w.objectEnd();
    return w.ok();
}

inline bool parseWeatherJson(const char* json, uint32_t fallbackUtcSec, WeatherSnapshot& out) {
    out = WeatherSnapshot::empty();
    out.humidityPct = 0xFFu;
    out.updatedUtcSec = fallbackUtcSec;
    if (!json) return false;

    json_detail::Cursor cur(json);
    if (!cur.consume('{')) return false;
    cur.skipWs();
    if (cur.peek() == '}') return false;  // tempTenths is required

    bool hasTemp = false;
    char key[24];
    for (;;) {
        if (!cur.readString(key, sizeof(key))) return false;
        if (!cur.consume(':')) return false;

        if (INKSLIP_PGM_STRCMP(key, api::kModelWeatherPayloadCity) == 0) {
            if (!cur.readString(out.city, sizeof(out.city))) return false;
        } else if (INKSLIP_PGM_STRCMP(key, api::kModelWeatherPayloadCondition) == 0) {
            if (!cur.readString(out.condition, sizeof(out.condition))) return false;
        } else if (INKSLIP_PGM_STRCMP(key, api::kModelWeatherPayloadCondCode) == 0) {
            uint32_t c = 0;
            if (!cur.readUint32(c) || c >= static_cast<uint32_t>(WeatherCondCode::kCount)) return false;
            out.condCode = static_cast<uint8_t>(c);
        } else if (INKSLIP_PGM_STRCMP(key, api::kModelWeatherPayloadTempTenths) == 0) {
            int32_t t = 0;
            if (!cur.readInt32(t) || t < -600 || t > 700) return false;
            out.tempTenths = static_cast<int16_t>(t);
            hasTemp = true;
        } else if (INKSLIP_PGM_STRCMP(key, api::kModelWeatherPayloadMinTenths) == 0) {
            int32_t t = 0;
            if (!cur.readInt32(t) || t < -600 || t > 700) return false;
            out.minTenths = static_cast<int16_t>(t);
        } else if (INKSLIP_PGM_STRCMP(key, api::kModelWeatherPayloadMaxTenths) == 0) {
            int32_t t = 0;
            if (!cur.readInt32(t) || t < -600 || t > 700) return false;
            out.maxTenths = static_cast<int16_t>(t);
        } else if (INKSLIP_PGM_STRCMP(key, api::kModelWeatherPayloadHumidityPct) == 0) {
            uint32_t h = 0;
            if (!cur.readUint32(h) || (h > 100u && h != 0xFFu)) return false;
            out.humidityPct = static_cast<uint8_t>(h);
        } else if (INKSLIP_PGM_STRCMP(key, api::kModelWeatherPayloadWindScale) == 0) {
            uint32_t ws = 0;
            if (!cur.readUint32(ws) || (ws > 17u && ws != 0xFFu)) return false;
            out.windScale = static_cast<uint8_t>(ws);
        } else if (INKSLIP_PGM_STRCMP(key, api::kModelWeatherPayloadUpdatedUtcSec) == 0) {
            uint32_t u = 0;
            if (!cur.readUint32(u)) return false;
            out.updatedUtcSec = u;
        } else if (INKSLIP_PGM_STRCMP(key, api::kModelWeatherPayloadDays) == 0) {
            if (!cur.consume('[')) return false;
            cur.skipWs();
            out.forecastCount = 0u;
            if (cur.peek() == ']') {
                (void)cur.consume(']');
            } else {
                for (;;) {
                    if (out.forecastCount >= 3u) return false;
                    if (!cur.consume('{')) return false;
                    WeatherForecastDay& day = out.days[out.forecastCount];
                    uint8_t& dCond = out.dayCondCodes[out.forecastCount];
                    uint8_t& dSlot = out.dayLabelSlots[out.forecastCount];
                    uint8_t& dPop = out.dayPopPct[out.forecastCount];
                    bool hasLow = false;
                    bool hasHigh = false;
                    cur.skipWs();
                    if (cur.peek() == '}') return false;
                    for (;;) {
                        if (!cur.readString(key, sizeof(key))) return false;
                        if (!cur.consume(':')) return false;
                        if (INKSLIP_PGM_STRCMP(key, api::kModelWeatherDayLabel) == 0) {
                            if (!cur.readString(day.label, sizeof(day.label))) return false;
                        } else if (INKSLIP_PGM_STRCMP(key, api::kModelWeatherDayCond) == 0) {
                            if (!cur.readString(day.cond, sizeof(day.cond))) return false;
                        } else if (INKSLIP_PGM_STRCMP(key, api::kModelWeatherDayLowC) == 0) {
                            int32_t v = 0;
                            if (!cur.readInt32(v) || v < -60 || v > 70) return false;
                            day.lowC = static_cast<int8_t>(v);
                            hasLow = true;
                        } else if (INKSLIP_PGM_STRCMP(key, api::kModelWeatherDayHighC) == 0) {
                            int32_t v = 0;
                            if (!cur.readInt32(v) || v < -60 || v > 70) return false;
                            day.highC = static_cast<int8_t>(v);
                            hasHigh = true;
                        } else if (INKSLIP_PGM_STRCMP(key, api::kModelWeatherDayCondCode) == 0) {
                            uint32_t c = 0;
                            if (!cur.readUint32(c) || c >= static_cast<uint32_t>(WeatherCondCode::kCount)) return false;
                            dCond = static_cast<uint8_t>(c);
                        } else if (INKSLIP_PGM_STRCMP(key, api::kModelWeatherDayLabelSlot) == 0) {
                            uint32_t s = 0;
                            if (!cur.readUint32(s) || s >= static_cast<uint32_t>(WeatherDaySlot::kCount)) return false;
                            dSlot = static_cast<uint8_t>(s);
                        } else if (INKSLIP_PGM_STRCMP(key, api::kModelWeatherDayPopPct) == 0) {
                            uint32_t p = 0;
                            if (!cur.readUint32(p) || (p > 100u && p != 0xFFu)) return false;
                            dPop = static_cast<uint8_t>(p);
                        } else {
                            return false;
                        }
                        cur.skipWs();
                        if (cur.peek() == ',') {
                            (void)cur.consume(',');
                            continue;
                        }
                        if (cur.peek() == '}') {
                            (void)cur.consume('}');
                            break;
                        }
                        return false;
                    }
                    if (!hasLow || !hasHigh) return false;
                    ++out.forecastCount;
                    cur.skipWs();
                    if (cur.peek() == ',') {
                        (void)cur.consume(',');
                        continue;
                    }
                    if (cur.peek() == ']') {
                        (void)cur.consume(']');
                        break;
                    }
                    return false;
                }
            }
        } else {
            return false;
        }

        cur.skipWs();
        if (cur.peek() == ',') {
            (void)cur.consume(',');
            continue;
        }
        if (cur.peek() == '}') {
            (void)cur.consume('}');
            break;
        }
        return false;
    }

    if (!cur.atEnd() || !hasTemp || !out.hasData()) return false;
    out.checksum = WeatherStore::computeChecksum(out);
    return WeatherStore::validate(out);
}

}  // namespace services

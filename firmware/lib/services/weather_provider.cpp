#include "weather_provider.h"

#include <cstdlib>
#include <cstring>
#include "api_codecs.h"
#include "progmem.h"

namespace services {

namespace {

constexpr uint8_t kMaxJsonDepth = 8u;

bool isUnreservedUrlChar(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
           c == '-' || c == '_' || c == '.' || c == '~' || c == ':' || c == ',';
}

char hexDigit(uint8_t v) { return static_cast<char>(v < 10u ? ('0' + v) : ('A' + (v - 10u))); }

bool appendStr(char* dst, size_t cap, size_t& pos, const char* s) {
    if (!s) return true;
    while (*s) {
        if (pos + 1u >= cap) return false;
        dst[pos++] = *s++;
    }
    dst[pos] = '\0';
    return true;
}

bool appendPgm(char* dst, size_t cap, size_t& pos, const char* pgmStr) {
    if (!pgmStr) return true;
    for (;;) {
        const char c = static_cast<char>(INKSLIP_PGM_READ_U8(pgmStr++));
        if (c == '\0') break;
        if (pos + 1u >= cap) return false;
        dst[pos++] = c;
    }
    dst[pos] = '\0';
    return true;
}

bool appendEncoded(char* dst, size_t cap, size_t& pos, const char* s) {
    if (!s) return true;
    char tmp[128];
    if (!urlEncodePercent(s, tmp, sizeof(tmp))) return false;
    return appendStr(dst, cap, pos, tmp);
}

bool startsWithNoCasePgm(const char* s, const char* pgmPrefix) {
    if (!s || !pgmPrefix) return false;
    for (;;) {
        unsigned char b = INKSLIP_PGM_READ_U8(pgmPrefix++);
        if (b == 0u) return true;
        unsigned char a = static_cast<unsigned char>(*s++);
        if (a >= 'A' && a <= 'Z') a = static_cast<unsigned char>(a + ('a' - 'A'));
        if (b >= 'A' && b <= 'Z') b = static_cast<unsigned char>(b + ('a' - 'A'));
        if (a != b) return false;
    }
}

void copyTruncUtf8(char* dst, size_t cap, const char* src) {
    if (!dst || cap == 0u) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t i = 0u;
    while (src[i] != '\0' && i + 1u < cap) {
        const unsigned char c = static_cast<unsigned char>(src[i]);
        size_t len = 1u;
        if ((c & 0xE0u) == 0xC0u) len = 2u;
        else if ((c & 0xF0u) == 0xE0u) len = 3u;
        else if ((c & 0xF8u) == 0xF0u) len = 4u;
        if (i + len >= cap) break;
        for (size_t k = 0u; k < len && src[i + k] != '\0'; ++k) {
            dst[i + k] = src[i + k];
        }
        i += len;
    }
    dst[i] = '\0';
}

bool parseIntRange(const char* s, int minVal, int maxVal, int& out) {
    if (!s || *s == '\0') return false;
    while (*s == ' ' || *s == '\t') ++s;
    bool neg = false;
    if (*s == '-') {
        neg = true;
        ++s;
    } else if (*s == '+') {
        ++s;
    }
    if (*s < '0' || *s > '9') return false;
    int val = 0;
    while (*s >= '0' && *s <= '9') {
        val = val * 10 + (*s - '0');
        if (val > 100000) return false;
        ++s;
    }
    if (*s == '.') {
        ++s;
        if (*s >= '5' && *s <= '9') ++val;
        while (*s >= '0' && *s <= '9') ++s;
    }
    while (*s == ' ' || *s == '\t') ++s;
    if (*s != '\0') return false;
    if (neg) val = -val;
    if (val < minVal || val > maxVal) return false;
    out = val;
    return true;
}

class FlexJson {
public:
    explicit FlexJson(const char* src) : p_(src ? src : "") {}

    void skipWs() {
        while (*p_ == ' ' || *p_ == '\t' || *p_ == '\r' || *p_ == '\n') ++p_;
    }

    char peek() {
        skipWs();
        return *p_;
    }

    bool consume(char ch) {
        skipWs();
        if (*p_ != ch) return false;
        ++p_;
        return true;
    }

    bool readString(char* dst, size_t cap) {
        skipWs();
        if (*p_ != '"') return false;
        ++p_;
        size_t n = 0u;
        auto pushByte = [&](char b) {
            if (dst && cap > 0u && n + 1u < cap) dst[n++] = b;
        };
        while (*p_ != '"') {
            unsigned char c = static_cast<unsigned char>(*p_);
            if (c == '\0' || c < 0x20u) return false;
            if (c == '\\') {
                ++p_;
                const char esc = *p_;
                if (esc == '\0') return false;
                if (esc == 'u') {
                    uint32_t cp = 0u;
                    for (int i = 0; i < 4; ++i) {
                        ++p_;
                        const char h = *p_;
                        uint32_t d = 0u;
                        if (h >= '0' && h <= '9') d = static_cast<uint32_t>(h - '0');
                        else if (h >= 'a' && h <= 'f') d = 10u + static_cast<uint32_t>(h - 'a');
                        else if (h >= 'A' && h <= 'F') d = 10u + static_cast<uint32_t>(h - 'A');
                        else return false;
                        cp = (cp << 4u) | d;
                    }
                    if (cp < 0x80u) {
                        pushByte(static_cast<char>(cp));
                    } else if (cp < 0x800u) {
                        if (!dst || cap == 0u || n + 2u < cap) {
                            pushByte(static_cast<char>(0xC0u | (cp >> 6u)));
                            pushByte(static_cast<char>(0x80u | (cp & 0x3Fu)));
                        }
                    } else {
                        if (!dst || cap == 0u || n + 3u < cap) {
                            pushByte(static_cast<char>(0xE0u | (cp >> 12u)));
                            pushByte(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
                            pushByte(static_cast<char>(0x80u | (cp & 0x3Fu)));
                        }
                    }
                    ++p_;
                    continue;
                }
                switch (esc) {
                    case '"': pushByte('"'); break;
                    case '\\': pushByte('\\'); break;
                    case '/': pushByte('/'); break;
                    case 'n': pushByte('\n'); break;
                    case 'r': pushByte('\r'); break;
                    case 't': pushByte('\t'); break;
                    case 'b': pushByte('\b'); break;
                    case 'f': pushByte('\f'); break;
                    default: return false;
                }
                ++p_;
                continue;
            }
            pushByte(static_cast<char>(c));
            ++p_;
        }
        ++p_;
        if (dst && cap > 0u) dst[n] = '\0';
        return true;
    }

    bool readScalarText(char* dst, size_t cap) {
        const char ch = peek();
        if (ch == '"') return readString(dst, cap);
        if (ch == '-' || (ch >= '0' && ch <= '9')) {
            size_t n = 0u;
            while (*p_ == '-' || *p_ == '+' || *p_ == '.' || *p_ == 'e' || *p_ == 'E' ||
                   (*p_ >= '0' && *p_ <= '9')) {
                if (dst && cap > 0u && n + 1u < cap) dst[n++] = *p_;
                ++p_;
            }
            if (dst && cap > 0u) dst[n] = '\0';
            return n > 0u;
        }
        return false;
    }

    bool skipValue(uint8_t depth = 0u) {
        if (depth >= kMaxJsonDepth) return false;
        const char ch = peek();
        if (ch == '"') return readString(nullptr, 0u);
        if (ch == '{') {
            ++p_;
            if (peek() == '}') {
                ++p_;
                return true;
            }
            for (;;) {
                if (!readString(nullptr, 0u)) return false;
                if (!consume(':')) return false;
                if (!skipValue(static_cast<uint8_t>(depth + 1u))) return false;
                if (peek() == ',') {
                    ++p_;
                    continue;
                }
                return consume('}');
            }
        }
        if (ch == '[') {
            ++p_;
            if (peek() == ']') {
                ++p_;
                return true;
            }
            for (;;) {
                if (!skipValue(static_cast<uint8_t>(depth + 1u))) return false;
                if (peek() == ',') {
                    ++p_;
                    continue;
                }
                return consume(']');
            }
        }
        if (startsWithNoCasePgm(p_, INKSLIP_PSTR("true"))) {
            p_ += 4;
            return true;
        }
        if (startsWithNoCasePgm(p_, INKSLIP_PSTR("false"))) {
            p_ += 5;
            return true;
        }
        if (startsWithNoCasePgm(p_, INKSLIP_PSTR("null"))) {
            p_ += 4;
            return true;
        }
        if (ch == '-' || (ch >= '0' && ch <= '9')) {
            while (*p_ == '-' || *p_ == '+' || *p_ == '.' || *p_ == 'e' || *p_ == 'E' ||
                   (*p_ >= '0' && *p_ <= '9')) {
                ++p_;
            }
            return true;
        }
        return false;
    }

    template <typename Fn>
    bool forEachObject(Fn&& fn) {
        if (!consume('{')) return false;
        if (peek() == '}') {
            ++p_;
            return true;
        }
        char key[32];
        for (;;) {
            if (!readString(key, sizeof(key))) return false;
            if (!consume(':')) return false;
            if (!fn(key, *this)) return false;
            if (peek() == ',') {
                ++p_;
                continue;
            }
            return consume('}');
        }
    }

    template <typename Fn>
    bool forEachArray(Fn&& fn) {
        if (!consume('[')) return false;
        if (peek() == ']') {
            ++p_;
            return true;
        }
        uint8_t idx = 0u;
        for (;;) {
            if (!fn(idx++, *this)) return false;
            if (peek() == ',') {
                ++p_;
                continue;
            }
            return consume(']');
        }
    }

private:
    const char* p_ = "";
};

bool hasSubstrPgm(const char* haystack, const char* pgmNeedle) {
    return haystack && pgmNeedle && INKSLIP_PGM_STRSTR(haystack, pgmNeedle) != nullptr;
}

const char* copyTagFromPgm(const char* pgmStr) {
    static char tagBuf[20]{};  // .bss, 20 B total instead of ~200 B in ESP8266 .rodata DRAM
    INKSLIP_PGM_STRNCPY(tagBuf, pgmStr, sizeof(tagBuf) - 1u);
    tagBuf[sizeof(tagBuf) - 1u] = '\0';
    return tagBuf;
}

}  // namespace

const char* weatherSyncStateTag(WeatherSyncState state) {
    switch (state) {
        case WeatherSyncState::kIdle: return copyTagFromPgm(INKSLIP_PSTR("idle"));
        case WeatherSyncState::kSyncing: return copyTagFromPgm(INKSLIP_PSTR("syncing"));
        case WeatherSyncState::kOk: return copyTagFromPgm(INKSLIP_PSTR("ok"));
        case WeatherSyncState::kError: return copyTagFromPgm(INKSLIP_PSTR("error"));
    }
    return copyTagFromPgm(INKSLIP_PSTR("idle"));
}

const char* weatherSyncErrorTag(WeatherSyncError error) {
    switch (error) {
        case WeatherSyncError::kNone: return "";
        case WeatherSyncError::kDisabled: return copyTagFromPgm(INKSLIP_PSTR("disabled"));
        case WeatherSyncError::kMissingConfig: return copyTagFromPgm(INKSLIP_PSTR("missing_config"));
        case WeatherSyncError::kHttpsUnsupported: return copyTagFromPgm(INKSLIP_PSTR("https_unsupported"));
        case WeatherSyncError::kNoWifiCreds: return copyTagFromPgm(INKSLIP_PSTR("no_wifi"));
        case WeatherSyncError::kWifiTimeout: return copyTagFromPgm(INKSLIP_PSTR("wifi_timeout"));
        case WeatherSyncError::kHttpConnect: return copyTagFromPgm(INKSLIP_PSTR("http_connect"));
        case WeatherSyncError::kHttpStatus: return copyTagFromPgm(INKSLIP_PSTR("http_status"));
        case WeatherSyncError::kHttpTimeout: return copyTagFromPgm(INKSLIP_PSTR("http_timeout"));
        case WeatherSyncError::kResponseTooLarge: return copyTagFromPgm(INKSLIP_PSTR("response_too_large"));
        case WeatherSyncError::kParseFailed: return copyTagFromPgm(INKSLIP_PSTR("parse_failed"));
        case WeatherSyncError::kStorageFailed: return copyTagFromPgm(INKSLIP_PSTR("storage_failed"));
        case WeatherSyncError::kCanceled: return copyTagFromPgm(INKSLIP_PSTR("canceled"));
    }
    return copyTagFromPgm(INKSLIP_PSTR("error"));
}

uint8_t weatherProviderStepCount(WeatherProvider provider) {
    return provider == WeatherProvider::kCustomHttp ? 1u : 2u;
}

uint32_t weatherSyncRetryDelayMs(uint16_t intervalMinutes, uint8_t consecutiveFailures) {
    const uint32_t normalMin = intervalMinutes < 30u ? 30u : static_cast<uint32_t>(intervalMinutes);
    if (consecutiveFailures == 0u) return normalMin * 60000u;
    uint32_t backoffMin = 60u;
    if (consecutiveFailures == 1u) backoffMin = 5u;
    else if (consecutiveFailures == 2u) backoffMin = 15u;
    if (backoffMin > normalMin) backoffMin = normalMin;
    return backoffMin * 60000u;
}

bool urlEncodePercent(const char* src, char* dst, size_t dstCap) {
    if (!dst || dstCap == 0u) return false;
    if (!src) {
        dst[0] = '\0';
        return true;
    }
    size_t pos = 0u;
    while (*src) {
        const unsigned char c = static_cast<unsigned char>(*src++);
        if (isUnreservedUrlChar(c)) {
            if (pos + 1u >= dstCap) return false;
            dst[pos++] = static_cast<char>(c);
        } else {
            if (pos + 3u >= dstCap) return false;
            dst[pos++] = '%';
            dst[pos++] = hexDigit(static_cast<uint8_t>(c >> 4u));
            dst[pos++] = hexDigit(static_cast<uint8_t>(c & 0x0Fu));
        }
    }
    dst[pos] = '\0';
    return true;
}

bool buildWeatherRequest(WeatherProvider provider, const char* location, const char* apiKey,
                         uint8_t step, HttpRequestSpec& out, WeatherSyncError& err) {
    out = HttpRequestSpec{};
    err = WeatherSyncError::kNone;
    if (step >= weatherProviderStepCount(provider)) {
        err = WeatherSyncError::kMissingConfig;
        return false;
    }
    if (!location || location[0] == '\0') {
        err = WeatherSyncError::kMissingConfig;
        return false;
    }

    if (provider == WeatherProvider::kCustomHttp) {
        if (startsWithNoCasePgm(location, INKSLIP_PSTR("https://"))) {
            err = WeatherSyncError::kHttpsUnsupported;
            return false;
        }
        if (!startsWithNoCasePgm(location, INKSLIP_PSTR("http://"))) {
            err = WeatherSyncError::kMissingConfig;
            return false;
        }
        const char* p = location + 7;
        if (*p == '\0' || *p == '/' || *p == ':') {
            err = WeatherSyncError::kMissingConfig;
            return false;
        }
        size_t hostLen = 0u;
        while (*p != '\0' && *p != '/' && *p != ':') {
            if (hostLen + 1u >= sizeof(out.host)) {
                err = WeatherSyncError::kMissingConfig;
                return false;
            }
            out.host[hostLen++] = *p++;
        }
        out.host[hostLen] = '\0';
        out.port = 80u;
        if (*p == ':') {
            ++p;
            uint32_t port = 0u;
            if (*p < '0' || *p > '9') {
                err = WeatherSyncError::kMissingConfig;
                return false;
            }
            while (*p >= '0' && *p <= '9') {
                port = port * 10u + static_cast<uint32_t>(*p - '0');
                if (port > 65535u) {
                    err = WeatherSyncError::kMissingConfig;
                    return false;
                }
                ++p;
            }
            if (port == 0u || (*p != '\0' && *p != '/')) {
                err = WeatherSyncError::kMissingConfig;
                return false;
            }
            out.port = static_cast<uint16_t>(port);
        }
        if (*p == '\0') {
            out.path[0] = '/';
            out.path[1] = '\0';
        } else {
            size_t pos = 0u;
            if (!appendStr(out.path, sizeof(out.path), pos, p)) {
                err = WeatherSyncError::kMissingConfig;
                return false;
            }
        }
        return true;
    }

    if (!apiKey || apiKey[0] == '\0') {
        err = WeatherSyncError::kMissingConfig;
        return false;
    }

    size_t pos = 0u;
    if (provider == WeatherProvider::kSeniverse) {
        INKSLIP_PGM_STRNCPY(out.host, INKSLIP_PSTR("api.seniverse.com"), sizeof(out.host) - 1u);
        out.port = 80u;
        const char* ep = (step == 0u) ? INKSLIP_PSTR("/v3/weather/now.json?key=")
                                      : INKSLIP_PSTR("/v3/weather/daily.json?key=");
        const char* tail = (step == 0u) ? INKSLIP_PSTR("&language=zh-Hans&unit=c")
                                        : INKSLIP_PSTR("&language=zh-Hans&unit=c&start=0&days=3");
        if (!appendPgm(out.path, sizeof(out.path), pos, ep) ||
            !appendEncoded(out.path, sizeof(out.path), pos, apiKey) ||
            !appendPgm(out.path, sizeof(out.path), pos, INKSLIP_PSTR("&location=")) ||
            !appendEncoded(out.path, sizeof(out.path), pos, location) ||
            !appendPgm(out.path, sizeof(out.path), pos, tail)) {
            err = WeatherSyncError::kMissingConfig;
            return false;
        }
        return true;
    }

    if (provider == WeatherProvider::kAmap) {
        INKSLIP_PGM_STRNCPY(out.host, INKSLIP_PSTR("restapi.amap.com"), sizeof(out.host) - 1u);
        out.port = 80u;
        const char* ext = (step == 0u) ? INKSLIP_PSTR("&extensions=base")
                                       : INKSLIP_PSTR("&extensions=all");
        if (!appendPgm(out.path, sizeof(out.path), pos, INKSLIP_PSTR("/v3/weather/weatherInfo?key=")) ||
            !appendEncoded(out.path, sizeof(out.path), pos, apiKey) ||
            !appendPgm(out.path, sizeof(out.path), pos, INKSLIP_PSTR("&city=")) ||
            !appendEncoded(out.path, sizeof(out.path), pos, location) ||
            !appendPgm(out.path, sizeof(out.path), pos, ext)) {
            err = WeatherSyncError::kMissingConfig;
            return false;
        }
        return true;
    }

    err = WeatherSyncError::kMissingConfig;
    return false;
}

WeatherCondCode mapSeniverseCode(int code) {
    if (code >= 0 && code <= 3) return WeatherCondCode::kClear;
    if (code >= 4 && code <= 8) return WeatherCondCode::kCloudy;
    if (code == 9) return WeatherCondCode::kOvercast;
    if (code == 10) return WeatherCondCode::kShowers;
    if (code == 11 || code == 12 || (code >= 16 && code <= 18)) return WeatherCondCode::kStorm;
    if (code == 13) return WeatherCondCode::kDrizzle;
    if (code == 14) return WeatherCondCode::kRain;
    if (code == 15) return WeatherCondCode::kHeavyRain;
    if (code == 21) return WeatherCondCode::kSnowShowers;
    if (code >= 19 && code <= 25) return WeatherCondCode::kSnow;
    if (code >= 26 && code <= 31) return WeatherCondCode::kFog;
    if (code >= 32 && code <= 36) return WeatherCondCode::kWindy;
    return WeatherCondCode::kCustom;
}

WeatherCondCode mapChineseWeatherText(const char* text) {
    if (!text || text[0] == '\0') return WeatherCondCode::kCustom;
    if (hasSubstrPgm(text, INKSLIP_PSTR("\xE9\x9B\xB7")) ||
        hasSubstrPgm(text, INKSLIP_PSTR("\xE6\x9A\xB4\xE9\xA3\x8E"))) {
        return WeatherCondCode::kStorm;
    }
    if (hasSubstrPgm(text, INKSLIP_PSTR("\xE6\x9A\xB4\xE9\x9B\xA8")) ||
        hasSubstrPgm(text, INKSLIP_PSTR("\xE5\xA4\xA7\xE9\x9B\xA8"))) {
        return WeatherCondCode::kHeavyRain;
    }
    if (hasSubstrPgm(text, INKSLIP_PSTR("\xE9\x98\xB5\xE9\x9B\xA8"))) return WeatherCondCode::kShowers;
    if (hasSubstrPgm(text, INKSLIP_PSTR("\xE5\xB0\x8F\xE9\x9B\xA8")) ||
        hasSubstrPgm(text, INKSLIP_PSTR("\xE6\xAF\x9B\xE6\xAF\x9B\xE9\x9B\xA8")) ||
        hasSubstrPgm(text, INKSLIP_PSTR("\xE7\xBB\x86\xE9\x9B\xA8"))) {
        return WeatherCondCode::kDrizzle;
    }
    if (hasSubstrPgm(text, INKSLIP_PSTR("\xE9\x98\xB5\xE9\x9B\xAA"))) return WeatherCondCode::kSnowShowers;
    if (hasSubstrPgm(text, INKSLIP_PSTR("\xE9\x9B\xAA")) ||
        hasSubstrPgm(text, INKSLIP_PSTR("\xE5\x86\xB0\xE9\x9B\xB9"))) {
        return WeatherCondCode::kSnow;
    }
    if (hasSubstrPgm(text, INKSLIP_PSTR("\xE9\x9B\xA8"))) return WeatherCondCode::kRain;
    if (hasSubstrPgm(text, INKSLIP_PSTR("\xE9\x9B\xBE")) ||
        hasSubstrPgm(text, INKSLIP_PSTR("\xE9\x9C\xBE")) ||
        hasSubstrPgm(text, INKSLIP_PSTR("\xE6\xB2\x99")) ||
        hasSubstrPgm(text, INKSLIP_PSTR("\xE5\xB0\x98"))) {
        return WeatherCondCode::kFog;
    }
    if (hasSubstrPgm(text, INKSLIP_PSTR("\xE9\x98\xB4"))) return WeatherCondCode::kOvercast;
    if (hasSubstrPgm(text, INKSLIP_PSTR("\xE4\xBA\x91"))) return WeatherCondCode::kCloudy;
    if (hasSubstrPgm(text, INKSLIP_PSTR("\xE6\x99\xB4"))) return WeatherCondCode::kClear;
    if (hasSubstrPgm(text, INKSLIP_PSTR("\xE9\xA3\x8E"))) return WeatherCondCode::kWindy;
    return WeatherCondCode::kCustom;
}

// Accepts "3", "3级" (UTF-8 or ASCII suffix), and "3-4级" (takes lower bound).
bool parseWindScaleText(const char* text, int& out) {
    if (!text || text[0] < '0' || text[0] > '9') return false;
    int v = 0;
    const char* p = text;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p - '0');
        if (v > 99) return false;
        ++p;
    }
    if (v > 17) return false;
    out = v;
    return true;
}

bool parseSeniverseNow(const char* json, WeatherSnapshot& inout) {
    if (!json) return false;
    FlexJson cur(json);
    bool gotTemp = false;
    bool gotCond = false;

    const bool ok = cur.forEachObject([&](const char* key, FlexJson& c) -> bool {
        if (INKSLIP_PGM_STRCMP(key, INKSLIP_PSTR("results")) != 0) return c.skipValue();
        return c.forEachArray([&](uint8_t idx, FlexJson& c2) -> bool {
            if (idx != 0u) return c2.skipValue();
            return c2.forEachObject([&](const char* rk, FlexJson& c3) -> bool {
                if (INKSLIP_PGM_STRCMP(rk, INKSLIP_PSTR("location")) == 0) {
                    return c3.forEachObject([&](const char* lk, FlexJson& c4) -> bool {
                        if (INKSLIP_PGM_STRCMP(lk, INKSLIP_PSTR("name")) == 0) {
                            char buf[32];
                            if (!c4.readString(buf, sizeof(buf))) return false;
                            copyTruncUtf8(inout.city, sizeof(inout.city), buf);
                            return true;
                        }
                        return c4.skipValue();
                    });
                }
                if (INKSLIP_PGM_STRCMP(rk, INKSLIP_PSTR("now")) == 0) {
                    return c3.forEachObject([&](const char* nk, FlexJson& c4) -> bool {
                        char val[28];
                        if (INKSLIP_PGM_STRCMP(nk, INKSLIP_PSTR("text")) == 0) {
                            if (!c4.readString(val, sizeof(val))) return false;
                            copyTruncUtf8(inout.condition, sizeof(inout.condition), val);
                            gotCond = val[0] != '\0';
                            return true;
                        }
                        if (INKSLIP_PGM_STRCMP(nk, INKSLIP_PSTR("code")) == 0) {
                            if (!c4.readScalarText(val, sizeof(val))) return false;
                            int code = -1;
                            if (parseIntRange(val, 0, 99, code)) {
                                inout.condCode = static_cast<uint8_t>(mapSeniverseCode(code));
                                if (inout.condCode != 0u) gotCond = true;
                            }
                            return true;
                        }
                        if (INKSLIP_PGM_STRCMP(nk, INKSLIP_PSTR("temperature")) == 0) {
                            if (!c4.readScalarText(val, sizeof(val))) return false;
                            int16_t t = 0;
                            if (!WeatherStore::parseTenths(val, t)) return false;
                            inout.tempTenths = t;
                            gotTemp = true;
                            return true;
                        }
                        if (INKSLIP_PGM_STRCMP(nk, INKSLIP_PSTR("humidity")) == 0) {
                            if (!c4.readScalarText(val, sizeof(val))) return false;
                            int h = 0;
                            if (parseIntRange(val, 0, 100, h)) {
                                inout.humidityPct = static_cast<uint8_t>(h);
                            }
                            return true;
                        }
                        if (INKSLIP_PGM_STRCMP(nk, INKSLIP_PSTR("wind_scale")) == 0) {
                            if (!c4.readScalarText(val, sizeof(val))) return false;
                            int ws = -1;
                            if (parseWindScaleText(val, ws)) {
                                inout.windScale = static_cast<uint8_t>(ws);
                            }
                            return true;
                        }
                        return c4.skipValue();
                    });
                }
                return c3.skipValue();
            });
        });
    });

    if (!ok || !gotTemp || !gotCond) return false;
    if (inout.condCode == 0u && inout.condition[0] != '\0') {
        inout.condCode = static_cast<uint8_t>(mapChineseWeatherText(inout.condition));
    }
    return true;
}

bool parseSeniverseDaily(const char* json, WeatherSnapshot& inout) {
    if (!json) return false;
    FlexJson cur(json);
    uint8_t count = 0u;

    const bool ok = cur.forEachObject([&](const char* key, FlexJson& c) -> bool {
        if (INKSLIP_PGM_STRCMP(key, INKSLIP_PSTR("results")) != 0) return c.skipValue();
        return c.forEachArray([&](uint8_t idx, FlexJson& c2) -> bool {
            if (idx != 0u) return c2.skipValue();
            return c2.forEachObject([&](const char* rk, FlexJson& c3) -> bool {
                if (INKSLIP_PGM_STRCMP(rk, INKSLIP_PSTR("daily")) != 0) return c3.skipValue();
                return c3.forEachArray([&](uint8_t di, FlexJson& c4) -> bool {
                    if (di >= 3u) return c4.skipValue();
                    WeatherForecastDay day{};
                    uint8_t condCode = 0u;
                    bool hasLow = false;
                    bool hasHigh = false;
                    int dayHumi = -1;
                    int dayPop = -1;
                    const bool dayOk = c4.forEachObject([&](const char* dk, FlexJson& c5) -> bool {
                        char val[28];
                        if (INKSLIP_PGM_STRCMP(dk, INKSLIP_PSTR("text_day")) == 0) {
                            if (!c5.readString(val, sizeof(val))) return false;
                            copyTruncUtf8(day.cond, sizeof(day.cond), val);
                            return true;
                        }
                        if (INKSLIP_PGM_STRCMP(dk, INKSLIP_PSTR("code_day")) == 0) {
                            if (!c5.readScalarText(val, sizeof(val))) return false;
                            int code = -1;
                            if (parseIntRange(val, 0, 99, code)) {
                                condCode = static_cast<uint8_t>(mapSeniverseCode(code));
                            }
                            return true;
                        }
                        if (INKSLIP_PGM_STRCMP(dk, INKSLIP_PSTR("low")) == 0) {
                            if (!c5.readScalarText(val, sizeof(val))) return false;
                            int v = 0;
                            if (!parseIntRange(val, -60, 70, v)) return false;
                            day.lowC = static_cast<int8_t>(v);
                            hasLow = true;
                            return true;
                        }
                        if (INKSLIP_PGM_STRCMP(dk, INKSLIP_PSTR("high")) == 0) {
                            if (!c5.readScalarText(val, sizeof(val))) return false;
                            int v = 0;
                            if (!parseIntRange(val, -60, 70, v)) return false;
                            day.highC = static_cast<int8_t>(v);
                            hasHigh = true;
                            return true;
                        }
                        if (INKSLIP_PGM_STRCMP(dk, INKSLIP_PSTR("humidity")) == 0) {
                            if (!c5.readScalarText(val, sizeof(val))) return false;
                            int h = 0;
                            if (parseIntRange(val, 0, 100, h)) dayHumi = h;
                            return true;
                        }
                        if (INKSLIP_PGM_STRCMP(dk, INKSLIP_PSTR("pop")) == 0) {
                            if (!c5.readScalarText(val, sizeof(val))) return false;
                            int p = -1;
                            if (parseIntRange(val, 0, 100, p)) dayPop = p;
                            return true;
                        }
                        return c5.skipValue();
                    });
                    if (!dayOk || !hasLow || !hasHigh) return false;
                    if (condCode == 0u && day.cond[0] != '\0') {
                        condCode = static_cast<uint8_t>(mapChineseWeatherText(day.cond));
                    }
                    inout.days[count] = day;
                    inout.dayCondCodes[count] = condCode;
                    inout.dayPopPct[count] = static_cast<uint8_t>(dayPop);
                    inout.dayLabelSlots[count] = static_cast<uint8_t>(
                        count == 0u ? WeatherDaySlot::kToday
                                    : (count == 1u ? WeatherDaySlot::kTomorrow
                                                   : WeatherDaySlot::kDay3));
                    if (count == 0u) {
                        inout.minTenths = static_cast<int16_t>(day.lowC * 10);
                        inout.maxTenths = static_cast<int16_t>(day.highC * 10);
                        if (inout.humidityPct == 0xFFu && dayHumi >= 0) {
                            inout.humidityPct = static_cast<uint8_t>(dayHumi);
                        }
                    }
                    ++count;
                    return true;
                });
            });
        });
    });

    if (!ok || count == 0u) return false;
    inout.forecastCount = count;
    return true;
}

bool parseAmapLive(const char* json, WeatherSnapshot& inout) {
    if (!json) return false;
    FlexJson cur(json);
    bool statusOk = false;
    bool gotTemp = false;
    bool gotCond = false;

    const bool ok = cur.forEachObject([&](const char* key, FlexJson& c) -> bool {
        if (INKSLIP_PGM_STRCMP(key, INKSLIP_PSTR("status")) == 0) {
            char val[8];
            if (!c.readScalarText(val, sizeof(val))) return false;
            statusOk = (val[0] == '1' && val[1] == '\0');
            return true;
        }
        if (INKSLIP_PGM_STRCMP(key, INKSLIP_PSTR("lives")) != 0) return c.skipValue();
        return c.forEachArray([&](uint8_t idx, FlexJson& c2) -> bool {
            if (idx != 0u) return c2.skipValue();
            return c2.forEachObject([&](const char* lk, FlexJson& c3) -> bool {
                char val[32];
                if (INKSLIP_PGM_STRCMP(lk, INKSLIP_PSTR("city")) == 0) {
                    if (!c3.readString(val, sizeof(val))) return false;
                    copyTruncUtf8(inout.city, sizeof(inout.city), val);
                    return true;
                }
                if (INKSLIP_PGM_STRCMP(lk, INKSLIP_PSTR("weather")) == 0) {
                    if (!c3.readString(val, sizeof(val))) return false;
                    copyTruncUtf8(inout.condition, sizeof(inout.condition), val);
                    inout.condCode = static_cast<uint8_t>(mapChineseWeatherText(val));
                    gotCond = val[0] != '\0';
                    return true;
                }
                const bool isTempFloat = (INKSLIP_PGM_STRCMP(lk, INKSLIP_PSTR("temperature_float")) == 0);
                if (isTempFloat || INKSLIP_PGM_STRCMP(lk, INKSLIP_PSTR("temperature")) == 0) {
                    if (!c3.readScalarText(val, sizeof(val))) return false;
                    int16_t t = 0;
                    if (WeatherStore::parseTenths(val, t)) {
                        if (!gotTemp || isTempFloat) {
                            inout.tempTenths = t;
                            gotTemp = true;
                        }
                    }
                    return true;
                }
                if (INKSLIP_PGM_STRCMP(lk, INKSLIP_PSTR("humidity_float")) == 0 ||
                    INKSLIP_PGM_STRCMP(lk, INKSLIP_PSTR("humidity")) == 0) {
                    if (!c3.readScalarText(val, sizeof(val))) return false;
                    int h = 0;
                    if (parseIntRange(val, 0, 100, h)) {
                        inout.humidityPct = static_cast<uint8_t>(h);
                    }
                    return true;
                }
                if (INKSLIP_PGM_STRCMP(lk, INKSLIP_PSTR("windpower")) == 0) {
                    if (!c3.readScalarText(val, sizeof(val))) return false;
                    int ws = -1;
                    if (parseWindScaleText(val, ws)) {
                        inout.windScale = static_cast<uint8_t>(ws);
                    }
                    return true;
                }
                return c3.skipValue();
            });
        });
    });

    return ok && statusOk && gotTemp && gotCond;
}

bool parseAmapForecast(const char* json, WeatherSnapshot& inout) {
    if (!json) return false;
    FlexJson cur(json);
    bool statusOk = false;
    uint8_t count = 0u;

    const bool ok = cur.forEachObject([&](const char* key, FlexJson& c) -> bool {
        if (INKSLIP_PGM_STRCMP(key, INKSLIP_PSTR("status")) == 0) {
            char val[8];
            if (!c.readScalarText(val, sizeof(val))) return false;
            statusOk = (val[0] == '1' && val[1] == '\0');
            return true;
        }
        if (INKSLIP_PGM_STRCMP(key, INKSLIP_PSTR("forecasts")) != 0) return c.skipValue();
        return c.forEachArray([&](uint8_t idx, FlexJson& c2) -> bool {
            if (idx != 0u) return c2.skipValue();
            return c2.forEachObject([&](const char* fk, FlexJson& c3) -> bool {
                if (INKSLIP_PGM_STRCMP(fk, INKSLIP_PSTR("casts")) != 0) return c3.skipValue();
                return c3.forEachArray([&](uint8_t ci, FlexJson& c4) -> bool {
                    if (ci >= 3u) return c4.skipValue();
                    WeatherForecastDay day{};
                    bool hasLow = false;
                    bool hasHigh = false;
                    int dayPop = -1;
                    const bool dayOk = c4.forEachObject([&](const char* dk, FlexJson& c5) -> bool {
                        char val[28];
                        if (INKSLIP_PGM_STRCMP(dk, INKSLIP_PSTR("dayweather")) == 0) {
                            if (!c5.readString(val, sizeof(val))) return false;
                            copyTruncUtf8(day.cond, sizeof(day.cond), val);
                            return true;
                        }
                        if (INKSLIP_PGM_STRCMP(dk, INKSLIP_PSTR("pop")) == 0) {
                            if (!c5.readScalarText(val, sizeof(val))) return false;
                            int p = -1;
                            if (parseIntRange(val, 0, 100, p)) dayPop = p;
                            return true;
                        }
                        if (INKSLIP_PGM_STRCMP(dk, INKSLIP_PSTR("nighttemp")) == 0 ||
                            INKSLIP_PGM_STRCMP(dk, INKSLIP_PSTR("nighttemp_float")) == 0) {
                            if (!c5.readScalarText(val, sizeof(val))) return false;
                            int v = 0;
                            if (parseIntRange(val, -60, 70, v)) {
                                day.lowC = static_cast<int8_t>(v);
                                hasLow = true;
                            }
                            return true;
                        }
                        if (INKSLIP_PGM_STRCMP(dk, INKSLIP_PSTR("daytemp")) == 0 ||
                            INKSLIP_PGM_STRCMP(dk, INKSLIP_PSTR("daytemp_float")) == 0) {
                            if (!c5.readScalarText(val, sizeof(val))) return false;
                            int v = 0;
                            if (parseIntRange(val, -60, 70, v)) {
                                day.highC = static_cast<int8_t>(v);
                                hasHigh = true;
                            }
                            return true;
                        }
                        return c5.skipValue();
                    });
                    if (!dayOk || !hasLow || !hasHigh) return false;
                    if (day.lowC > day.highC) {
                        const int8_t tmp = day.lowC;
                        day.lowC = day.highC;
                        day.highC = tmp;
                    }
                    inout.days[count] = day;
                    inout.dayCondCodes[count] = static_cast<uint8_t>(mapChineseWeatherText(day.cond));
                    inout.dayPopPct[count] = static_cast<uint8_t>(dayPop);
                    inout.dayLabelSlots[count] = static_cast<uint8_t>(
                        count == 0u ? WeatherDaySlot::kToday
                                    : (count == 1u ? WeatherDaySlot::kTomorrow
                                                   : WeatherDaySlot::kDay3));
                    if (count == 0u) {
                        inout.minTenths = static_cast<int16_t>(day.lowC * 10);
                        inout.maxTenths = static_cast<int16_t>(day.highC * 10);
                    }
                    ++count;
                    return true;
                });
            });
        });
    });

    if (!ok || !statusOk || count == 0u) return false;
    inout.forecastCount = count;
    return true;
}

bool parseCustomHttpWeather(const char* json, uint32_t utcSec, WeatherSnapshot& out) {
    return parseWeatherJson(json, utcSec, out);
}

bool finalizeSyncedWeather(WeatherSnapshot& snap, uint32_t utcSec) {
    if (snap.windScale > 17u) snap.windScale = WeatherSnapshot::kMetricUnknown;
    for (uint8_t i = 0; i < 3u; ++i) {
        if (snap.dayPopPct[i] > 100u) snap.dayPopPct[i] = WeatherSnapshot::kMetricUnknown;
    }
    snap.magic[0] = 'R';
    snap.magic[1] = 'W';
    snap.magic[2] = 'T';
    snap.magic[3] = 'H';
    snap.version = WeatherSnapshot::kVersion;
    snap.updatedUtcSec = utcSec;
    snap.checksum = WeatherStore::computeChecksum(snap);
    return WeatherStore::validate(snap);
}

}  // namespace services

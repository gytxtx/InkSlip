#include "web_service.h"

#if INKSLIP_TARGET_EMBEDDED
#include <Arduino.h>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <cstdlib>
#include <strings.h>
#include "builtin_fusion_font.h"
#include "font_format.h"
#include "i18n.h"
#include "web_ui_html.h"

namespace drivers {

namespace {
platform::HttpServer g_server(80);
volatile bool g_sntpNotified = false;

void onPlatformSntpSync() {
    g_sntpNotified = true;
}

void formatU64(uint64_t value, char* dst, size_t cap) {
    if (!dst || cap == 0) return;
    char tmp[24];
    size_t n = 0;
    do {
        tmp[n++] = static_cast<char>('0' + (value % 10u));
        value /= 10u;
    } while (value > 0 && n < sizeof(tmp));
    size_t w = 0;
    while (n > 0 && w + 1 < cap) {
        dst[w++] = tmp[--n];
    }
    dst[w] = '\0';
}

void jsonEscapeTo(const char* src, char* dst, size_t cap) {
    if (!dst || cap == 0) return;
    size_t w = 0;
    if (src) {
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(src); *p != '\0'; ++p) {
            if (*p < 0x20u) {
                if (w + 6 >= cap) break;
                constexpr char kHex[] = "0123456789abcdef";
                std::memcpy(dst + w, "\\u00", 4);
                dst[w + 4] = kHex[*p >> 4];
                dst[w + 5] = kHex[*p & 0xf];
                w += 6;
            } else if (*p == '"' || *p == '\\') {
                if (w + 2 >= cap) break;
                dst[w++] = '\\';
                dst[w++] = static_cast<char>(*p);
            } else {
                if (w + 1 >= cap) break;
                dst[w++] = static_cast<char>(*p);
            }
        }
    }
    dst[w] = '\0';
}

bool hasExtIgnoreCase(const char* name, const char* ext) {
    return services::BookUpload::hasExtIgnoreCase(name, ext);
}

bool isSafeAbsolutePath(const char* p) {
    if (!p || p[0] != '/' || p[1] == '\0') return false;
    const size_t len = std::strlen(p);
    if (len >= 96 || p[len - 1] == '/' || std::strstr(p, "//") || std::strstr(p, "/.")) return false;
    for (size_t i = 0; i < len; ++i) {
        const unsigned char c = static_cast<unsigned char>(p[i]);
        if (c < 0x20u || c == '\\' || c == ':' || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|') return false;
        if (p[i] == '.' && i + 1 < len && p[i + 1] == '.') return false;
    }
    return true;
}

bool isSafeDirArg(const char* p) {
    if (!p || p[0] == '\0') return false;
    if (p[0] == '/' && p[1] == '\0') return true;
    return isSafeAbsolutePath(p);
}

bool isProtectedSystemPath(const char* p) {
    if (!p) return true;
    return (std::strcmp(p, "/config") == 0 || std::strncmp(p, "/config/", 8) == 0 ||
            std::strcmp(p, "/idx") == 0 || std::strncmp(p, "/idx/", 5) == 0 ||
            std::strcmp(p, "/system") == 0 || std::strncmp(p, "/system/", 8) == 0 ||
            std::strcmp(p, "/SYSTEM") == 0 || std::strncmp(p, "/SYSTEM/", 8) == 0);
}

const char* baseNameOf(const char* path) {
    if (!path) return "file";
    const char* slash = std::strrchr(path, '/');
    return (slash && slash[1] != '\0') ? (slash + 1) : path;
}

void sanitizeHeaderFilename(const char* src, char* dst, size_t cap) {
    if (!dst || cap == 0) return;
    size_t w = 0;
    if (src) {
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(src); *p && w + 1 < cap; ++p) {
            if (*p < 0x20u || *p == '"' || *p == '\\' || *p == '\r' || *p == '\n') continue;
            dst[w++] = static_cast<char>(*p);
        }
    }
    if (w == 0 && cap > 4) {
        std::strcpy(dst, "file");
        return;
    }
    dst[w] = '\0';
}

template <size_t N>
void makeRandomChars(char (&out)[N]) {
    constexpr char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    uint8_t bytes[N - 1];
    platform::fillRandom(bytes, sizeof(bytes));
    for (size_t i = 0; i < N - 1; ++i) out[i] = alphabet[bytes[i] & 31u];
    out[N - 1] = '\0';
}

void makeHotspotKey(char (&out)[13]) {
    constexpr char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    uint8_t bytes[8];
    platform::fillRandom(bytes, sizeof(bytes));
    for (size_t i = 0; i < sizeof(bytes); ++i) out[i] = alphabet[bytes[i] & 31u];
    out[8] = '\0';
}

void makePin(char (&out)[7]) {
    for (size_t i = 0; i < 6; ++i) {
        uint8_t b = 255;
        while (b >= 250u) {
            b = static_cast<uint8_t>(platform::randomU32() & 0xFFu);
        }
        out[i] = static_cast<char>('0' + (b % 10u));
    }
    out[6] = '\0';
}

bool constantTimeEquals(const char* a, const char* b) {
    if (!a || !b) return false;
    const size_t la = std::strlen(a);
    const size_t lb = std::strlen(b);
    if (la != lb || la == 0) return false;
    uint8_t diff = 0;
    for (size_t i = 0; i < la; ++i) {
        diff |= static_cast<uint8_t>(a[i] ^ b[i]);
    }
    return diff == 0;
}

uint8_t calcProgressPct(uint32_t offset, uint32_t fileSize) {
    if (fileSize == 0u || offset == 0u) return 0u;
    if (offset >= fileSize) return 100u;
    const uint32_t pct = static_cast<uint32_t>((static_cast<uint64_t>(offset) * 100u) / fileSize);
    return static_cast<uint8_t>(pct > 100u ? 100u : pct);
}

void formatTenths(int16_t tenths, char* dst, size_t cap) {
    if (!dst || cap == 0) return;
    if (tenths == services::WeatherSnapshot::kTempUnset) {
        dst[0] = '\0';
        return;
    }
    const bool neg = tenths < 0;
    const int absVal = neg ? -static_cast<int>(tenths) : static_cast<int>(tenths);
    const int whole = absVal / 10;
    const int frac = absVal % 10;
    if (frac == 0) {
        std::snprintf(dst, cap, "%s%d", neg ? "-" : "", whole);
    } else {
        std::snprintf(dst, cap, "%s%d.%d", neg ? "-" : "", whole, frac);
    }
}

bool loadBookmarksForBook(bool littleFsReady, bool fromSd, const char* path,
                          uint32_t fileSize, reader::BookmarkStore& out) {
    out.clear();
    if (!littleFsReady || !path || path[0] != '/') return false;
    char bmkPath[32];
    FsBookLibrary::bookmarkStorePath(fromSd, path, bmkPath, sizeof(bmkPath));
    LittleFsIndexStore store(bmkPath);
    return out.load(store, fileSize);
}
}  // namespace

WebTransferService::WebTransferService(BusManager& bus, StorageManager& storage,
                                       FsBookLibrary& library, SensorDriver& sensors, telemetry::Clock& clock,
                                       services::ReaderConfig& cfg, hal::IIndexStore& cfgStore)
    : bus_(bus),
      storage_(storage),
      library_(library),
      sensors_(sensors),
      clock_(clock),
      cfg_(cfg),
      cfgStore_(cfgStore) {}

bool WebTransferService::start(uint8_t batteryPct) {
    if (isRunning()) return true;
    batteryPct_ = batteryPct;
    ntpReady_ = false;
    ntpSynced_ = false;
    fontChanged_ = false;
    configChanged_ = false;
    weatherChanged_ = false;
    pendingAction_ = DeviceAction::kNone;
    pendingActionAtMs_ = 0;

    platform::wifiWake();

    session_.start(cfg_.wifiSsid[0] != 0, platform::millisNow());
    if (connecting()) {
        std::strcpy(ipBuf_, "...");
        platform::wifiStartSta(cfg_.wifiSsid, cfg_.wifiPass);
        return true;
    }
    return startListener();
}

bool WebTransferService::startListener() {
    if (!isApMode()) {
        platform::wifiFormatLocalIp(ipBuf_, sizeof(ipBuf_));
        // A plausible system time may be left over from an earlier session.
        // Only an actual SNTP callback may trigger a write, in the main loop.
        g_sntpNotified = false;
        const char* primaryNtp = cfg_.ntpServer[0] ? cfg_.ntpServer : "ntp.aliyun.com";
        platform::sntpStartUtc(primaryNtp, "pool.ntp.org", onPlatformSntpSync);
    } else {
        makeHotspotKey(hotspot_);
        if (!platform::wifiStartAp(app_info::kApSsid, hotspot_)) {
            platform::wifiSleep();
            session_.stop();
            ipBuf_[0] = 0;
            return false;
        }
        platform::wifiFormatApIp(ipBuf_, sizeof(ipBuf_));
    }

    makePin(pin_);
    makeRandomChars(sessionToken_);
    authFailures_ = 0;
    authLockUntilMs_ = 0;
    if (!routesRegistered_) {
        static const char* kCollectedHeaders[] = {"X-Reader", "X-Reader-Token", "If-None-Match"};
        platform::httpCollectHeaders(g_server, kCollectedHeaders, 3u);
        registerRoutes();
        routesRegistered_ = true;
    }
    session_.activity(platform::millisNow());
    g_server.begin();
    Serial.printf("[WEB] Started (%s:%s) http://%s heap=%u\n",
                  isApMode() ? "AP" : "STA", ssid(), ipBuf_,
                  static_cast<unsigned>(platform::freeHeapBytes()));
    return true;
}

void WebTransferService::stop() {
    if (!isRunning()) return;
    platform::sntpClearCallback();
    g_sntpNotified = false;
    g_server.stop();
    cancelUpload();
    cancelWallpaperUpload();
    cancelOta();
    otaRebootAtMs_ = 0;
    pendingAction_ = DeviceAction::kNone;
    pendingActionAtMs_ = 0;
    std::memset(pin_, 0, sizeof(pin_));
    std::memset(sessionToken_, 0, sizeof(sessionToken_));
    std::memset(hotspot_, 0, sizeof(hotspot_));
    authFailures_ = 0;
    authLockUntilMs_ = 0;
    platform::wifiDisconnectAll();
    platform::wifiSleep();
    session_.stop();
    Serial.printf("[WEB] Stopped, Wi-Fi sleeping, heap=%u\n",
                  static_cast<unsigned>(platform::freeHeapBytes()));
}

void WebTransferService::handleClient() {
    if (!isRunning()) return;
    if (connecting()) {
        if (session_.poll(platform::wifiIsConnected(), platform::millisNow())) startListener();
        return;
    }
    g_server.handleClient();
    if (otaRebootAtMs_ != 0u && static_cast<int32_t>(platform::millisNow() - otaRebootAtMs_) >= 0) {
        otaRebootAtMs_ = 0;
        Serial.println("[OTA] Rebooting into updated firmware...");
        g_server.stop();
        storage_.unmountSd();
        platform::wifiSleep();
        platform::delayMs(50);
        platform::restart();
    }
    if (g_sntpNotified && session_.state() == State::Station) {
        g_sntpNotified = false;
        ntpReady_ = true;
    }
    if (!isApMode() && ntpReady_ && !ntpSynced_) {
        ntpReady_ = false;
        const time_t now = time(nullptr);
        struct tm t{};
        if (!gmtime_r(&now, &t)) return;
        const telemetry::DateTime utc{static_cast<uint16_t>(t.tm_year + 1900),
            static_cast<uint8_t>(t.tm_mon + 1), static_cast<uint8_t>(t.tm_mday),
            static_cast<uint8_t>(t.tm_hour), static_cast<uint8_t>(t.tm_min),
            static_cast<uint8_t>(t.tm_sec)};
        if (utc.valid()) {
            ntpSynced_ = true;
            syncUtc(utc);
        }
    }
}

bool WebTransferService::syncUtc(const telemetry::DateTime& utc) {
    const uint32_t now = platform::millisNow();
    const bool verified = sensors_.writeRtc(utc);
    clock_.sync(utc, verified, now);
    Serial.printf("[UTC] %04u-%02u-%02u %02u:%02u:%02u rtc=%s\n",
                  utc.year, utc.month, utc.day, utc.hour, utc.minute, utc.second,
                  verified ? "verified" : "software only");
    return verified;
}

WebTransferService::DeviceAction WebTransferService::consumeDeviceAction() {
    if (pendingAction_ == DeviceAction::kNone) return DeviceAction::kNone;
    if (pendingActionAtMs_ != 0u && static_cast<int32_t>(platform::millisNow() - pendingActionAtMs_) < 0) {
        return DeviceAction::kNone;
    }
    const DeviceAction act = pendingAction_;
    pendingAction_ = DeviceAction::kNone;
    pendingActionAtMs_ = 0;
    return act;
}

void WebTransferService::registerRoutes() {
    g_server.on("/", HTTP_GET, [this]() {
        if (!isRunning()) {
            g_server.send(503, "text/plain", "service stopped");
            return;
        }
        session_.activity(platform::millisNow());
        g_server.sendHeader("ETag", kWebUiEtag);
        g_server.sendHeader("Cache-Control", "private, no-cache");
        if (g_server.header("If-None-Match") == kWebUiEtag) {
            g_server.send(304, "text/plain", "");
            return;
        }
        g_server.sendHeader("Content-Encoding", "gzip");
        g_server.send_P(200, "text/html; charset=utf-8",
                        reinterpret_cast<const char*>(kWebUiHtmlGz),
                        kWebUiHtmlGzLen);
    });

    g_server.on("/api/auth", HTTP_POST, [this]() {
        if (!isRunning() || pin_[0] == '\0') {
            g_server.send(503, "application/json", "{\"ok\":false}");
            return;
        }
        if (g_server.header("X-Reader") != "1") {
            g_server.send(403, "text/plain", "missing request header");
            return;
        }
        g_server.sendHeader("Cache-Control", "no-store");
        const uint32_t now = platform::millisNow();
        if (authLockUntilMs_ != 0u && static_cast<int32_t>(authLockUntilMs_ - now) > 0) {
            const uint32_t remSec = (static_cast<uint32_t>(authLockUntilMs_ - now) + 999u) / 1000u;
            char body[48];
            std::snprintf(body, sizeof(body), "{\"ok\":false,\"retryAfter\":%u}",
                          static_cast<unsigned>(remSec));
            g_server.send(429, "application/json", body);
            return;
        }

        const String raw = g_server.arg("pin");
        char cleaned[8]{};
        size_t w = 0;
        for (size_t i = 0; i < raw.length(); ++i) {
            const char c = raw[i];
            if (c == ' ' || c == '-') continue;
            if (w + 1 >= sizeof(cleaned)) {
                w = 0;
                break;
            }
            cleaned[w++] = c;
        }
        cleaned[w] = '\0';

        if (constantTimeEquals(cleaned, pin_)) {
            authFailures_ = 0;
            authLockUntilMs_ = 0;
            session_.activity(now);
            char body[64];
            std::snprintf(body, sizeof(body), "{\"ok\":true,\"token\":\"%s\"}", sessionToken_);
            g_server.send(200, "application/json", body);
            return;
        }

        if (authFailures_ < 10u) ++authFailures_;
        uint32_t lockSec = 0;
        if (authFailures_ >= 3u) {
            const uint8_t shift = (authFailures_ > 6u) ? 3u : static_cast<uint8_t>(authFailures_ - 3u);
            lockSec = 2u << shift;
            if (lockSec > 15u) lockSec = 15u;
            authLockUntilMs_ = now + lockSec * 1000u;
        }
        char body[48];
        std::snprintf(body, sizeof(body), "{\"ok\":false,\"retryAfter\":%u}",
                      static_cast<unsigned>(lockSec));
        g_server.send(lockSec > 0 ? 429 : 401, "application/json", body);
    });

    g_server.on("/api/status", HTTP_GET, [this]() {
        if (!authorized()) return;
        char escIp[48];
        char escSdDiag[64];
        char escFont[96];
        char escWeather[64];
        char escTemp[24];
        char escHumi[24];
        jsonEscapeTo(ipBuf_, escIp, sizeof(escIp));
        jsonEscapeTo(storage_.sdDiagText(), escSdDiag, sizeof(escSdDiag));
        jsonEscapeTo(cfg_.activeFontPath, escFont, sizeof(escFont));
        const ui::Lang curLang = ui::langFromLocale(cfg_.localeCode());
        char weatherSummary[32] = "--";
        if (weather_ && weather_->hasData()) {
            const uint32_t nowUtc = clock_.valid() ? clock_.now().seconds() : 0u;
            const char* resolvedCond = (weather_->condCode != 0u)
                                           ? ui::weatherConditionName(curLang, weather_->condCode)
                                           : nullptr;
            services::WeatherStore::formatSummary(*weather_, weatherSummary, sizeof(weatherSummary),
                                                  weather_->isStale(nowUtc), resolvedCond);
        }
        jsonEscapeTo(weatherSummary, escWeather, sizeof(escWeather));
        jsonEscapeTo(indoorTemp_ ? indoorTemp_ : "--", escTemp, sizeof(escTemp));
        jsonEscapeTo(indoorHumi_ ? indoorHumi_ : "--", escHumi, sizeof(escHumi));

        const auto fsSp = storage_.littleFsSpace();
        const auto sdSp = storage_.sdSpace();
        char fsTotalStr[24], fsUsedStr[24], sdTotalStr[24], sdUsedStr[24];
        formatU64(fsSp.totalBytes, fsTotalStr, sizeof(fsTotalStr));
        formatU64(fsSp.usedBytes, fsUsedStr, sizeof(fsUsedStr));
        formatU64(sdSp.totalBytes, sdTotalStr, sizeof(sdTotalStr));
        formatU64(sdSp.usedBytes, sdUsedStr, sizeof(sdUsedStr));

        g_server.setContentLength(CONTENT_LENGTH_UNKNOWN);
        g_server.send(200, "application/json", "");
        char chunk[448];
        const auto sysInfo = platform::systemInfo();
        std::snprintf(
            chunk, sizeof(chunk),
            "{\"ip\":\"%s\",\"ap\":%s,\"bat\":%u,\"sd\":%s,\"sdDiag\":\"%s\","
            "\"fsTotal\":%s,\"fsUsed\":%s,\"sdTotal\":%s,\"sdUsed\":%s,"
            "\"heap\":%u,\"maxBlock\":%u,\"uptimeSec\":%u,"
            "\"fullRefreshes\":%u,\"partialRefreshes\":%u,\"sessionMin\":%u,",
            escIp,
            isApMode() ? "true" : "false",
            static_cast<unsigned>(batteryPct_),
            storage_.isSdReady() ? "true" : "false",
            escSdDiag,
            fsTotalStr, fsUsedStr, sdTotalStr, sdUsedStr,
            static_cast<unsigned>(sysInfo.freeHeapBytes),
            static_cast<unsigned>(sysInfo.maxAllocBlockBytes),
            static_cast<unsigned>(platform::millisNow() / 1000u),
            static_cast<unsigned>(scheduler_ ? scheduler_->totalFullRefreshes() : 0u),
            static_cast<unsigned>(scheduler_ ? scheduler_->totalPartialRefreshes() : 0u),
            static_cast<unsigned>(stats_ ? stats_->activeSeconds() / 60u : 0u));
        g_server.sendContent(chunk);

        std::snprintf(
            chunk, sizeof(chunk),
            "\"indoorTemp\":\"%s\",\"indoorHumi\":\"%s\",\"weather\":\"%s\","
            "\"font\":\"%s\",\"builtinFontPx\":%u,\"builtinFontGlyphs\":%u,"
            "\"timeValid\":%s,\"rtcVerified\":%s,\"config\":{",
            escTemp,
            escHumi,
            escWeather,
            escFont,
            static_cast<unsigned>(gfx::BuiltinFusionFont::kPixelSize),
            static_cast<unsigned>(gfx::BuiltinFusionFont::glyphCount()),
            clock_.valid() ? "true" : "false",
            clock_.onRtc() ? "true" : "false");
        g_server.sendContent(chunk);

        const char* comma = "";
        size_t used = 0;
        for (size_t i = 0; i < services::ConfigField::count(); ++i) {
            const auto field = services::ConfigField::at(i);
            char value[33];
            if (field.access != services::ConfigAccess::kPublic ||
                !field.format(cfg_, value, sizeof(value))) continue;
            char escaped[6 * (sizeof(value) - 1) + 1];
            const char* body = value;
            const char* quote = "";
            if (field.isString()) {
                jsonEscapeTo(value, escaped, sizeof(escaped));
                body = escaped;
                quote = "\"";
            }
            const size_t entryLength = std::strlen(comma) + std::strlen(field.id) + 3 +
                                       std::strlen(body) + 2 * std::strlen(quote);
            if (used + entryLength + 2 >= sizeof(chunk)) {
                g_server.sendContent(chunk, used);
                used = 0;
            }
            std::snprintf(chunk + used, sizeof(chunk) - used, "%s\"%s\":%s%s%s",
                          comma, field.id, quote, body, quote);
            used += entryLength;
            comma = ",";
        }
        chunk[used++] = '}';
        chunk[used++] = ',';
        g_server.sendContent(chunk, used);

        char escVer[32], escChip[24], escBoard[40], escTime[24], escDate[36], escLunar[48];
        jsonEscapeTo(app_info::kVersion, escVer, sizeof(escVer));
        jsonEscapeTo(sysInfo.chipName, escChip, sizeof(escChip));
        jsonEscapeTo(sysInfo.boardName, escBoard, sizeof(escBoard));
        jsonEscapeTo(timeText_ ? timeText_ : "", escTime, sizeof(escTime));
        jsonEscapeTo(dateText_ ? dateText_ : "", escDate, sizeof(escDate));
        jsonEscapeTo(lunarText_ ? lunarText_ : "", escLunar, sizeof(escLunar));
        std::snprintf(
            chunk, sizeof(chunk),
            "\"version\":\"%s\",\"chip\":\"%s\",\"board\":\"%s\",\"psramFree\":%u,"
            "\"timeText\":\"%s\",\"dateText\":\"%s\",\"lunarText\":\"%s\","
            "\"hasSleepNote\":%s,\"hasSleepWallpaper\":%s,",
            escVer, escChip, escBoard,
            static_cast<unsigned>(sysInfo.psramFreeBytes),
            escTime, escDate, escLunar,
            (sleepNote_ && sleepNote_->hasData()) ? "true" : "false",
            (sleepWallpaperStore_ && sleepWallpaperStore_->size() == gfx::Canvas::kBufferSize) ? "true" : "false");
        g_server.sendContent(chunk);

        // Active book summary
        if (library_.hasActiveBook()) {
            const char* aPath = library_.activeBookPath();
            const bool aSd = library_.activeBookFromSd();
            const uint32_t aSize = library_.activeStream() ? library_.activeStream()->size() : 0u;
            reader::BookmarkStore bmk;
            uint32_t resumeOff = 0u;
            uint8_t bmkCnt = 0u;
            if (activeBookmarks_) {
                resumeOff = activeBookmarks_->hasResume() ? activeBookmarks_->resumeOffset() : 0u;
                bmkCnt = activeBookmarks_->count();
            } else if (loadBookmarksForBook(storage_.isLittleFsReady(), aSd, aPath, aSize, bmk)) {
                resumeOff = bmk.hasResume() ? bmk.resumeOffset() : 0u;
                bmkCnt = bmk.count();
            }
            char escBookName[96], escBookPath[144];
            jsonEscapeTo(baseNameOf(aPath), escBookName, sizeof(escBookName));
            jsonEscapeTo(aPath, escBookPath, sizeof(escBookPath));
            std::snprintf(
                chunk, sizeof(chunk),
                "\"activeBook\":{\"name\":\"%s\",\"path\":\"%s\",\"sd\":%s,\"size\":%u,"
                "\"resumeOffset\":%u,\"progressPct\":%u,\"bookmarkCount\":%u},",
                escBookName, escBookPath, aSd ? "true" : "false",
                static_cast<unsigned>(aSize),
                static_cast<unsigned>(resumeOff),
                static_cast<unsigned>(calcProgressPct(resumeOff, aSize)),
                static_cast<unsigned>(bmkCnt));
            g_server.sendContent(chunk);
        } else {
            g_server.sendContent("\"activeBook\":null,");
        }

        // Detailed cached weather snapshot
        if (weather_ && weather_->hasData()) {
            char escCity[48], escCond[40], tmpS[12], minS[12], maxS[12], humS[8];
            const char* curCond = (weather_->condCode != 0u)
                                      ? ui::weatherConditionName(curLang, weather_->condCode)
                                      : weather_->condition;
            if (!curCond || curCond[0] == '\0') curCond = weather_->condition;
            jsonEscapeTo(weather_->city, escCity, sizeof(escCity));
            jsonEscapeTo(curCond, escCond, sizeof(escCond));
            formatTenths(weather_->tempTenths, tmpS, sizeof(tmpS));
            formatTenths(weather_->minTenths, minS, sizeof(minS));
            formatTenths(weather_->maxTenths, maxS, sizeof(maxS));
            if (weather_->humidityPct <= 100u) {
                std::snprintf(humS, sizeof(humS), "%u", static_cast<unsigned>(weather_->humidityPct));
            } else {
                humS[0] = '\0';
            }
            std::snprintf(
                chunk, sizeof(chunk),
                "\"weatherData\":{\"hasData\":true,\"city\":\"%s\",\"cond\":\"%s\",\"condCode\":%u,"
                "\"temp\":\"%s\",\"min\":\"%s\",\"max\":\"%s\",\"humi\":\"%s\",\"forecast\":[",
                escCity, escCond, static_cast<unsigned>(weather_->condCode),
                tmpS, minS, maxS, humS);
            g_server.sendContent(chunk);
            const uint8_t fCnt = weather_->forecastCount > 3u ? 3u : weather_->forecastCount;
            for (uint8_t i = 0; i < fCnt; ++i) {
                char escLbl[20], escFCond[28];
                const char* dLbl = (weather_->dayLabelSlots[i] != 0u)
                                       ? ui::weatherDaySlotName(curLang, weather_->dayLabelSlots[i])
                                       : weather_->days[i].label;
                if (!dLbl || dLbl[0] == '\0') dLbl = weather_->days[i].label;
                const char* dCond = (weather_->dayCondCodes[i] != 0u)
                                        ? ui::weatherConditionName(curLang, weather_->dayCondCodes[i])
                                        : weather_->days[i].cond;
                if (!dCond || dCond[0] == '\0') dCond = weather_->days[i].cond;
                jsonEscapeTo(dLbl, escLbl, sizeof(escLbl));
                jsonEscapeTo(dCond, escFCond, sizeof(escFCond));
                std::snprintf(
                    chunk, sizeof(chunk),
                    "%s{\"label\":\"%s\",\"cond\":\"%s\",\"low\":\"%d\",\"high\":\"%d\","
                    "\"labelSlot\":%u,\"condCode\":%u}",
                    i == 0 ? "" : ",", escLbl, escFCond,
                    static_cast<int>(weather_->days[i].lowC),
                    static_cast<int>(weather_->days[i].highC),
                    static_cast<unsigned>(weather_->dayLabelSlots[i]),
                    static_cast<unsigned>(weather_->dayCondCodes[i]));
                g_server.sendContent(chunk);
            }
            g_server.sendContent("]}}");
        } else {
            g_server.sendContent("\"weatherData\":{\"hasData\":false,\"city\":\"\",\"cond\":\"\",\"condCode\":0,\"temp\":\"\",\"min\":\"\",\"max\":\"\",\"humi\":\"\",\"forecast\":[]}}");
        }
        g_server.sendContent("");
    });

    g_server.on("/api/books", HTTP_GET, [this]() {
        if (!authorized()) return;
        library_.refresh();
        g_server.setContentLength(CONTENT_LENGTH_UNKNOWN);
        g_server.send(200, "application/json", "");
        g_server.sendContent("[");
        const uint16_t cnt = library_.count();
        bool first = true;
        char escName[96];
        char escPath[160];
        char itemBuf[384];
        reader::BookmarkStore bmk;
        for (uint16_t i = 0; i < cnt; ++i) {
            platform::wdtFeed();
            hal::BookEntry e{};
            if (!library_.getEntry(i, e)) continue;
            const bool isAct = library_.isActiveBook(e.path, e.fromSd);
            uint32_t resumeOff = 0u;
            uint8_t bmkCnt = 0u;
            if (isAct && activeBookmarks_) {
                resumeOff = activeBookmarks_->hasResume() ? activeBookmarks_->resumeOffset() : 0u;
                bmkCnt = activeBookmarks_->count();
            } else if (loadBookmarksForBook(storage_.isLittleFsReady(), e.fromSd, e.path, e.fileSize, bmk)) {
                resumeOff = bmk.hasResume() ? bmk.resumeOffset() : 0u;
                bmkCnt = bmk.count();
            }
            jsonEscapeTo(e.name, escName, sizeof(escName));
            jsonEscapeTo(e.path, escPath, sizeof(escPath));
            std::snprintf(itemBuf, sizeof(itemBuf),
                          "%s{\"name\":\"%s\",\"path\":\"%s\",\"size\":%u,\"sd\":%s,"
                          "\"active\":%s,\"deleted\":false,\"resumeOffset\":%u,"
                          "\"progressPct\":%u,\"bookmarkCount\":%u}",
                          first ? "" : ",",
                          escName, escPath,
                          static_cast<unsigned>(e.fileSize),
                          e.fromSd ? "true" : "false",
                          isAct ? "true" : "false",
                          static_cast<unsigned>(resumeOff),
                          static_cast<unsigned>(calcProgressPct(resumeOff, e.fileSize)),
                          static_cast<unsigned>(bmkCnt));
            g_server.sendContent(itemBuf);
            first = false;
        }

        // Also include soft-deleted .txt.del books from /books and / on SD & Flash
        auto emitDeletedDir = [&](fs::FS& fs, const char* dirPath, bool acquireSd) {
            if (acquireSd) bus_.acquire(BusMode::kSpiSd);
            if (fs.exists(dirPath)) {
                platform::DirIterator dir;
                if (dir.open(fs, dirPath)) {
                    uint8_t delCnt = 0;
                    char fname[72]{};
                    bool isDir = false;
                    uint32_t fsize = 0u;
                    while (delCnt < 24u && dir.next(fname, sizeof(fname), isDir, fsize)) {
                        platform::wdtFeed();
                        if (isDir) continue;
                        if (!hasExtIgnoreCase(fname, ".txt.del")) continue;
                        const size_t fnameLen = std::strlen(fname);
                        char fullPath[96];
                        if (std::strcmp(dirPath, "/") == 0) {
                            if (fnameLen + 2 > sizeof(fullPath)) continue;
                            std::snprintf(fullPath, sizeof(fullPath), "/%s", fname);
                        } else {
                            if (std::strlen(dirPath) + 1 + fnameLen + 1 > sizeof(fullPath)) continue;
                            std::snprintf(fullPath, sizeof(fullPath), "%s/%s", dirPath, fname);
                        }

                        char origPath[96];
                        const size_t plen = std::strlen(fullPath);
                        std::memcpy(origPath, fullPath, plen - 4);
                        origPath[plen - 4] = '\0';
                        uint32_t resumeOff = 0u;
                        uint8_t bmkCnt = 0u;
                        if (loadBookmarksForBook(storage_.isLittleFsReady(), acquireSd, origPath, fsize, bmk)) {
                            resumeOff = bmk.hasResume() ? bmk.resumeOffset() : 0u;
                            bmkCnt = bmk.count();
                        }
                        jsonEscapeTo(fname, escName, sizeof(escName));
                        jsonEscapeTo(fullPath, escPath, sizeof(escPath));
                        std::snprintf(itemBuf, sizeof(itemBuf),
                                      "%s{\"name\":\"%s\",\"path\":\"%s\",\"size\":%u,\"sd\":%s,"
                                      "\"active\":false,\"deleted\":true,\"resumeOffset\":%u,"
                                      "\"progressPct\":%u,\"bookmarkCount\":%u}",
                                      first ? "" : ",",
                                      escName, escPath,
                                      static_cast<unsigned>(fsize),
                                      acquireSd ? "true" : "false",
                                      static_cast<unsigned>(resumeOff),
                                      static_cast<unsigned>(calcProgressPct(resumeOff, fsize)),
                                      static_cast<unsigned>(bmkCnt));
                        g_server.sendContent(itemBuf);
                        first = false;
                        ++delCnt;
                    }
                }
            }
            if (acquireSd) bus_.release();
        };
        if (storage_.isSdReady()) {
            emitDeletedDir(storage_.sdFs(), "/books", true);
            emitDeletedDir(storage_.sdFs(), "/", true);
        }
        if (storage_.isLittleFsReady()) {
            emitDeletedDir(storage_.internalFs(), "/books", false);
            emitDeletedDir(storage_.internalFs(), "/", false);
        }

        g_server.sendContent("]");
        g_server.sendContent("");
    });

    g_server.on("/api/fonts", HTTP_GET, [this]() {
        if (!authorized()) return;
        g_server.setContentLength(CONTENT_LENGTH_UNKNOWN);
        g_server.send(200, "application/json", "");
        g_server.sendContent("[");
        bool first = true;
        char escName[96];
        char escPath[128];
        char itemBuf[288];
        {
            std::snprintf(itemBuf, sizeof(itemBuf),
                          "{\"name\":\"builtin\",\"path\":\"\",\"size\":%u,\"builtin\":true,"
                          "\"pixelSize\":%u,\"glyphCount\":%u}",
                          static_cast<unsigned>(gfx::BuiltinFusionFont::storageBytes()),
                          static_cast<unsigned>(gfx::BuiltinFusionFont::kPixelSize),
                          static_cast<unsigned>(gfx::BuiltinFusionFont::glyphCount()));
            g_server.sendContent(itemBuf);
            first = false;
        }
        char seenFonts[12][48]{};
        uint8_t seenCount = 0;
        auto emitFontDir = [&](fs::FS& fs, bool acquireSd) {
            if (acquireSd) bus_.acquire(BusMode::kSpiSd);
            if (fs.exists("/fonts")) {
                platform::DirIterator dir;
                if (dir.open(fs, "/fonts")) {
                    char name[64]{};
                    bool isDir = false;
                    uint32_t fsize = 0u;
                    while (dir.next(name, sizeof(name), isDir, fsize)) {
                        if (isDir) continue;
                        const size_t nameLen = std::strlen(name);
                        if (!hasExtIgnoreCase(name, ".rfnt") ||
                            nameLen + 7 >= sizeof(cfg_.activeFontPath)) continue;
                        char full[48];
                        std::snprintf(full, sizeof(full), "/fonts/%.*s",
                                      static_cast<int>(sizeof(full) - 8), name);
                        bool dup = false;
                        for (uint8_t i = 0; i < seenCount; ++i) {
                            if (std::strcmp(seenFonts[i], full) == 0) {
                                dup = true;
                                break;
                            }
                        }
                        if (dup) continue;
                        if (seenCount < 12) {
                            std::snprintf(seenFonts[seenCount++], sizeof(seenFonts[0]), "%s", full);
                        }
                        uint8_t pxSize = 0;
                        uint32_t gCount = 0;
                        {
                            File ff = fs.open(full, "r");
                            if (ff) {
                                gfx::RfntHeader hdr{};
                                if (ff.read(reinterpret_cast<uint8_t*>(&hdr), sizeof(hdr)) == sizeof(hdr) &&
                                    std::memcmp(hdr.magic, "RFNT", 4) == 0 && hdr.version == 1u) {
                                    pxSize = hdr.pixelSize;
                                    gCount = hdr.glyphCount;
                                }
                                ff.close();
                            }
                        }
                        jsonEscapeTo(name, escName, sizeof(escName));
                        jsonEscapeTo(full, escPath, sizeof(escPath));
                        std::snprintf(itemBuf, sizeof(itemBuf),
                                      "%s{\"name\":\"%s\",\"path\":\"%s\",\"size\":%u,\"sd\":%s,"
                                      "\"pixelSize\":%u,\"glyphCount\":%u}",
                                      first ? "" : ",",
                                      escName, escPath,
                                      static_cast<unsigned>(fsize),
                                      acquireSd ? "true" : "false",
                                      static_cast<unsigned>(pxSize),
                                      static_cast<unsigned>(gCount));
                        g_server.sendContent(itemBuf);
                        first = false;
                    }
                }
            }
            if (acquireSd) bus_.release();
        };
        if (storage_.isSdReady()) emitFontDir(storage_.sdFs(), true);
        if (storage_.isLittleFsReady()) emitFontDir(storage_.internalFs(), false);
        g_server.sendContent("]");
        g_server.sendContent("");
    });

    g_server.on("/api/font", HTTP_POST, [this]() {
        if (!authorized()) return;
        if (!g_server.hasArg("path")) {
            g_server.send(400, "text/plain", "missing path");
            return;
        }
        const String p = g_server.arg("path");
        if (p.length() == 0) {
            auto next = cfg_;
            next.activeFontPath[0] = '\0';
            commitConfig(next, true);
            return;
        }
        if (!isSafeAbsolutePath(p.c_str()) || isProtectedSystemPath(p.c_str()) ||
            p.length() != std::strlen(p.c_str()) || !hasExtIgnoreCase(p.c_str(), ".rfnt")) {
            g_server.send(400, "text/plain", "invalid font path");
            return;
        }
        if (p.length() >= sizeof(cfg_.activeFontPath)) {
            g_server.send(400, "text/plain", "font path too long");
            return;
        }
        bool exists = false;
        if (storage_.isSdReady()) {
            bus_.acquire(BusMode::kSpiSd);
            exists = storage_.sdFs().exists(p.c_str());
            bus_.release();
        }
        if (!exists && !(storage_.isLittleFsReady() && storage_.internalFs().exists(p.c_str()))) {
            g_server.send(404, "text/plain", "font not found");
            return;
        }
        auto next = cfg_;
        std::snprintf(next.activeFontPath, sizeof(next.activeFontPath), "%s", p.c_str());
        commitConfig(next, true);
    });

    g_server.on("/api/book", HTTP_DELETE, [this]() {
        if (!authorized()) return;
        if (!g_server.hasArg("path")) {
            g_server.send(400, "text/plain", "missing path");
            return;
        }
        const String p = g_server.arg("path");
        const String sdArg = g_server.arg("sd");
        if (!isSafeAbsolutePath(p.c_str()) || p.length() != std::strlen(p.c_str()) ||
            (sdArg != "0" && sdArg != "1") ||
            isProtectedSystemPath(p.c_str()) ||
            !hasExtIgnoreCase(p.c_str(), ".txt")) {
            g_server.send(400, "text/plain", "invalid book path");
            return;
        }
        const bool isSd = (sdArg == "1");
        const bool ok = library_.deleteBookByPath(p.c_str(), isSd);
        g_server.send(ok ? 200 : 500, "text/plain", ok ? "ok" : "fail");
    });

    g_server.on("/api/book/restore", HTTP_POST, [this]() {
        if (!authorized()) return;
        if (!g_server.hasArg("path")) {
            g_server.send(400, "text/plain", "missing path");
            return;
        }
        const String p = g_server.arg("path");
        const String sdArg = g_server.arg("sd");
        if (!isSafeAbsolutePath(p.c_str()) || p.length() != std::strlen(p.c_str()) ||
            (sdArg != "0" && sdArg != "1") ||
            isProtectedSystemPath(p.c_str()) ||
            !hasExtIgnoreCase(p.c_str(), ".txt.del")) {
            g_server.send(400, "text/plain", "invalid path");
            return;
        }
        const bool isSd = (sdArg == "1");
        const bool ok = library_.restoreBookByPath(p.c_str(), isSd);
        g_server.send(ok ? 200 : 500, "text/plain", ok ? "ok" : "fail");
    });

    g_server.on("/api/weather", HTTP_POST, [this]() {
        if (!authorized()) return;
        if (!weather_ || !weatherStore_ || !storage_.isLittleFsReady()) {
            g_server.send(503, "text/plain", "weather store unavailable");
            return;
        }
        const String city = g_server.arg("city");
        const String cond = g_server.arg("cond");
        const String tempStr = g_server.arg("temp");
        const String condCodeArg = g_server.arg("condCode");
        uint8_t condCode = 0u;
        if (condCodeArg.length()) {
            char* end = nullptr;
            const long cc = std::strtol(condCodeArg.c_str(), &end, 10);
            if (end != condCodeArg.c_str() && *end == '\0' &&
                cc >= 0 && cc < static_cast<long>(services::WeatherCondCode::kCount)) {
                condCode = static_cast<uint8_t>(cc);
            }
        }
        if ((!cond.length() && condCode == 0u) || !tempStr.length() ||
            city.length() >= sizeof(weather_->city) ||
            cond.length() >= sizeof(weather_->condition)) {
            g_server.send(400, "text/plain", "invalid weather");
            return;
        }
        auto parseTenths = [](const String& s, int16_t& out) -> bool {
            if (!s.length() || s.length() > 8) return false;
            char* end = nullptr;
            const float val = std::strtof(s.c_str(), &end);
            if (end == s.c_str() || *end != '\0' || val < -60.0f || val > 70.0f) return false;
            out = static_cast<int16_t>(val >= 0.0f ? (val * 10.0f + 0.5f) : (val * 10.0f - 0.5f));
            return true;
        };
        services::WeatherSnapshot next{};
        if (!parseTenths(tempStr, next.tempTenths)) {
            g_server.send(400, "text/plain", "invalid temp");
            return;
        }
        const String minArg = g_server.arg("min");
        if (minArg.length()) {
            if (!parseTenths(minArg, next.minTenths)) {
                g_server.send(400, "text/plain", "invalid min");
                return;
            }
        }
        const String maxArg = g_server.arg("max");
        if (maxArg.length()) {
            if (!parseTenths(maxArg, next.maxTenths)) {
                g_server.send(400, "text/plain", "invalid max");
                return;
            }
        }
        next.humidityPct = 0xFFu;
        const String humiArg = g_server.arg("humi");
        if (humiArg.length()) {
            char* end = nullptr;
            const long h = std::strtol(humiArg.c_str(), &end, 10);
            if (end == humiArg.c_str() || *end != '\0' || h < 0 || h > 100) {
                g_server.send(400, "text/plain", "invalid humi");
                return;
            }
            next.humidityPct = static_cast<uint8_t>(h);
        }
        const ui::Lang wxLang = ui::langFromLocale(cfg_.localeCode());
        std::snprintf(next.city, sizeof(next.city), "%s", city.c_str());
        if (cond.length()) {
            std::snprintf(next.condition, sizeof(next.condition), "%s", cond.c_str());
        } else {
            std::snprintf(next.condition, sizeof(next.condition), "%s",
                          ui::weatherConditionName(wxLang, condCode));
        }
        next.condCode = condCode;
        next.updatedUtcSec = clock_.valid() ? clock_.now().seconds() : 0u;
        next.forecastCount = 0;
        const char* fKeys[3] = {"f0", "f1", "f2"};
        for (int i = 0; i < 3; ++i) {
            if (!g_server.hasArg(fKeys[i])) continue;
            const String row = g_server.arg(fKeys[i]);
            if (!row.length()) continue;
            const int p1 = row.indexOf('|');
            const int p2 = (p1 > 0) ? row.indexOf('|', p1 + 1) : -1;
            const int p3 = (p2 > 0) ? row.indexOf('|', p2 + 1) : -1;
            if (p1 <= 0 || p2 <= p1 + 1 || p3 <= p2 + 1) continue;
            const int p4 = row.indexOf('|', p3 + 1);
            const int p5 = (p4 > p3) ? row.indexOf('|', p4 + 1) : -1;
            const String lbl = row.substring(0, p1);
            const String cnd = row.substring(p1 + 1, p2);
            const String loS = row.substring(p2 + 1, p3);
            const String hiS = (p4 > p3) ? row.substring(p3 + 1, p4) : row.substring(p3 + 1);
            char* e1 = nullptr;
            char* e2 = nullptr;
            const long lo = std::strtol(loS.c_str(), &e1, 10);
            const long hi = std::strtol(hiS.c_str(), &e2, 10);
            if (e1 == loS.c_str() || *e1 || e2 == hiS.c_str() || *e2 ||
                lo < -60 || lo > 70 || hi < -60 || hi > 70) continue;
            uint8_t slot = 0u;
            uint8_t dCode = 0u;
            if (p4 > p3 && p5 > p4) {
                const String slotS = row.substring(p4 + 1, p5);
                const String codeS = row.substring(p5 + 1);
                char* e3 = nullptr;
                char* e4 = nullptr;
                const long sl = std::strtol(slotS.c_str(), &e3, 10);
                const long dc = std::strtol(codeS.c_str(), &e4, 10);
                if (e3 != slotS.c_str() && *e3 == '\0' && sl >= 0 &&
                    sl < static_cast<long>(services::WeatherDaySlot::kCount)) {
                    slot = static_cast<uint8_t>(sl);
                }
                if (e4 != codeS.c_str() && *e4 == '\0' && dc >= 0 &&
                    dc < static_cast<long>(services::WeatherCondCode::kCount)) {
                    dCode = static_cast<uint8_t>(dc);
                }
            }
            const uint8_t dstIdx = next.forecastCount++;
            auto& dst = next.days[dstIdx];
            std::snprintf(dst.label, sizeof(dst.label), "%.*s",
                          static_cast<int>(sizeof(dst.label) - 1), lbl.c_str());
            std::snprintf(dst.cond, sizeof(dst.cond), "%.*s",
                          static_cast<int>(sizeof(dst.cond) - 1), cnd.c_str());
            dst.lowC = static_cast<int8_t>(lo);
            dst.highC = static_cast<int8_t>(hi);
            next.dayLabelSlots[dstIdx] = slot;
            next.dayCondCodes[dstIdx] = dCode;
        }
        if (!services::WeatherStore::save(*weatherStore_, next)) {
            g_server.send(500, "text/plain", "save failed");
            return;
        }
        *weather_ = next;
        weatherChanged_ = true;
        liveRefreshNeeded_ = true;
        g_server.send(200, "text/plain", "ok");
    });

    g_server.on("/api/config", HTTP_POST, [this]() {
        if (!authorized()) return;
        auto next = cfg_;
        uint32_t seen = 0;
        for (int i = 0; i < g_server.args(); ++i) {
            const String& key = g_server.argName(i);
            const String& value = g_server.arg(i);
            const size_t index = services::ConfigField::find(key.c_str());
            if (index < services::ConfigField::count() &&
                key.length() == std::strlen(key.c_str()) &&
                value.length() == std::strlen(value.c_str())) {
                const uint32_t bit = uint32_t{1} << index;
                const auto field = services::ConfigField::at(index);
                if (!(seen & bit) && field.access != services::ConfigAccess::kInternal &&
                    field.parse(next, value.c_str())) {
                    seen |= bit;
                    continue;
                }
            }
            g_server.send(400, "text/plain", "invalid settings");
            return;
        }
        if (!seen || std::strcmp(next.localeCode(), ui::localeCode(ui::langFromLocale(next.localeCode()))) != 0) {
            g_server.send(400, "text/plain", "invalid settings");
            return;
        }
        commitConfig(next);
    });

    g_server.on("/api/time", HTTP_POST, [this]() {
        if (!authorized()) return;
        const String args[] = {g_server.arg("year"), g_server.arg("month"), g_server.arg("day"),
            g_server.arg("hour"), g_server.arg("minute"),
            g_server.hasArg("second") ? g_server.arg("second") : String("0")};
        const char* fields[6];
        for (unsigned i = 0; i < 6; ++i) fields[i] = args[i].c_str();
        telemetry::DateTime utc{};
        if (!telemetry::parseDateTime(fields, utc)) {
            g_server.send(400, "text/plain", "invalid UTC time");
            return;
        }
        const bool rtcOk = syncUtc(utc);
        g_server.send(200, "application/json",
                      String("{\"ok\":true,\"rtc\":") + (rtcOk ? "true" : "false") + "}");
    });

    g_server.on("/api/config/reset", HTTP_POST, [this]() {
        if (!authorized()) return;
        auto next = cfg_;
        services::ConfigStore::resetDefaults(next, true);
        commitConfig(next);
    });

    g_server.on("/api/upload", HTTP_POST, [this]() {
        if (!authorized()) return;
        g_server.send(uploadStatus_, "text/plain", uploadStatus_ == 200 ? "ok" :
                      (uploadStatus_ == 409 ? "already exists" : "upload failed"));
        uploadStatus_ = 400;
    }, [this]() { handleUpload(false); });

    // --- Complete File Manager APIs ---
    g_server.on("/api/fs/list", HTTP_GET, [this]() {
        if (!authorized()) return;
        const String sdArg = g_server.hasArg("sd") ? g_server.arg("sd") : String(storage_.isSdReady() ? "1" : "0");
        if (sdArg != "0" && sdArg != "1") {
            g_server.send(400, "text/plain", "invalid storage");
            return;
        }
        const bool isSd = (sdArg == "1");
        if ((isSd && !storage_.isSdReady()) || (!isSd && !storage_.isLittleFsReady())) {
            g_server.send(503, "text/plain", "storage unavailable");
            return;
        }
        String dirArg = g_server.arg("dir");
        if (dirArg.length() == 0) dirArg = "/";
        const char* dirPath = dirArg.c_str();
        if (!isSafeDirArg(dirPath) || isProtectedSystemPath(dirPath)) {
            g_server.send(400, "text/plain", "invalid directory");
            return;
        }

        const auto sp = isSd ? storage_.sdSpace() : storage_.littleFsSpace();
        char totalStr[24], usedStr[24], escDir[128];
        formatU64(sp.totalBytes, totalStr, sizeof(totalStr));
        formatU64(sp.usedBytes, usedStr, sizeof(usedStr));
        jsonEscapeTo(dirPath, escDir, sizeof(escDir));

        if (isSd) bus_.acquire(BusMode::kSpiSd);
        fs::FS& fs = isSd ? storage_.sdFs() : storage_.internalFs();
        if (std::strcmp(dirPath, "/") != 0 && !fs.exists(dirPath)) {
            if (isSd) bus_.release();
            g_server.send(404, "text/plain", "directory not found");
            return;
        }

        g_server.setContentLength(CONTENT_LENGTH_UNKNOWN);
        g_server.send(200, "application/json", "");
        char headBuf[256];
        std::snprintf(headBuf, sizeof(headBuf),
                      "{\"sd\":%s,\"dir\":\"%s\",\"totalBytes\":%s,\"usedBytes\":%s,\"entries\":[",
                      isSd ? "true" : "false", escDir, totalStr, usedStr);
        g_server.sendContent(headBuf);

        platform::DirIterator dir;
        bool first = true;
        uint16_t emitted = 0;
        char fname[72]{};
        bool isDir = false;
        uint32_t fsize = 0u;
        char fullPath[96];
        char escName[96];
        char escPath[144];
        char itemBuf[384];
        if (dir.open(fs, dirPath)) {
            while (emitted < 200u && dir.next(fname, sizeof(fname), isDir, fsize)) {
                platform::wdtFeed();
                const size_t fnameLen = std::strlen(fname);
                if (fnameLen == 0u || fname[0] == '.' ||
                    std::strcmp(fname, "System Volume Information") == 0 ||
                    std::strcmp(fname, "FOUND.000") == 0) continue;
                if (std::strcmp(dirPath, "/") == 0) {
                    if (std::strcmp(fname, "config") == 0 || std::strcmp(fname, "idx") == 0 ||
                        std::strcmp(fname, "system") == 0 || std::strcmp(fname, "SYSTEM") == 0) continue;
                    if (fnameLen + 2 > sizeof(fullPath)) continue;
                    std::snprintf(fullPath, sizeof(fullPath), "/%s", fname);
                } else {
                    if (std::strlen(dirPath) + 1 + fnameLen + 1 > sizeof(fullPath)) continue;
                    std::snprintf(fullPath, sizeof(fullPath), "%s/%s", dirPath, fname);
                }
                const bool isFont = !isDir && hasExtIgnoreCase(fname, ".rfnt");
                const bool isDeleted = !isDir && hasExtIgnoreCase(fname, ".txt.del");
                const bool isActive = !isDir && (library_.isActiveBook(fullPath, isSd) ||
                                                 (isFont && isActiveFontPath(fullPath)));
                jsonEscapeTo(fname, escName, sizeof(escName));
                jsonEscapeTo(fullPath, escPath, sizeof(escPath));
                std::snprintf(itemBuf, sizeof(itemBuf),
                              "%s{\"name\":\"%s\",\"path\":\"%s\",\"dir\":%s,\"size\":%u,"
                              "\"active\":%s,\"font\":%s,\"deleted\":%s}",
                              first ? "" : ",",
                              escName, escPath,
                              isDir ? "true" : "false",
                              static_cast<unsigned>(fsize),
                              isActive ? "true" : "false",
                              isFont ? "true" : "false",
                              isDeleted ? "true" : "false");
                g_server.sendContent(itemBuf);
                first = false;
                ++emitted;
            }
        }
        if (isSd) bus_.release();
        g_server.sendContent("]}");
        g_server.sendContent("");
    });

    g_server.on("/api/fs/upload", HTTP_POST, [this]() {
        if (!authorized()) return;
        g_server.send(uploadStatus_, "text/plain", uploadStatus_ == 200 ? "ok" :
                      (uploadStatus_ == 409 ? "already exists" : "upload failed"));
        uploadStatus_ = 400;
    }, [this]() { handleUpload(true); });

    g_server.on("/api/fs/download", HTTP_GET, [this]() {
        if (!authorized()) return;
        const String sdArg = g_server.arg("sd");
        const String p = g_server.arg("path");
        if ((sdArg != "0" && sdArg != "1") || !isSafeAbsolutePath(p.c_str()) ||
            p.length() != std::strlen(p.c_str()) || isProtectedSystemPath(p.c_str())) {
            g_server.send(400, "text/plain", "invalid path");
            return;
        }
        const bool isSd = (sdArg == "1");
        if ((isSd && !storage_.isSdReady()) || (!isSd && !storage_.isLittleFsReady())) {
            g_server.send(503, "text/plain", "storage unavailable");
            return;
        }
        if (isSd) bus_.acquire(BusMode::kSpiSd);
        fs::FS& fs = isSd ? storage_.sdFs() : storage_.internalFs();
        File f = fs.open(p.c_str(), "r");
        const bool ok = static_cast<bool>(f) && !f.isDirectory();
        const size_t total = ok ? f.size() : 0u;
        if (!ok) {
            if (f) f.close();
            if (isSd) bus_.release();
            g_server.send(404, "text/plain", "file not found");
            return;
        }
        if (isSd) bus_.release();

        char safeName[72];
        sanitizeHeaderFilename(baseNameOf(p.c_str()), safeName, sizeof(safeName));
        char disp[128];
        std::snprintf(disp, sizeof(disp), "attachment; filename=\"%s\"", safeName);
        g_server.sendHeader("Content-Disposition", disp);
        g_server.setContentLength(total);
        g_server.send(200, "application/octet-stream", "");

        WiFiClient client = g_server.client();
        uint8_t buf[512];
        size_t sent = 0;
        while (sent < total && client.connected()) {
            platform::wdtFeed();
            if (isSd) bus_.acquire(BusMode::kSpiSd);
            const size_t n = f.read(buf, sizeof(buf));
            if (isSd) bus_.release();
            if (n == 0) break;
            size_t off = 0;
            while (off < n && client.connected()) {
                const size_t w = client.write(buf + off, n - off);
                if (w == 0) {
                    platform::delayMs(1);
                    if (!client.connected()) break;
                } else {
                    off += w;
                }
            }
            sent += off;
            session_.activity(platform::millisNow());
            platform::yieldTask();
        }
        if (isSd) bus_.acquire(BusMode::kSpiSd);
        f.close();
        if (isSd) bus_.release();
    });

    g_server.on("/api/fs/preview", HTTP_GET, [this]() {
        if (!authorized()) return;
        const String sdArg = g_server.arg("sd");
        const String p = g_server.arg("path");
        if ((sdArg != "0" && sdArg != "1") || !isSafeAbsolutePath(p.c_str()) ||
            p.length() != std::strlen(p.c_str()) || isProtectedSystemPath(p.c_str())) {
            g_server.send(400, "text/plain", "invalid path");
            return;
        }
        const bool isSd = (sdArg == "1");
        if ((isSd && !storage_.isSdReady()) || (!isSd && !storage_.isLittleFsReady())) {
            g_server.send(503, "text/plain", "storage unavailable");
            return;
        }
        if (isSd) bus_.acquire(BusMode::kSpiSd);
        fs::FS& fs = isSd ? storage_.sdFs() : storage_.internalFs();
        File f = fs.open(p.c_str(), "r");
        if (!f || f.isDirectory()) {
            if (f) f.close();
            if (isSd) bus_.release();
            g_server.send(404, "text/plain", "file not found");
            return;
        }
        const size_t total = f.size();
        constexpr size_t kMaxPreview = 4096u;
        const size_t toRead = total < kMaxPreview ? total : kMaxPreview;
        char sizeHdr[24];
        std::snprintf(sizeHdr, sizeof(sizeHdr), "%u", static_cast<unsigned>(total));
        g_server.sendHeader("X-File-Size", sizeHdr);
        g_server.sendHeader("X-Truncated", total > kMaxPreview ? "1" : "0");
        g_server.setContentLength(toRead);
        g_server.send(200, "text/plain; charset=utf-8", "");

        WiFiClient client = g_server.client();
        uint8_t buf[512];
        size_t rem = toRead;
        while (rem > 0 && client.connected()) {
            const size_t chunk = rem < sizeof(buf) ? rem : sizeof(buf);
            const size_t n = f.read(buf, chunk);
            if (n == 0) break;
            client.write(buf, n);
            rem -= n;
        }
        f.close();
        if (isSd) bus_.release();
    });

    g_server.on("/api/fs/mkdir", HTTP_POST, [this]() {
        if (!authorized()) return;
        const String sdArg = g_server.arg("sd");
        const String p = g_server.arg("path");
        if ((sdArg != "0" && sdArg != "1") || !isSafeAbsolutePath(p.c_str()) ||
            p.length() != std::strlen(p.c_str()) || isProtectedSystemPath(p.c_str())) {
            g_server.send(400, "text/plain", "invalid path");
            return;
        }
        const bool isSd = (sdArg == "1");
        if ((isSd && !storage_.isSdReady()) || (!isSd && !storage_.isLittleFsReady())) {
            g_server.send(503, "text/plain", "storage unavailable");
            return;
        }
        if (isSd) bus_.acquire(BusMode::kSpiSd);
        fs::FS& fs = isSd ? storage_.sdFs() : storage_.internalFs();
        int status = 200;
        if (fs.exists(p.c_str())) {
            status = 409;
        } else if (!fs.mkdir(p.c_str())) {
            status = 500;
        }
        if (isSd) bus_.release();
        g_server.send(status, "text/plain", status == 200 ? "ok" : (status == 409 ? "already exists" : "mkdir failed"));
    });

    g_server.on("/api/fs/rename", HTTP_POST, [this]() {
        if (!authorized()) return;
        const String sdArg = g_server.arg("sd");
        const String from = g_server.arg("from");
        const String to = g_server.arg("to");
        if ((sdArg != "0" && sdArg != "1") ||
            !isSafeAbsolutePath(from.c_str()) || !isSafeAbsolutePath(to.c_str()) ||
            from.length() != std::strlen(from.c_str()) || to.length() != std::strlen(to.c_str()) ||
            isProtectedSystemPath(from.c_str()) || isProtectedSystemPath(to.c_str())) {
            g_server.send(400, "text/plain", "invalid path");
            return;
        }
        const bool isSd = (sdArg == "1");
        if ((isSd && !storage_.isSdReady()) || (!isSd && !storage_.isLittleFsReady())) {
            g_server.send(503, "text/plain", "storage unavailable");
            return;
        }
        if (library_.isActiveBook(from.c_str(), isSd) || isActiveFontPath(from.c_str())) {
            g_server.send(409, "text/plain", "file in use");
            return;
        }
        if (isSd) bus_.acquire(BusMode::kSpiSd);
        fs::FS& fs = isSd ? storage_.sdFs() : storage_.internalFs();
        int status = 200;
        if (!fs.exists(from.c_str())) {
            status = 404;
        } else if (fs.exists(to.c_str())) {
            status = 409;
        } else if (!fs.rename(from.c_str(), to.c_str())) {
            status = 500;
        }
        if (isSd) bus_.release();
        if (status == 200 && hasExtIgnoreCase(from.c_str(), ".txt")) {
            library_.removeIndexCache(from.c_str(), isSd);
        }
        g_server.send(status, "text/plain", status == 200 ? "ok" :
                      (status == 404 ? "not found" : (status == 409 ? "conflict" : "rename failed")));
    });

    g_server.on("/api/fs/item", HTTP_DELETE, [this]() {
        if (!authorized()) return;
        const String sdArg = g_server.arg("sd");
        const String p = g_server.arg("path");
        const bool permanent = (g_server.arg("permanent") == "1");
        if ((sdArg != "0" && sdArg != "1") || !isSafeAbsolutePath(p.c_str()) ||
            p.length() != std::strlen(p.c_str()) || isProtectedSystemPath(p.c_str())) {
            g_server.send(400, "text/plain", "invalid path");
            return;
        }
        const bool isSd = (sdArg == "1");
        if ((isSd && !storage_.isSdReady()) || (!isSd && !storage_.isLittleFsReady())) {
            g_server.send(503, "text/plain", "storage unavailable");
            return;
        }
        if (library_.isActiveBook(p.c_str(), isSd) || isActiveFontPath(p.c_str())) {
            g_server.send(409, "text/plain", "file in use");
            return;
        }
        if (!permanent && hasExtIgnoreCase(p.c_str(), ".txt")) {
            const bool ok = library_.deleteBookByPath(p.c_str(), isSd);
            g_server.send(ok ? 200 : 500, "text/plain", ok ? "ok" : "delete failed");
            return;
        }

        if (isSd) bus_.acquire(BusMode::kSpiSd);
        fs::FS& fs = isSd ? storage_.sdFs() : storage_.internalFs();
        int status = 200;
        if (!fs.exists(p.c_str())) {
            status = 404;
        } else {
            File f = fs.open(p.c_str(), "r");
            const bool isDir = f && f.isDirectory();
            if (f) f.close();
            if (isDir) {
                platform::DirIterator d;
                char dummy[8]{};
                bool dummyDir = false;
                uint32_t dummySz = 0u;
                const bool hasChild = d.open(fs, p.c_str()) && d.next(dummy, sizeof(dummy), dummyDir, dummySz);
                d.close();
                if (hasChild) {
                    status = 409;  // Non-empty directory
                } else if (!fs.rmdir(p.c_str())) {
                    status = 500;
                }
            } else if (!fs.remove(p.c_str())) {
                status = 500;
            }
        }
        if (isSd) bus_.release();
        if (status == 200 && hasExtIgnoreCase(p.c_str(), ".txt")) {
            library_.removeIndexCache(p.c_str(), isSd);
        }
        g_server.send(status, "text/plain", status == 200 ? "ok" :
                      (status == 404 ? "not found" : (status == 409 ? "not empty" : "delete failed")));
    });

    g_server.on("/api/fs/restore", HTTP_POST, [this]() {
        if (!authorized()) return;
        const String sdArg = g_server.arg("sd");
        const String p = g_server.arg("path");
        if ((sdArg != "0" && sdArg != "1") || !isSafeAbsolutePath(p.c_str()) ||
            p.length() != std::strlen(p.c_str()) || isProtectedSystemPath(p.c_str()) ||
            !hasExtIgnoreCase(p.c_str(), ".txt.del")) {
            g_server.send(400, "text/plain", "invalid path");
            return;
        }
        const bool isSd = (sdArg == "1");
        const bool ok = library_.restoreBookByPath(p.c_str(), isSd);
        g_server.send(ok ? 200 : 500, "text/plain", ok ? "ok" : "restore failed");
    });

    // --- Wi-Fi Scan ---
    g_server.on("/api/wifi/scan", HTTP_GET, [this]() {
        if (!authorized()) return;
        if (isApMode()) {
            platform::wifiPrepareApScan();
        }
        const int n = WiFi.scanNetworks(false, false);
        g_server.setContentLength(CONTENT_LENGTH_UNKNOWN);
        g_server.send(200, "application/json", "");
        g_server.sendContent("[");
        if (n > 0) {
            constexpr int kMaxNets = 12;
            int picked[kMaxNets];
            int count = 0;
            for (int i = 0; i < n; ++i) {
                const String ssid = WiFi.SSID(i);
                if (!ssid.length() || ssid.length() >= 33) continue;
                int dup = -1;
                for (int j = 0; j < count; ++j) {
                    if (WiFi.SSID(picked[j]) == ssid) {
                        dup = j;
                        break;
                    }
                }
                if (dup >= 0) {
                    if (WiFi.RSSI(i) > WiFi.RSSI(picked[dup])) picked[dup] = i;
                } else if (count < kMaxNets) {
                    picked[count++] = i;
                } else {
                    int weakest = 0;
                    for (int j = 1; j < count; ++j) {
                        if (WiFi.RSSI(picked[j]) < WiFi.RSSI(picked[weakest])) weakest = j;
                    }
                    if (WiFi.RSSI(i) > WiFi.RSSI(picked[weakest])) picked[weakest] = i;
                }
            }
            for (int i = 0; i < count; ++i) {
                for (int j = i + 1; j < count; ++j) {
                    if (WiFi.RSSI(picked[j]) > WiFi.RSSI(picked[i])) {
                        const int tmp = picked[i];
                        picked[i] = picked[j];
                        picked[j] = tmp;
                    }
                }
            }
            char escSsid[72];
            char itemBuf[128];
            for (int i = 0; i < count; ++i) {
                const int idx = picked[i];
                jsonEscapeTo(WiFi.SSID(idx).c_str(), escSsid, sizeof(escSsid));
                const bool enc = platform::wifiScanNetworkEncrypted(idx);
                std::snprintf(itemBuf, sizeof(itemBuf), "%s{\"ssid\":\"%s\",\"rssi\":%d,\"enc\":%s}",
                              i == 0 ? "" : ",", escSsid, static_cast<int>(WiFi.RSSI(idx)),
                              enc ? "true" : "false");
                g_server.sendContent(itemBuf);
            }
        }
        WiFi.scanDelete();
        g_server.sendContent("]");
        g_server.sendContent("");
    });

    // --- Web OTA Firmware Update ---
    g_server.on("/api/ota", HTTP_POST, [this]() {
        if (!authorized()) return;
        const int st = otaStatus_;
        char escErr[64];
        jsonEscapeTo(otaError_, escErr, sizeof(escErr));
        char body[112];
        if (st == 200) {
            std::snprintf(body, sizeof(body), "{\"ok\":true,\"rebooting\":true}");
        } else {
            std::snprintf(body, sizeof(body), "{\"ok\":false,\"error\":\"%s\"}",
                          escErr[0] ? escErr : "ota failed");
        }
        otaStatus_ = 400;
        otaError_[0] = '\0';
        g_server.send(st, "application/json", body);
    }, [this]() { handleOtaUpload(); });

    // --- Bookmarks & Reading Progress Management ---
    auto resolveBookFileSize = [this](bool isSd, const char* path, uint32_t& outSize) -> bool {
        outSize = 0u;
        if ((isSd && !storage_.isSdReady()) || (!isSd && !storage_.isLittleFsReady())) return false;
        if (isSd) bus_.acquire(BusMode::kSpiSd);
        fs::FS& fs = isSd ? storage_.sdFs() : storage_.internalFs();
        File f = fs.open(path, "r");
        const bool ok = static_cast<bool>(f) && !f.isDirectory();
        if (ok) outSize = static_cast<uint32_t>(f.size());
        if (f) f.close();
        if (isSd) bus_.release();
        return ok;
    };

    g_server.on("/api/book/bookmarks", HTTP_GET, [this, resolveBookFileSize]() {
        if (!authorized()) return;
        const String p = g_server.arg("path");
        const String sdArg = g_server.arg("sd");
        if ((sdArg != "0" && sdArg != "1") || !isSafeAbsolutePath(p.c_str()) ||
            p.length() != std::strlen(p.c_str()) || isProtectedSystemPath(p.c_str()) ||
            !hasExtIgnoreCase(p.c_str(), ".txt")) {
            g_server.send(400, "text/plain", "invalid book path");
            return;
        }
        const bool isSd = (sdArg == "1");
        uint32_t fsize = 0u;
        if (!resolveBookFileSize(isSd, p.c_str(), fsize)) {
            g_server.send(404, "text/plain", "book not found");
            return;
        }
        reader::BookmarkStore bmk;
        const bool isAct = library_.isActiveBook(p.c_str(), isSd);
        const reader::BookmarkStore* src = nullptr;
        if (isAct && activeBookmarks_) {
            src = activeBookmarks_;
        } else {
            loadBookmarksForBook(storage_.isLittleFsReady(), isSd, p.c_str(), fsize, bmk);
            src = &bmk;
        }
        const uint32_t resumeOff = src->hasResume() ? src->resumeOffset() : 0u;
        char escPath[160];
        jsonEscapeTo(p.c_str(), escPath, sizeof(escPath));
        g_server.setContentLength(CONTENT_LENGTH_UNKNOWN);
        g_server.send(200, "application/json", "");
        char buf[256];
        std::snprintf(buf, sizeof(buf),
                      "{\"path\":\"%s\",\"sd\":%s,\"size\":%u,\"resumeOffset\":%u,"
                      "\"progressPct\":%u,\"bookmarks\":[",
                      escPath, isSd ? "true" : "false",
                      static_cast<unsigned>(fsize),
                      static_cast<unsigned>(resumeOff),
                      static_cast<unsigned>(calcProgressPct(resumeOff, fsize)));
        g_server.sendContent(buf);
        for (uint8_t i = 0; i < src->count(); ++i) {
            const uint32_t off = src->offsetAt(i);
            std::snprintf(buf, sizeof(buf), "%s{\"offset\":%u,\"pct\":%u}",
                          i == 0 ? "" : ",",
                          static_cast<unsigned>(off),
                          static_cast<unsigned>(calcProgressPct(off, fsize)));
            g_server.sendContent(buf);
        }
        g_server.sendContent("]}");
        g_server.sendContent("");
    });

    g_server.on("/api/book/bookmarks", HTTP_DELETE, [this, resolveBookFileSize]() {
        if (!authorized()) return;
        const String p = g_server.arg("path");
        const String sdArg = g_server.arg("sd");
        if ((sdArg != "0" && sdArg != "1") || !isSafeAbsolutePath(p.c_str()) ||
            p.length() != std::strlen(p.c_str()) || isProtectedSystemPath(p.c_str()) ||
            !hasExtIgnoreCase(p.c_str(), ".txt")) {
            g_server.send(400, "text/plain", "invalid book path");
            return;
        }
        if (!storage_.isLittleFsReady()) {
            g_server.send(503, "text/plain", "storage unavailable");
            return;
        }
        const bool isSd = (sdArg == "1");
        uint32_t fsize = 0u;
        if (!resolveBookFileSize(isSd, p.c_str(), fsize)) {
            g_server.send(404, "text/plain", "book not found");
            return;
        }
        char bmkPath[32];
        FsBookLibrary::bookmarkStorePath(isSd, p.c_str(), bmkPath, sizeof(bmkPath));
        LittleFsIndexStore store(bmkPath);
        reader::BookmarkStore bmk;
        const bool isAct = library_.isActiveBook(p.c_str(), isSd);
        if (isAct && activeBookmarks_) {
            bmk = *activeBookmarks_;
        } else {
            bmk.load(store, fsize);
        }

        if (g_server.hasArg("offset") && g_server.arg("offset").length()) {
            const String offArg = g_server.arg("offset");
            char* end = nullptr;
            const unsigned long off = std::strtoul(offArg.c_str(), &end, 10);
            if (end == offArg.c_str() || *end != '\0') {
                g_server.send(400, "text/plain", "invalid offset");
                return;
            }
            if (bmk.contains(static_cast<uint32_t>(off))) {
                bmk.toggle(static_cast<uint32_t>(off));
            }
        } else {
            while (bmk.count() > 0u) {
                bmk.toggle(bmk.offsetAt(0));
            }
        }
        if (!bmk.save(store, fsize)) {
            g_server.send(500, "text/plain", "save failed");
            return;
        }
        if (isAct && activeBookmarks_) {
            *activeBookmarks_ = bmk;
        }
        g_server.send(200, "text/plain", "ok");
    });

    g_server.on("/api/book/reset-progress", HTTP_POST, [this, resolveBookFileSize]() {
        if (!authorized()) return;
        const String p = g_server.arg("path");
        const String sdArg = g_server.arg("sd");
        if ((sdArg != "0" && sdArg != "1") || !isSafeAbsolutePath(p.c_str()) ||
            p.length() != std::strlen(p.c_str()) || isProtectedSystemPath(p.c_str()) ||
            !hasExtIgnoreCase(p.c_str(), ".txt")) {
            g_server.send(400, "text/plain", "invalid book path");
            return;
        }
        if (!storage_.isLittleFsReady()) {
            g_server.send(503, "text/plain", "storage unavailable");
            return;
        }
        const bool isSd = (sdArg == "1");
        uint32_t fsize = 0u;
        if (!resolveBookFileSize(isSd, p.c_str(), fsize)) {
            g_server.send(404, "text/plain", "book not found");
            return;
        }
        char bmkPath[32];
        FsBookLibrary::bookmarkStorePath(isSd, p.c_str(), bmkPath, sizeof(bmkPath));
        LittleFsIndexStore store(bmkPath);
        reader::BookmarkStore bmk;
        const bool isAct = library_.isActiveBook(p.c_str(), isSd);
        if (isAct && activeBookmarks_) {
            bmk = *activeBookmarks_;
        } else {
            bmk.load(store, fsize);
        }
        bmk.setResume(0u);
        if (!bmk.save(store, fsize)) {
            g_server.send(500, "text/plain", "save failed");
            return;
        }
        if (isAct && activeBookmarks_) {
            *activeBookmarks_ = bmk;
        }
        g_server.send(200, "text/plain", "ok");
    });

    // --- Live E-Ink Framebuffer Snapshot (1-bit monochrome, 4736 B) ---
    g_server.on("/api/screen", HTTP_GET, [this]() {
        if (!authorized()) return;
        if (!canvas_) {
            g_server.send(503, "text/plain", "canvas unavailable");
            return;
        }
        char wBuf[8], hBuf[8];
        std::snprintf(wBuf, sizeof(wBuf), "%u", static_cast<unsigned>(canvas_->width()));
        std::snprintf(hBuf, sizeof(hBuf), "%u", static_cast<unsigned>(canvas_->height()));
        g_server.sendHeader("X-Width", wBuf);
        g_server.sendHeader("X-Height", hBuf);
        g_server.sendHeader("X-Portrait", canvas_->isPortrait() ? "1" : "0");
        g_server.sendHeader("X-Inverted", cfg_.invertDisplay ? "1" : "0");
        g_server.setContentLength(canvas_->size());
        g_server.send(200, "application/octet-stream", "");
        WiFiClient client = g_server.client();
        const uint8_t* ptr = canvas_->data();
        size_t rem = canvas_->size();
        while (rem > 0 && client.connected()) {
            const size_t chunk = rem < 512u ? rem : 512u;
            const size_t w = client.write(ptr, chunk);
            if (w == 0) {
                platform::delayMs(1);
                if (!client.connected()) break;
            } else {
                ptr += w;
                rem -= w;
            }
        }
    });

    // --- Remote Device Actions ---
    g_server.on("/api/device/action", HTTP_POST, [this]() {
        if (!authorized()) return;
        const String act = g_server.arg("action");
        if (act == "full_refresh") {
            pendingAction_ = DeviceAction::kFullRefresh;
            pendingActionAtMs_ = 0u;
        } else if (act == "exit_transfer") {
            pendingAction_ = DeviceAction::kExitTransfer;
            pendingActionAtMs_ = platform::millisNow() + 350u;
        } else if (act == "sleep") {
            pendingAction_ = DeviceAction::kSleep;
            pendingActionAtMs_ = platform::millisNow() + 350u;
        } else if (act == "storage_clear") {
            pendingAction_ = DeviceAction::kStorageClear;
            pendingActionAtMs_ = platform::millisNow() + 350u;
        } else if (act == "reboot") {
            pendingAction_ = DeviceAction::kReboot;
            pendingActionAtMs_ = platform::millisNow() + 350u;
        } else {
            g_server.send(400, "application/json", "{\"ok\":false,\"error\":\"invalid_action\"}");
            return;
        }
        char escAct[24];
        jsonEscapeTo(act.c_str(), escAct, sizeof(escAct));
        char body[64];
        std::snprintf(body, sizeof(body), "{\"ok\":true,\"action\":\"%s\"}", escAct);
        g_server.send(200, "application/json", body);
    });

    // --- Offline Bistable Sleep Note (InkSlip Memo Card) ---
    g_server.on("/api/sleep/note", HTTP_GET, [this]() {
        if (!authorized()) return;
        char escTitle[120]{};
        char escBody[640]{};
        char escQr[220]{};
        if (sleepNote_) {
            jsonEscapeTo(sleepNote_->title, escTitle, sizeof(escTitle));
            jsonEscapeTo(sleepNote_->body, escBody, sizeof(escBody));
            jsonEscapeTo(sleepNote_->qrPayload, escQr, sizeof(escQr));
        }
        g_server.setContentLength(CONTENT_LENGTH_UNKNOWN);
        g_server.send(200, "application/json", "");
        g_server.sendContent("{\"title\":\"");
        g_server.sendContent(escTitle);
        g_server.sendContent("\",\"body\":\"");
        g_server.sendContent(escBody);
        g_server.sendContent("\",\"qr\":\"");
        g_server.sendContent(escQr);
        g_server.sendContent("\"}");
        g_server.sendContent("");
    });

    g_server.on("/api/sleep/note", HTTP_POST, [this]() {
        if (!authorized()) return;
        if (!sleepNote_ || !sleepNoteStore_ || !storage_.isLittleFsReady()) {
            g_server.send(503, "text/plain", "note store unavailable");
            return;
        }
        const String title = g_server.arg("title");
        const String body = g_server.arg("body");
        const String qr = g_server.arg("qr");
        if (title.length() >= sizeof(sleepNote_->title) ||
            body.length() >= sizeof(sleepNote_->body) ||
            qr.length() >= sizeof(sleepNote_->qrPayload)) {
            g_server.send(400, "text/plain", "note too long");
            return;
        }
        services::SleepNote next{};
        std::snprintf(next.title, sizeof(next.title), "%s", title.c_str());
        std::snprintf(next.body, sizeof(next.body), "%s", body.c_str());
        std::snprintf(next.qrPayload, sizeof(next.qrPayload), "%s", qr.c_str());
        if (!services::SleepNoteStore::save(*sleepNoteStore_, next)) {
            g_server.send(500, "text/plain", "save failed");
            return;
        }
        *sleepNote_ = next;
        g_server.send(200, "text/plain", "ok");
    });

    // --- Custom 1-bit Dithered Sleep Wallpaper (4736 B raw monochrome) ---
    g_server.on("/api/sleep/wallpaper", HTTP_POST, [this]() {
        if (!authorized()) return;
        const int st = wallStatus_;
        wallStatus_ = 400;
        g_server.send(st, "text/plain", st == 200 ? "ok" : "wallpaper upload failed");
    }, [this]() { handleWallpaperUpload(); });

    g_server.on("/api/sleep/wallpaper", HTTP_DELETE, [this]() {
        if (!authorized()) return;
        if (!storage_.isLittleFsReady()) {
            g_server.send(503, "text/plain", "storage unavailable");
            return;
        }
        auto& fs = storage_.internalFs();
        if (fs.exists("/config/sleep.bin")) {
            fs.remove("/config/sleep.bin");
        }
        g_server.send(200, "text/plain", "ok");
    });
}

bool WebTransferService::isActiveFontPath(const char* path) const {
    if (!path || cfg_.activeFontPath[0] == '\0') return false;
    return strcasecmp(path, cfg_.activeFontPath) == 0;
}

bool WebTransferService::authorized(bool respond, bool cacheable) {
    if (!isRunning() || !pin_[0] || !sessionToken_[0]) {
        if (respond) {
            g_server.sendHeader("Cache-Control", "no-store");
            g_server.send(401, "application/json", "{\"error\":\"pin_required\"}");
        }
        return false;
    }
    const String tok = g_server.header("X-Reader-Token");
    const bool tokenOk = constantTimeEquals(tok.c_str(), sessionToken_);
    const bool basicOk = !tokenOk && g_server.authenticate("admin", pin_);
    if (!tokenOk && !basicOk) {
        if (respond) {
            g_server.sendHeader("Cache-Control", "no-store");
            g_server.send(401, "application/json", "{\"error\":\"pin_required\"}");
        }
        return false;
    }
    if (g_server.method() != HTTP_GET && g_server.header("X-Reader") != "1") {
        if (respond) g_server.send(403, "text/plain", "missing request header");
        return false;
    }
    session_.activity(platform::millisNow());
    if (respond && !cacheable) g_server.sendHeader("Cache-Control", "no-store");
    return true;
}

void WebTransferService::cancelUpload() {
    if (uploadToSd_) bus_.acquire(BusMode::kSpiSd);
    if (uploadFile_) uploadFile_.close();
    if (upload_.pending()) {
        auto& fs = uploadToSd_ ? storage_.sdFs() : storage_.internalFs();
        upload_.cancel(fs);
    }
    if (uploadToSd_) bus_.release();
    uploadToSd_ = false;
    uploadStatus_ = 400;
}

void WebTransferService::handleUpload(bool fromFileManager) {
    auto& part = g_server.upload();
    if (part.status == UPLOAD_FILE_START) {
        cancelUpload();
        // Multipart callbacks precede the HTTP handler. Authenticate before opening anything.
        if (!authorized(false)) return;
        if (fromFileManager || g_server.hasArg("sd")) {
            const String sdArg = g_server.hasArg("sd") ? g_server.arg("sd") : String(storage_.isSdReady() ? "1" : "0");
            if (sdArg != "0" && sdArg != "1") { uploadStatus_ = 400; return; }
            uploadToSd_ = (sdArg == "1");
        } else {
            uploadToSd_ = storage_.isSdReady();
        }
        if ((uploadToSd_ && !storage_.isSdReady()) || (!uploadToSd_ && !storage_.isLittleFsReady())) {
            uploadStatus_ = 503;
            return;
        }
    } else if (!upload_.pending()) return;
    if (part.status == UPLOAD_FILE_ABORTED) { cancelUpload(); return; }

    session_.activity(platform::millisNow());
    if (uploadToSd_) bus_.acquire(BusMode::kSpiSd);
    auto& fs = uploadToSd_ ? storage_.sdFs() : storage_.internalFs();
    if (part.status == UPLOAD_FILE_START) {
        if (fromFileManager) {
            String dirArg = g_server.arg("dir");
            if (dirArg.length() == 0) dirArg = "/";
            const char* dirPath = dirArg.c_str();
            if (!isSafeDirArg(dirPath) || isProtectedSystemPath(dirPath)) {
                uploadStatus_ = 400;
            } else {
                if (std::strcmp(dirPath, "/") != 0 && !fs.exists(dirPath)) {
                    uploadStatus_ = 404;
                } else {
                    uploadStatus_ = upload_.prepareInDir(fs, dirPath, part.filename.c_str(), platform::randomU32());
                }
            }
        } else {
            const bool isRfnt = hasExtIgnoreCase(part.filename.c_str(), ".rfnt");
            if (isRfnt) {
                if (!fs.exists("/fonts")) fs.mkdir("/fonts");
            } else if (uploadToSd_) {
                if (!fs.exists("/books")) fs.mkdir("/books");
            }
            uploadStatus_ = upload_.prepare(fs, part.filename.c_str(), uploadToSd_, platform::randomU32());
        }
        if (!uploadStatus_) {
            uploadFile_ = fs.open(upload_.temp(), "w");
            if (!uploadFile_) uploadStatus_ = 507;
        }
    } else if (part.status == UPLOAD_FILE_WRITE) {
        if (uploadFile_.write(part.buf, part.currentSize) != part.currentSize) uploadStatus_ = 507;
    } else if (part.status == UPLOAD_FILE_END) {
        uploadFile_.close();
        uploadStatus_ = upload_.finish(fs, part.totalSize) ? 200 : 500;
    }
    if (uploadStatus_ >= 400 && upload_.pending()) {
        if (uploadFile_) uploadFile_.close();
        upload_.cancel(fs);
    }
    if (uploadToSd_) bus_.release();
}

void WebTransferService::cancelWallpaperUpload() {
    if (wallFile_) wallFile_.close();
    if (storage_.isLittleFsReady()) {
        auto& fs = storage_.internalFs();
        if (fs.exists("/config/sleep.bin.part")) {
            fs.remove("/config/sleep.bin.part");
        }
    }
    wallBytes_ = 0;
    wallStatus_ = 400;
}

void WebTransferService::handleWallpaperUpload() {
    auto& part = g_server.upload();
    if (part.status == UPLOAD_FILE_START) {
        cancelWallpaperUpload();
        if (!authorized(false)) {
            wallStatus_ = 401;
            return;
        }
        if (!storage_.isLittleFsReady()) {
            wallStatus_ = 503;
            return;
        }
        auto& fs = storage_.internalFs();
        if (!fs.exists("/config")) fs.mkdir("/config");
        wallFile_ = fs.open("/config/sleep.bin.part", "w");
        wallBytes_ = 0;
        wallStatus_ = wallFile_ ? 0 : 507;
    } else if (part.status == UPLOAD_FILE_WRITE) {
        if (!wallFile_ || wallStatus_ != 0) return;
        session_.activity(platform::millisNow());
        if (wallBytes_ + part.currentSize > gfx::Canvas::kBufferSize) {
            wallStatus_ = 400;
            cancelWallpaperUpload();
            wallStatus_ = 400;
            return;
        }
        if (wallFile_.write(part.buf, part.currentSize) != part.currentSize) {
            cancelWallpaperUpload();
            wallStatus_ = 507;
            return;
        }
        wallBytes_ += part.currentSize;
    } else if (part.status == UPLOAD_FILE_END) {
        if (!wallFile_ || wallStatus_ != 0) {
            cancelWallpaperUpload();
            return;
        }
        wallFile_.close();
        auto& fs = storage_.internalFs();
        if (wallBytes_ != gfx::Canvas::kBufferSize) {
            fs.remove("/config/sleep.bin.part");
            wallStatus_ = 400;
            return;
        }
        if (fs.exists("/config/sleep.bin")) fs.remove("/config/sleep.bin");
        if (fs.rename("/config/sleep.bin.part", "/config/sleep.bin")) {
            wallStatus_ = 200;
        } else {
            fs.remove("/config/sleep.bin.part");
            wallStatus_ = 500;
        }
    } else if (part.status == UPLOAD_FILE_ABORTED) {
        cancelWallpaperUpload();
    }
}

void WebTransferService::cancelOta() {
    if (otaActive_) {
        platform::otaEnd(false);
        otaActive_ = false;
    }
    otaSawHeader_ = false;
}

void WebTransferService::handleOtaUpload() {
    auto& part = g_server.upload();
    if (part.status == UPLOAD_FILE_START) {
        cancelOta();
        otaStatus_ = 400;
        otaError_[0] = '\0';
        if (!authorized(false)) {
            otaStatus_ = 401;
            std::snprintf(otaError_, sizeof(otaError_), "unauthorized");
            return;
        }
        if (!hasExtIgnoreCase(part.filename.c_str(), ".bin")) {
            otaStatus_ = 400;
            std::snprintf(otaError_, sizeof(otaError_), "expected .bin firmware");
            return;
        }
        const uint32_t maxSpace = platform::otaMaxFirmwareBytes();
        if (maxSpace < 65536u || !platform::otaBegin(maxSpace)) {
            otaStatus_ = 507;
            std::snprintf(otaError_, sizeof(otaError_), "not enough flash space");
            return;
        }
        otaActive_ = true;
        otaSawHeader_ = false;
        Serial.printf("[OTA] Begin %s (max=%u)\n", part.filename.c_str(), static_cast<unsigned>(maxSpace));
    } else if (part.status == UPLOAD_FILE_WRITE) {
        if (!otaActive_) return;
        session_.activity(platform::millisNow());
        platform::wdtFeed();
        if (!otaSawHeader_ && part.currentSize > 0) {
            otaSawHeader_ = true;
            if (!platform::otaValidateHeader(part.buf, part.currentSize)) {
                cancelOta();
                otaStatus_ = 400;
                std::snprintf(otaError_, sizeof(otaError_), "invalid firmware image magic");
                return;
            }
        }
        if (platform::otaWrite(part.buf, part.currentSize) != part.currentSize) {
            cancelOta();
            otaStatus_ = 500;
            std::snprintf(otaError_, sizeof(otaError_), "flash write failed");
        }
    } else if (part.status == UPLOAD_FILE_END) {
        if (!otaActive_) return;
        otaActive_ = false;
        if (!otaSawHeader_ || part.totalSize < 65536u) {
            platform::otaEnd(false);
            otaStatus_ = 400;
            std::snprintf(otaError_, sizeof(otaError_), "firmware file too small");
            return;
        }
        if (platform::otaEnd(true)) {
            otaStatus_ = 200;
            otaError_[0] = '\0';
            otaRebootAtMs_ = platform::millisNow() + 800u;
            Serial.printf("[OTA] Verified %u bytes, reboot scheduled\n", static_cast<unsigned>(part.totalSize));
        } else {
            otaStatus_ = 500;
            std::snprintf(otaError_, sizeof(otaError_), "verify failed (%u)",
                          static_cast<unsigned>(platform::otaErrorCode()));
        }
    } else if (part.status == UPLOAD_FILE_ABORTED) {
        cancelOta();
        otaStatus_ = 499;
        std::snprintf(otaError_, sizeof(otaError_), "upload aborted");
    }
}

void WebTransferService::commitConfig(const services::ReaderConfig& next, bool font) {
    if (!storage_.isLittleFsReady() || !services::ConfigStore::save(cfgStore_, next)) {
        g_server.send(500, "text/plain", "not persisted");
        return;
    }
    if (font || next.fontPixelSize != cfg_.fontPixelSize ||
        std::strcmp(next.activeFontPath, cfg_.activeFontPath) != 0) {
        fontChanged_ = true;
    }
    if (std::strcmp(next.localeCode(), cfg_.localeCode()) != 0 ||
        next.utcOffsetMinutes != cfg_.utcOffsetMinutes ||
        next.invertDisplay != cfg_.invertDisplay) {
        liveRefreshNeeded_ = true;
    }
    if (!font) configChanged_ = true;
    cfg_ = next;
    g_server.send(200, "text/plain", "ok");
}

}  // namespace drivers
#endif

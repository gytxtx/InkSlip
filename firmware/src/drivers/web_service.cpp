#include "web_service.h"

#if INKSLIP_TARGET_EMBEDDED
#include <Arduino.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <strings.h>
#include "builtin_fusion_font.h"
#include "font_format.h"
#include "i18n.h"
#include "path_util.h"
#include "progmem.h"
#include "web_ui_html.h"

namespace drivers {

namespace {
platform::HttpServer g_server(80);
volatile bool g_sntpNotified = false;

static const char kMimeTextP[] PROGMEM = "text/plain";
static const char kMimeJsonP[] PROGMEM = "application/json";
static const char kMimeOctetP[] PROGMEM = "application/octet-stream";
static const char kMimeHtmlP[] PROGMEM = "text/html; charset=utf-8";
static const char kMimeUtf8TextP[] PROGMEM = "text/plain; charset=utf-8";

void onPlatformSntpSync() {
    g_sntpNotified = true;
}

inline void sendTextP(int code, PGM_P body) {
    g_server.send_P(code, kMimeTextP, body);
}

inline void sendJsonP(int code, PGM_P body) {
    g_server.send_P(code, kMimeJsonP, body);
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

// Streaming chunked JSON writer with a single 512 B buffer (eliminates large per-field
// JSON escape stack buffers and batches small TCP writes).
class ChunkedJsonWriter {
public:
    void begin() {
        len_ = 0;
        g_server.setContentLength(CONTENT_LENGTH_UNKNOWN);
        g_server.send_P(200, kMimeJsonP, PSTR(""));
    }

    void flush() {
        if (len_ > 0) {
            g_server.sendContent(buf_, len_);
            len_ = 0;
        }
    }

    void end() {
        flush();
        g_server.sendContent_P(PSTR(""));
    }

    void ch(char c) {
        if (len_ >= sizeof(buf_)) flush();
        buf_[len_++] = c;
    }

    void raw(const char* s, size_t n) {
        while (n > 0) {
            const size_t avail = sizeof(buf_) - len_;
            if (avail == 0) {
                flush();
                continue;
            }
            const size_t take = (n < avail) ? n : avail;
            std::memcpy(buf_ + len_, s, take);
            len_ += take;
            s += take;
            n -= take;
        }
    }

    void raw(const char* s) {
        if (s) raw(s, std::strlen(s));
    }

    void rawP(PGM_P s) {
        if (!s) return;
        for (const char* p = s;; ++p) {
            const char c = static_cast<char>(pgm_read_byte(p));
            if (c == '\0') break;
            ch(c);
        }
    }

    void quoted(const char* src) {
        ch('"');
        if (src) {
            for (const unsigned char* p = reinterpret_cast<const unsigned char*>(src); *p != '\0'; ++p) {
                if (*p < 0x20u) {
                    static const char kHexP[] PROGMEM = "0123456789abcdef";
                    rawP(PSTR("\\u00"));
                    ch(static_cast<char>(pgm_read_byte(&kHexP[*p >> 4])));
                    ch(static_cast<char>(pgm_read_byte(&kHexP[*p & 0x0Fu])));
                } else if (*p == '"' || *p == '\\') {
                    ch('\\');
                    ch(static_cast<char>(*p));
                } else {
                    ch(static_cast<char>(*p));
                }
            }
        }
        ch('"');
    }

    void keyP(PGM_P key, bool comma = true) {
        if (comma) ch(',');
        ch('"');
        rawP(key);
        rawP(PSTR("\":"));
    }

    void kvStr(PGM_P key, const char* val, bool comma = true) {
        keyP(key, comma);
        quoted(val);
    }

    void kvBool(PGM_P key, bool val, bool comma = true) {
        keyP(key, comma);
        rawP(val ? PSTR("true") : PSTR("false"));
    }

    void kvU32(PGM_P key, uint32_t val, bool comma = true) {
        keyP(key, comma);
        char tmp[16];
        const int n = std::snprintf(tmp, sizeof(tmp), "%u", static_cast<unsigned>(val));
        if (n > 0) raw(tmp, static_cast<size_t>(n));
    }

    void kvI32(PGM_P key, int32_t val, bool comma = true) {
        keyP(key, comma);
        char tmp[16];
        const int n = std::snprintf(tmp, sizeof(tmp), "%d", static_cast<int>(val));
        if (n > 0) raw(tmp, static_cast<size_t>(n));
    }

    void kvU64(PGM_P key, uint64_t val, bool comma = true) {
        keyP(key, comma);
        char tmp[24];
        formatU64(val, tmp, sizeof(tmp));
        raw(tmp);
    }

private:
    char buf_[512];
    size_t len_ = 0;
};

bool writeAllToClient(WiFiClient& client, const uint8_t* data, size_t len) {
    size_t off = 0;
    while (off < len && client.connected()) {
        const size_t w = client.write(data + off, len - off);
        if (w == 0) {
            platform::delayMs(1);
            if (!client.connected()) return false;
        } else {
            off += w;
        }
    }
    return off == len;
}

void sanitizeHeaderFilename(const char* src, char* dst, size_t cap) {
    if (!dst || cap == 0) return;
    size_t w = 0;
    if (src) {
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(src);
             *p && w + 1 < cap; ++p) {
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

void makeRandomChars(char* out, size_t count) {
    static const char kAlphabetP[] PROGMEM = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    uint8_t bytes[24];
    const size_t n = (count < sizeof(bytes)) ? count : sizeof(bytes);
    platform::fillRandom(bytes, n);
    for (size_t i = 0; i < n; ++i) {
        out[i] = static_cast<char>(pgm_read_byte(&kAlphabetP[bytes[i] & 31u]));
    }
    out[n] = '\0';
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

void formatOptionalTenths(int16_t tenths, char* dst, size_t cap) {
    if (!dst || cap == 0) return;
    if (tenths == services::WeatherSnapshot::kTempUnset) {
        dst[0] = '\0';
        return;
    }
    if ((tenths % 10) == 0) {
        std::snprintf(dst, cap, "%d", static_cast<int>(tenths / 10));
    } else {
        services::WeatherStore::formatTenths(tenths, dst, cap);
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

// Parse an integer in [minVal, maxVal] from a non-NUL-terminated span [s, s + len).
bool parseBoundedInt(const char* s, size_t len, long minVal, long maxVal, long& out) {
    if (!s || len == 0 || len > 11) return false;
    char tmp[12];
    std::memcpy(tmp, s, len);
    tmp[len] = '\0';
    char* end = nullptr;
    const long v = std::strtol(tmp, &end, 10);
    if (end == tmp || *end != '\0' || v < minVal || v > maxVal) return false;
    out = v;
    return true;
}

bool copyValidatedArg(const char* argName, char* out, size_t cap) {
    if (!out || cap == 0) return false;
    const String v = g_server.arg(argName);
    const size_t len = v.length();
    if (len == 0 || len >= cap || len != std::strlen(v.c_str())) {
        out[0] = '\0';
        return false;
    }
    std::memcpy(out, v.c_str(), len + 1);
    return true;
}

// Single functor type for all routes: generates ONE std::function instantiation instead of ~30.
struct MemberCallback {
    WebTransferService* svc;
    void (WebTransferService::*fn)();
    void operator()() const { (svc->*fn)(); }
};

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
        g_sntpNotified = false;
        const char* primaryNtp = cfg_.ntpServer[0] ? cfg_.ntpServer : "ntp.aliyun.com";
        platform::sntpStartUtc(primaryNtp, "pool.ntp.org", onPlatformSntpSync);
    } else {
        makeRandomChars(hotspot_, 8u);
        if (!platform::wifiStartAp(app_info::kApSsid, hotspot_)) {
            platform::wifiSleep();
            session_.stop();
            ipBuf_[0] = 0;
            return false;
        }
        platform::wifiFormatApIp(ipBuf_, sizeof(ipBuf_));
    }

    makePin(pin_);
    makeRandomChars(sessionToken_, sizeof(sessionToken_) - 1u);
    authFailures_ = 0;
    authLockUntilMs_ = 0;
    if (!routesRegistered_) {
        static const char* kCollectedHeaders[] = {"X-Reader", "X-Reader-Token", "If-None-Match"};
        platform::httpCollectHeaders(g_server, kCollectedHeaders, 3u);
        registerRoutes();
        routesRegistered_ = true;
    }
    session_.activity(platform::millisNow());
    storage_.invalidateLittleFsSpace();
    g_server.begin();
    platform::httpOptimizeServer(g_server);
    Serial.printf_P(PSTR("[WEB] Started (%s:%s) http://%s heap=%u\n"),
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
    Serial.printf_P(PSTR("[WEB] Stopped, Wi-Fi sleeping, heap=%u\n"),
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
        Serial.println(F("[OTA] Rebooting into updated firmware..."));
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
    Serial.printf_P(PSTR("[UTC] %04u-%02u-%02u %02u:%02u:%02u rtc=%s\n"),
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

bool WebTransferService::parseStorageAndPath(bool& isSd, char* pathOut, size_t pathCap,
                                             const char* requiredExt, bool requireStorageReady,
                                             const char* pathArg) {
    const String sdArg = g_server.arg("sd");
    if ((sdArg != "0" && sdArg != "1") || !copyValidatedArg(pathArg, pathOut, pathCap) ||
        !services::PathUtil::isSafeAbsolutePath(pathOut, 96u, false) ||
        services::PathUtil::isProtectedPath(pathOut) ||
        (requiredExt && !services::PathUtil::hasExtIgnoreCase(pathOut, requiredExt))) {
        sendTextP(400, PSTR("invalid path"));
        return false;
    }
    isSd = (sdArg == "1");
    if (requireStorageReady &&
        ((isSd && !storage_.isSdReady()) || (!isSd && !storage_.isLittleFsReady()))) {
        sendTextP(503, PSTR("storage unavailable"));
        return false;
    }
    return true;
}

bool WebTransferService::resolveBookFileSize(bool isSd, const char* path, uint32_t& outSize) {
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
}

void WebTransferService::registerRoutes() {
    struct RouteDef {
        PGM_P uri;
        HTTPMethod method;
        RouteFn handler;
        RouteFn upload;
    };
    const RouteDef routes[] = {
        {PSTR("/"), HTTP_GET, &WebTransferService::routeIndex, nullptr},
        {PSTR("/favicon.ico"), HTTP_GET, &WebTransferService::routeFavicon, nullptr},
        {PSTR("/api/auth"), HTTP_POST, &WebTransferService::routeAuth, nullptr},
        {PSTR("/api/status"), HTTP_GET, &WebTransferService::routeStatus, nullptr},
        {PSTR("/api/books"), HTTP_GET, &WebTransferService::routeBooks, nullptr},
        {PSTR("/api/fonts"), HTTP_GET, &WebTransferService::routeFonts, nullptr},
        {PSTR("/api/font"), HTTP_POST, &WebTransferService::routeSelectFont, nullptr},
        {PSTR("/api/book"), HTTP_DELETE, &WebTransferService::routeDeleteBook, nullptr},
        {PSTR("/api/book/restore"), HTTP_POST, &WebTransferService::routeRestoreBook, nullptr},
        {PSTR("/api/weather"), HTTP_POST, &WebTransferService::routeWeather, nullptr},
        {PSTR("/api/config"), HTTP_POST, &WebTransferService::routeConfig, nullptr},
        {PSTR("/api/time"), HTTP_POST, &WebTransferService::routeTime, nullptr},
        {PSTR("/api/config/reset"), HTTP_POST, &WebTransferService::routeConfigReset, nullptr},
        {PSTR("/api/upload"), HTTP_POST, &WebTransferService::routeUploadDone, &WebTransferService::routeUploadQuick},
        {PSTR("/api/fs/list"), HTTP_GET, &WebTransferService::routeFsList, nullptr},
        {PSTR("/api/fs/upload"), HTTP_POST, &WebTransferService::routeUploadDone, &WebTransferService::routeUploadFs},
        {PSTR("/api/fs/download"), HTTP_GET, &WebTransferService::routeFsDownload, nullptr},
        {PSTR("/api/fs/preview"), HTTP_GET, &WebTransferService::routeFsPreview, nullptr},
        {PSTR("/api/fs/mkdir"), HTTP_POST, &WebTransferService::routeFsMkdir, nullptr},
        {PSTR("/api/fs/rename"), HTTP_POST, &WebTransferService::routeFsRename, nullptr},
        {PSTR("/api/fs/item"), HTTP_DELETE, &WebTransferService::routeFsDelete, nullptr},
        {PSTR("/api/fs/restore"), HTTP_POST, &WebTransferService::routeRestoreBook, nullptr},
        {PSTR("/api/wifi/scan"), HTTP_GET, &WebTransferService::routeWifiScan, nullptr},
        {PSTR("/api/ota"), HTTP_POST, &WebTransferService::routeOtaDone, &WebTransferService::routeOtaUpload},
        {PSTR("/api/book/bookmarks"), HTTP_GET, &WebTransferService::routeGetBookmarks, nullptr},
        {PSTR("/api/book/bookmarks"), HTTP_DELETE, &WebTransferService::routeDeleteBookmarks, nullptr},
        {PSTR("/api/book/reset-progress"), HTTP_POST, &WebTransferService::routeResetProgress, nullptr},
        {PSTR("/api/screen"), HTTP_GET, &WebTransferService::routeScreen, nullptr},
        {PSTR("/api/device/action"), HTTP_POST, &WebTransferService::routeDeviceAction, nullptr},
        {PSTR("/api/sleep/note"), HTTP_GET, &WebTransferService::routeGetSleepNote, nullptr},
        {PSTR("/api/sleep/note"), HTTP_POST, &WebTransferService::routeSaveSleepNote, nullptr},
        {PSTR("/api/sleep/wallpaper"), HTTP_POST, &WebTransferService::routeWallpaperDone, &WebTransferService::routeWallpaperUpload},
        {PSTR("/api/sleep/wallpaper"), HTTP_DELETE, &WebTransferService::routeDeleteWallpaper, nullptr},
    };
    for (const auto& r : routes) {
        const String uri(FPSTR(r.uri));
        if (r.upload) {
            g_server.on(uri, r.method, MemberCallback{this, r.handler}, MemberCallback{this, r.upload});
        } else {
            g_server.on(uri, r.method, MemberCallback{this, r.handler});
        }
    }
}

void WebTransferService::routeIndex() {
    if (!isRunning()) {
        sendTextP(503, PSTR("service stopped"));
        return;
    }
    session_.activity(platform::millisNow());
    g_server.sendHeader(F("ETag"), kWebUiEtag);
    g_server.sendHeader(F("Cache-Control"), F("private, no-cache"));
    g_server.sendHeader(F("Vary"), F("Accept-Encoding"));
    if (g_server.header(F("If-None-Match")).indexOf(kWebUiEtag) >= 0) {
        sendTextP(304, PSTR(""));
        return;
    }
    g_server.sendHeader(F("Content-Encoding"), F("gzip"));
    g_server.send_P(200, kMimeHtmlP, reinterpret_cast<const char*>(kWebUiHtmlGz), kWebUiHtmlGzLen);
}

void WebTransferService::routeFavicon() {
    g_server.sendHeader(F("Cache-Control"), F("public, max-age=86400"));
    sendTextP(204, PSTR(""));
}

void WebTransferService::routeAuth() {
    if (!isRunning() || pin_[0] == '\0') {
        sendJsonP(503, PSTR("{\"ok\":false}"));
        return;
    }
    String readerHdr = g_server.header(F("X-Reader"));
    readerHdr.trim();
    if (readerHdr != "1") {
        sendTextP(403, PSTR("missing request header"));
        return;
    }
    g_server.sendHeader(F("Cache-Control"), F("no-store"));
    const uint32_t now = platform::millisNow();
    if (authLockUntilMs_ != 0u && static_cast<int32_t>(authLockUntilMs_ - now) > 0) {
        const uint32_t remSec = (static_cast<uint32_t>(authLockUntilMs_ - now) + 999u) / 1000u;
        char body[48];
        snprintf_P(body, sizeof(body), PSTR("{\"ok\":false,\"retryAfter\":%u}"),
                   static_cast<unsigned>(remSec));
        g_server.send(429, FPSTR(kMimeJsonP), body);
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
        snprintf_P(body, sizeof(body), PSTR("{\"ok\":true,\"token\":\"%s\"}"), sessionToken_);
        g_server.send(200, FPSTR(kMimeJsonP), body);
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
    snprintf_P(body, sizeof(body), PSTR("{\"ok\":false,\"retryAfter\":%u}"),
               static_cast<unsigned>(lockSec));
    g_server.send(lockSec > 0 ? 429 : 401, FPSTR(kMimeJsonP), body);
}

void WebTransferService::routeStatus() {
    if (!authorized()) return;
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

    const auto fsSp = storage_.littleFsSpace();
    const auto sdSp = storage_.sdSpace();
    const auto sysInfo = platform::systemInfo();

    ChunkedJsonWriter jw;
    jw.begin();
    jw.ch('{');
    jw.kvStr(PSTR("ip"), ipBuf_, false);
    jw.kvBool(PSTR("ap"), isApMode());
    jw.kvU32(PSTR("bat"), batteryPct_);
    jw.kvBool(PSTR("sd"), storage_.isSdReady());
    jw.kvStr(PSTR("sdDiag"), storage_.sdDiagText());
    jw.kvU64(PSTR("fsTotal"), fsSp.totalBytes);
    jw.kvU64(PSTR("fsUsed"), fsSp.usedBytes);
    jw.kvU64(PSTR("sdTotal"), sdSp.totalBytes);
    jw.kvU64(PSTR("sdUsed"), sdSp.usedBytes);
    jw.kvU32(PSTR("heap"), sysInfo.freeHeapBytes);
    jw.kvU32(PSTR("maxBlock"), sysInfo.maxAllocBlockBytes);
    jw.kvU32(PSTR("uptimeSec"), platform::millisNow() / 1000u);
    jw.kvU32(PSTR("fullRefreshes"), scheduler_ ? scheduler_->totalFullRefreshes() : 0u);
    jw.kvU32(PSTR("partialRefreshes"), scheduler_ ? scheduler_->totalPartialRefreshes() : 0u);
    jw.kvU32(PSTR("sessionMin"), stats_ ? stats_->activeSeconds() / 60u : 0u);
    jw.kvStr(PSTR("indoorTemp"), indoorTemp_ ? indoorTemp_ : "--");
    jw.kvStr(PSTR("indoorHumi"), indoorHumi_ ? indoorHumi_ : "--");
    jw.kvStr(PSTR("weather"), weatherSummary);
    jw.kvStr(PSTR("font"), cfg_.activeFontPath);
    jw.kvU32(PSTR("builtinFontPx"), gfx::BuiltinFusionFont::kPixelSize);
    jw.kvU32(PSTR("builtinFontGlyphs"), gfx::BuiltinFusionFont::glyphCount());
    jw.kvBool(PSTR("timeValid"), clock_.valid());
    jw.kvBool(PSTR("rtcVerified"), clock_.onRtc());

    jw.keyP(PSTR("config"));
    jw.ch('{');
    bool firstCfg = true;
    for (size_t i = 0; i < services::ConfigField::count(); ++i) {
        const auto field = services::ConfigField::at(i);
        char value[33];
        if (field.access != services::ConfigAccess::kPublic ||
            !field.format(cfg_, value, sizeof(value))) continue;
        if (!firstCfg) jw.ch(',');
        jw.ch('"');
        jw.raw(field.id);
        jw.rawP(PSTR("\":"));
        if (field.isString()) {
            jw.quoted(value);
        } else {
            jw.raw(value);
        }
        firstCfg = false;
    }
    jw.ch('}');

    jw.kvStr(PSTR("version"), app_info::kVersion);
    jw.kvStr(PSTR("chip"), sysInfo.chipName);
    jw.kvStr(PSTR("board"), sysInfo.boardName);
    jw.kvU32(PSTR("psramFree"), sysInfo.psramFreeBytes);
    jw.kvStr(PSTR("timeText"), timeText_ ? timeText_ : "");
    jw.kvStr(PSTR("dateText"), dateText_ ? dateText_ : "");
    jw.kvStr(PSTR("lunarText"), lunarText_ ? lunarText_ : "");
    jw.kvBool(PSTR("hasSleepNote"), sleepNote_ && sleepNote_->hasData());
    jw.kvBool(PSTR("hasSleepWallpaper"),
              sleepWallpaperStore_ && sleepWallpaperStore_->size() == gfx::Canvas::kBufferSize);

    jw.keyP(PSTR("activeBook"));
    if (library_.hasActiveBook()) {
        const char* aPath = library_.activeBookPath();
        const bool aSd = library_.activeBookFromSd();
        const uint32_t aSize = library_.activeStream() ? library_.activeStream()->size() : 0u;
        uint32_t resumeOff = 0u;
        uint8_t bmkCnt = 0u;
        if (activeBookmarks_) {
            resumeOff = activeBookmarks_->hasResume() ? activeBookmarks_->resumeOffset() : 0u;
            bmkCnt = activeBookmarks_->count();
        } else {
            reader::BookmarkStore bmk;
            if (loadBookmarksForBook(storage_.isLittleFsReady(), aSd, aPath, aSize, bmk)) {
                resumeOff = bmk.hasResume() ? bmk.resumeOffset() : 0u;
                bmkCnt = bmk.count();
            }
        }
        jw.ch('{');
        jw.kvStr(PSTR("name"), services::PathUtil::baseName(aPath), false);
        jw.kvStr(PSTR("path"), aPath);
        jw.kvBool(PSTR("sd"), aSd);
        jw.kvU32(PSTR("size"), aSize);
        jw.kvU32(PSTR("resumeOffset"), resumeOff);
        jw.kvU32(PSTR("progressPct"), calcProgressPct(resumeOff, aSize));
        jw.kvU32(PSTR("bookmarkCount"), bmkCnt);
        jw.ch('}');
    } else {
        jw.rawP(PSTR("null"));
    }

    jw.keyP(PSTR("weatherData"));
    if (weather_ && weather_->hasData()) {
        char tmpS[12], minS[12], maxS[12], humS[8];
        const char* curCond = (weather_->condCode != 0u)
                                  ? ui::weatherConditionName(curLang, weather_->condCode)
                                  : weather_->condition;
        if (!curCond || curCond[0] == '\0') curCond = weather_->condition;
        formatOptionalTenths(weather_->tempTenths, tmpS, sizeof(tmpS));
        formatOptionalTenths(weather_->minTenths, minS, sizeof(minS));
        formatOptionalTenths(weather_->maxTenths, maxS, sizeof(maxS));
        if (weather_->humidityPct <= 100u) {
            std::snprintf(humS, sizeof(humS), "%u", static_cast<unsigned>(weather_->humidityPct));
        } else {
            humS[0] = '\0';
        }
        jw.ch('{');
        jw.kvBool(PSTR("hasData"), true, false);
        jw.kvStr(PSTR("city"), weather_->city);
        jw.kvStr(PSTR("cond"), curCond);
        jw.kvU32(PSTR("condCode"), weather_->condCode);
        jw.kvStr(PSTR("temp"), tmpS);
        jw.kvStr(PSTR("min"), minS);
        jw.kvStr(PSTR("max"), maxS);
        jw.kvStr(PSTR("humi"), humS);
        jw.keyP(PSTR("forecast"));
        jw.ch('[');
        const uint8_t fCnt = weather_->forecastCount > 3u ? 3u : weather_->forecastCount;
        for (uint8_t i = 0; i < fCnt; ++i) {
            const char* dLbl = (weather_->dayLabelSlots[i] != 0u)
                                   ? ui::weatherDaySlotName(curLang, weather_->dayLabelSlots[i])
                                   : weather_->days[i].label;
            if (!dLbl || dLbl[0] == '\0') dLbl = weather_->days[i].label;
            const char* dCond = (weather_->dayCondCodes[i] != 0u)
                                    ? ui::weatherConditionName(curLang, weather_->dayCondCodes[i])
                                    : weather_->days[i].cond;
            if (!dCond || dCond[0] == '\0') dCond = weather_->days[i].cond;
            char loS[8], hiS[8];
            std::snprintf(loS, sizeof(loS), "%d", static_cast<int>(weather_->days[i].lowC));
            std::snprintf(hiS, sizeof(hiS), "%d", static_cast<int>(weather_->days[i].highC));
            if (i > 0) jw.ch(',');
            jw.ch('{');
            jw.kvStr(PSTR("label"), dLbl, false);
            jw.kvStr(PSTR("cond"), dCond);
            jw.kvStr(PSTR("low"), loS);
            jw.kvStr(PSTR("high"), hiS);
            jw.kvU32(PSTR("labelSlot"), weather_->dayLabelSlots[i]);
            jw.kvU32(PSTR("condCode"), weather_->dayCondCodes[i]);
            jw.ch('}');
        }
        jw.rawP(PSTR("]}"));
    } else {
        jw.rawP(PSTR("{\"hasData\":false,\"city\":\"\",\"cond\":\"\",\"condCode\":0,"
                     "\"temp\":\"\",\"min\":\"\",\"max\":\"\",\"humi\":\"\",\"forecast\":[]}"));
    }
    jw.ch('}');
    jw.end();
}

void WebTransferService::routeBooks() {
    if (!authorized()) return;
    library_.refresh();

    ChunkedJsonWriter jw;
    jw.begin();
    jw.ch('[');
    const uint16_t cnt = library_.count();
    bool first = true;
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
        if (!first) jw.ch(',');
        jw.ch('{');
        jw.kvStr(PSTR("name"), e.name, false);
        jw.kvStr(PSTR("path"), e.path);
        jw.kvU32(PSTR("size"), e.fileSize);
        jw.kvBool(PSTR("sd"), e.fromSd);
        jw.kvBool(PSTR("active"), isAct);
        jw.kvBool(PSTR("deleted"), false);
        jw.kvU32(PSTR("resumeOffset"), resumeOff);
        jw.kvU32(PSTR("progressPct"), calcProgressPct(resumeOff, e.fileSize));
        jw.kvU32(PSTR("bookmarkCount"), bmkCnt);
        jw.ch('}');
        first = false;
    }

    auto emitDeletedDir = [&](fs::FS& fs, const char* dirPath, bool acquireSd) {
        if (acquireSd) bus_.acquire(BusMode::kSpiSd);
        platform::DirIterator dir;
        if (fs.exists(dirPath) && dir.open(fs, dirPath)) {
            uint8_t delCnt = 0;
            char fname[72]{};
            bool isDir = false;
            uint32_t fsize = 0u;
            while (delCnt < 24u && dir.next(fname, sizeof(fname), isDir, fsize)) {
                platform::wdtFeed();
                if (isDir || !services::PathUtil::hasExtIgnoreCase(fname, ".txt.del")) continue;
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
                if (!first) jw.ch(',');
                jw.ch('{');
                jw.kvStr(PSTR("name"), fname, false);
                jw.kvStr(PSTR("path"), fullPath);
                jw.kvU32(PSTR("size"), fsize);
                jw.kvBool(PSTR("sd"), acquireSd);
                jw.kvBool(PSTR("active"), false);
                jw.kvBool(PSTR("deleted"), true);
                jw.kvU32(PSTR("resumeOffset"), resumeOff);
                jw.kvU32(PSTR("progressPct"), calcProgressPct(resumeOff, fsize));
                jw.kvU32(PSTR("bookmarkCount"), bmkCnt);
                jw.ch('}');
                first = false;
                ++delCnt;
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

    jw.ch(']');
    jw.end();
}

void WebTransferService::routeFonts() {
    if (!authorized()) return;
    ChunkedJsonWriter jw;
    jw.begin();
    jw.ch('[');
    jw.ch('{');
    jw.kvStr(PSTR("name"), "builtin", false);
    jw.kvStr(PSTR("path"), "");
    jw.kvU32(PSTR("size"), gfx::BuiltinFusionFont::storageBytes());
    jw.kvBool(PSTR("builtin"), true);
    jw.kvU32(PSTR("pixelSize"), gfx::BuiltinFusionFont::kPixelSize);
    jw.kvU32(PSTR("glyphCount"), gfx::BuiltinFusionFont::glyphCount());
    jw.ch('}');

    char seenFonts[12][48]{};
    uint8_t seenCount = 0;
    auto emitFontDir = [&](fs::FS& fs, bool acquireSd) {
        if (acquireSd) bus_.acquire(BusMode::kSpiSd);
        platform::DirIterator dir;
        if (fs.exists("/fonts") && dir.open(fs, "/fonts")) {
            char name[64]{};
            bool isDir = false;
            uint32_t fsize = 0u;
            while (dir.next(name, sizeof(name), isDir, fsize)) {
                if (isDir) continue;
                const size_t nameLen = std::strlen(name);
                if (!services::PathUtil::hasExtIgnoreCase(name, ".rfnt") ||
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
                jw.ch(',');
                jw.ch('{');
                jw.kvStr(PSTR("name"), name, false);
                jw.kvStr(PSTR("path"), full);
                jw.kvU32(PSTR("size"), fsize);
                jw.kvBool(PSTR("sd"), acquireSd);
                jw.kvU32(PSTR("pixelSize"), pxSize);
                jw.kvU32(PSTR("glyphCount"), gCount);
                jw.ch('}');
            }
        }
        if (acquireSd) bus_.release();
    };
    if (storage_.isSdReady()) emitFontDir(storage_.sdFs(), true);
    if (storage_.isLittleFsReady()) emitFontDir(storage_.internalFs(), false);
    jw.ch(']');
    jw.end();
}

void WebTransferService::routeSelectFont() {
    if (!authorized()) return;
    if (!g_server.hasArg("path")) {
        sendTextP(400, PSTR("missing path"));
        return;
    }
    const String p = g_server.arg("path");
    if (p.length() == 0) {
        auto next = cfg_;
        next.activeFontPath[0] = '\0';
        commitConfig(next, true);
        return;
    }
    if (!services::PathUtil::isSafeAbsolutePath(p.c_str(), 96u, false) ||
        services::PathUtil::isProtectedPath(p.c_str()) ||
        p.length() != std::strlen(p.c_str()) ||
        !services::PathUtil::hasExtIgnoreCase(p.c_str(), ".rfnt")) {
        sendTextP(400, PSTR("invalid font path"));
        return;
    }
    if (p.length() >= sizeof(cfg_.activeFontPath)) {
        sendTextP(400, PSTR("font path too long"));
        return;
    }
    bool exists = false;
    if (storage_.isSdReady()) {
        bus_.acquire(BusMode::kSpiSd);
        exists = storage_.sdFs().exists(p.c_str());
        bus_.release();
    }
    if (!exists && !(storage_.isLittleFsReady() && storage_.internalFs().exists(p.c_str()))) {
        sendTextP(404, PSTR("font not found"));
        return;
    }
    auto next = cfg_;
    std::snprintf(next.activeFontPath, sizeof(next.activeFontPath), "%s", p.c_str());
    commitConfig(next, true);
}

void WebTransferService::routeDeleteBook() {
    if (!authorized()) return;
    bool isSd = false;
    char path[96];
    if (!parseStorageAndPath(isSd, path, sizeof(path), ".txt", false)) return;
    const bool ok = library_.deleteBookByPath(path, isSd);
    if (ok) storage_.invalidateLittleFsSpace();
    sendTextP(ok ? 200 : 500, ok ? PSTR("ok") : PSTR("fail"));
}

void WebTransferService::routeRestoreBook() {
    if (!authorized()) return;
    bool isSd = false;
    char path[96];
    if (!parseStorageAndPath(isSd, path, sizeof(path), ".txt.del", false)) return;
    const bool ok = library_.restoreBookByPath(path, isSd);
    sendTextP(ok ? 200 : 500, ok ? PSTR("ok") : PSTR("restore failed"));
}

void WebTransferService::routeWeather() {
    if (!authorized()) return;
    if (!weather_ || !weatherStore_ || !storage_.isLittleFsReady()) {
        sendTextP(503, PSTR("weather store unavailable"));
        return;
    }
    const String city = g_server.arg("city");
    const String cond = g_server.arg("cond");
    const String tempStr = g_server.arg("temp");
    const String condCodeArg = g_server.arg("condCode");
    uint8_t condCode = 0u;
    if (condCodeArg.length()) {
        long cc = 0;
        if (parseBoundedInt(condCodeArg.c_str(), condCodeArg.length(), 0,
                            static_cast<long>(services::WeatherCondCode::kCount) - 1, cc)) {
            condCode = static_cast<uint8_t>(cc);
        }
    }
    if ((!cond.length() && condCode == 0u) || !tempStr.length() ||
        city.length() >= sizeof(weather_->city) ||
        cond.length() >= sizeof(weather_->condition)) {
        sendTextP(400, PSTR("invalid weather"));
        return;
    }
    services::WeatherSnapshot next{};
    if (!services::WeatherStore::parseTenths(tempStr.c_str(), next.tempTenths)) {
        sendTextP(400, PSTR("invalid temp"));
        return;
    }
    const String minArg = g_server.arg("min");
    if (minArg.length() && !services::WeatherStore::parseTenths(minArg.c_str(), next.minTenths)) {
        sendTextP(400, PSTR("invalid min"));
        return;
    }
    const String maxArg = g_server.arg("max");
    if (maxArg.length() && !services::WeatherStore::parseTenths(maxArg.c_str(), next.maxTenths)) {
        sendTextP(400, PSTR("invalid max"));
        return;
    }
    next.humidityPct = 0xFFu;
    const String humiArg = g_server.arg("humi");
    if (humiArg.length()) {
        long h = 0;
        if (!parseBoundedInt(humiArg.c_str(), humiArg.length(), 0, 100, h)) {
            sendTextP(400, PSTR("invalid humi"));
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

    // Parse "label|cond|low|high[|labelSlot|condCode]" in-place with zero substring allocations.
    for (int i = 0; i < 3; ++i) {
        char fKey[3] = {'f', static_cast<char>('0' + i), '\0'};
        const String row = g_server.arg(fKey);
        if (!row.length()) continue;
        const char* s = row.c_str();
        const char* p1 = std::strchr(s, '|');
        const char* p2 = p1 ? std::strchr(p1 + 1, '|') : nullptr;
        const char* p3 = p2 ? std::strchr(p2 + 1, '|') : nullptr;
        if (!p1 || p1 == s || !p2 || p2 == p1 + 1 || !p3 || p3 == p2 + 1) continue;
        const char* p4 = std::strchr(p3 + 1, '|');
        const char* p5 = p4 ? std::strchr(p4 + 1, '|') : nullptr;

        long lo = 0, hi = 0;
        const size_t hiLen = p4 ? static_cast<size_t>(p4 - (p3 + 1)) : std::strlen(p3 + 1);
        if (!parseBoundedInt(p2 + 1, static_cast<size_t>(p3 - (p2 + 1)), -60, 70, lo) ||
            !parseBoundedInt(p3 + 1, hiLen, -60, 70, hi)) {
            continue;
        }
        uint8_t slot = 0u;
        uint8_t dCode = 0u;
        if (p4 && p5) {
            long sl = 0, dc = 0;
            if (parseBoundedInt(p4 + 1, static_cast<size_t>(p5 - (p4 + 1)), 0,
                                static_cast<long>(services::WeatherDaySlot::kCount) - 1, sl)) {
                slot = static_cast<uint8_t>(sl);
            }
            if (parseBoundedInt(p5 + 1, std::strlen(p5 + 1), 0,
                                static_cast<long>(services::WeatherCondCode::kCount) - 1, dc)) {
                dCode = static_cast<uint8_t>(dc);
            }
        }
        const uint8_t dstIdx = next.forecastCount++;
        auto& dst = next.days[dstIdx];
        const size_t lblLen = static_cast<size_t>(p1 - s);
        const size_t cndLen = static_cast<size_t>(p2 - (p1 + 1));
        std::snprintf(dst.label, sizeof(dst.label), "%.*s",
                      static_cast<int>(lblLen < sizeof(dst.label) - 1 ? lblLen : sizeof(dst.label) - 1), s);
        std::snprintf(dst.cond, sizeof(dst.cond), "%.*s",
                      static_cast<int>(cndLen < sizeof(dst.cond) - 1 ? cndLen : sizeof(dst.cond) - 1), p1 + 1);
        dst.lowC = static_cast<int8_t>(lo);
        dst.highC = static_cast<int8_t>(hi);
        next.dayLabelSlots[dstIdx] = slot;
        next.dayCondCodes[dstIdx] = dCode;
    }
    if (!services::WeatherStore::save(*weatherStore_, next)) {
        sendTextP(500, PSTR("save failed"));
        return;
    }
    storage_.invalidateLittleFsSpace();
    *weather_ = next;
    weatherChanged_ = true;
    liveRefreshNeeded_ = true;
    sendTextP(200, PSTR("ok"));
}

void WebTransferService::routeConfig() {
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
        sendTextP(400, PSTR("invalid settings"));
        return;
    }
    if (!seen || std::strcmp(next.localeCode(), ui::localeCode(ui::langFromLocale(next.localeCode()))) != 0) {
        sendTextP(400, PSTR("invalid settings"));
        return;
    }
    commitConfig(next);
}

void WebTransferService::routeTime() {
    if (!authorized()) return;
    const String yearS = g_server.arg("year");
    const String monthS = g_server.arg("month");
    const String dayS = g_server.arg("day");
    const String hourS = g_server.arg("hour");
    const String minS = g_server.arg("minute");
    const String secS = g_server.arg("second");
    const char* fields[6] = {
        yearS.c_str(), monthS.c_str(), dayS.c_str(),
        hourS.c_str(), minS.c_str(), secS.length() ? secS.c_str() : "0",
    };
    telemetry::DateTime utc{};
    if (!telemetry::parseDateTime(fields, utc)) {
        sendTextP(400, PSTR("invalid UTC time"));
        return;
    }
    const bool rtcOk = syncUtc(utc);
    sendJsonP(200, rtcOk ? PSTR("{\"ok\":true,\"rtc\":true}") : PSTR("{\"ok\":true,\"rtc\":false}"));
}

void WebTransferService::routeConfigReset() {
    if (!authorized()) return;
    auto next = cfg_;
    services::ConfigStore::resetDefaults(next, true);
    commitConfig(next);
}

void WebTransferService::routeUploadDone() {
    if (!authorized()) return;
    const int st = uploadStatus_;
    uploadStatus_ = 400;
    sendTextP(st, st == 200 ? PSTR("ok") : (st == 409 ? PSTR("already exists") : PSTR("upload failed")));
}

void WebTransferService::routeFsList() {
    if (!authorized()) return;
    const String sdArg = g_server.arg("sd");
    bool isSd = storage_.isSdReady();
    if (sdArg.length()) {
        if (sdArg != "0" && sdArg != "1") {
            sendTextP(400, PSTR("invalid storage"));
            return;
        }
        isSd = (sdArg == "1");
    }
    if ((isSd && !storage_.isSdReady()) || (!isSd && !storage_.isLittleFsReady())) {
        sendTextP(503, PSTR("storage unavailable"));
        return;
    }
    const String dirArg = g_server.arg("dir");
    const char* dirPath = dirArg.length() ? dirArg.c_str() : "/";
    if (!services::PathUtil::isSafeAbsolutePath(dirPath, 96u, true) ||
        services::PathUtil::isProtectedPath(dirPath)) {
        sendTextP(400, PSTR("invalid directory"));
        return;
    }

    const auto sp = isSd ? storage_.sdSpace() : storage_.littleFsSpace();
    if (isSd) bus_.acquire(BusMode::kSpiSd);
    fs::FS& fs = isSd ? storage_.sdFs() : storage_.internalFs();
    if (std::strcmp(dirPath, "/") != 0 && !fs.exists(dirPath)) {
        if (isSd) bus_.release();
        sendTextP(404, PSTR("directory not found"));
        return;
    }

    ChunkedJsonWriter jw;
    jw.begin();
    jw.ch('{');
    jw.kvBool(PSTR("sd"), isSd, false);
    jw.kvStr(PSTR("dir"), dirPath);
    jw.kvU64(PSTR("totalBytes"), sp.totalBytes);
    jw.kvU64(PSTR("usedBytes"), sp.usedBytes);
    jw.keyP(PSTR("entries"));
    jw.ch('[');

    platform::DirIterator dir;
    bool first = true;
    uint16_t emitted = 0;
    char fname[72]{};
    bool isDir = false;
    uint32_t fsize = 0u;
    char fullPath[96];
    const bool atRoot = (std::strcmp(dirPath, "/") == 0);
    if (dir.open(fs, dirPath)) {
        while (emitted < 200u && dir.next(fname, sizeof(fname), isDir, fsize)) {
            platform::wdtFeed();
            const size_t fnameLen = std::strlen(fname);
            if (fnameLen == 0u || fname[0] == '.' ||
                (atRoot && services::PathUtil::isHiddenOrSystemDirName(fname)) ||
                services::PathUtil::equalsIgnoreCase(fname, "System Volume Information") ||
                services::PathUtil::equalsIgnoreCase(fname, "FOUND.000")) {
                continue;
            }
            if (atRoot) {
                if (fnameLen + 2 > sizeof(fullPath)) continue;
                std::snprintf(fullPath, sizeof(fullPath), "/%s", fname);
            } else {
                if (std::strlen(dirPath) + 1 + fnameLen + 1 > sizeof(fullPath)) continue;
                std::snprintf(fullPath, sizeof(fullPath), "%s/%s", dirPath, fname);
            }
            const bool isFont = !isDir && services::PathUtil::hasExtIgnoreCase(fname, ".rfnt");
            const bool isDeleted = !isDir && services::PathUtil::hasExtIgnoreCase(fname, ".txt.del");
            const bool isActive = !isDir && (library_.isActiveBook(fullPath, isSd) ||
                                             (isFont && isActiveFontPath(fullPath, isSd)));
            if (!first) jw.ch(',');
            jw.ch('{');
            jw.kvStr(PSTR("name"), fname, false);
            jw.kvStr(PSTR("path"), fullPath);
            jw.kvBool(PSTR("dir"), isDir);
            jw.kvU32(PSTR("size"), fsize);
            jw.kvBool(PSTR("active"), isActive);
            jw.kvBool(PSTR("font"), isFont);
            jw.kvBool(PSTR("deleted"), isDeleted);
            jw.ch('}');
            first = false;
            ++emitted;
        }
    }
    if (isSd) bus_.release();
    jw.rawP(PSTR("]}"));
    jw.end();
}

void WebTransferService::routeFsDownload() {
    if (!authorized()) return;
    bool isSd = false;
    char path[96];
    if (!parseStorageAndPath(isSd, path, sizeof(path))) return;

    if (isSd) bus_.acquire(BusMode::kSpiSd);
    fs::FS& fs = isSd ? storage_.sdFs() : storage_.internalFs();
    File f = fs.open(path, "r");
    const bool ok = static_cast<bool>(f) && !f.isDirectory();
    const size_t total = ok ? f.size() : 0u;
    if (!ok) {
        if (f) f.close();
        if (isSd) bus_.release();
        sendTextP(404, PSTR("file not found"));
        return;
    }
    if (isSd) bus_.release();

    char safeName[72];
    sanitizeHeaderFilename(services::PathUtil::baseName(path), safeName, sizeof(safeName));
    char disp[128];
    snprintf_P(disp, sizeof(disp), PSTR("attachment; filename=\"%s\""), safeName);
    g_server.sendHeader(F("Content-Disposition"), disp);
    g_server.setContentLength(total);
    g_server.send_P(200, kMimeOctetP, PSTR(""));

    WiFiClient client = g_server.client();
    uint8_t buf[512];
    size_t sent = 0;
    while (sent < total && client.connected()) {
        platform::wdtFeed();
        if (isSd) bus_.acquire(BusMode::kSpiSd);
        const size_t n = f.read(buf, sizeof(buf));
        if (isSd) bus_.release();
        if (n == 0) break;
        if (!writeAllToClient(client, buf, n)) break;
        sent += n;
        session_.activity(platform::millisNow());
        platform::yieldTask();
    }
    if (isSd) bus_.acquire(BusMode::kSpiSd);
    f.close();
    if (isSd) bus_.release();
}

void WebTransferService::routeFsPreview() {
    if (!authorized()) return;
    bool isSd = false;
    char path[96];
    if (!parseStorageAndPath(isSd, path, sizeof(path))) return;

    if (isSd) bus_.acquire(BusMode::kSpiSd);
    fs::FS& fs = isSd ? storage_.sdFs() : storage_.internalFs();
    File f = fs.open(path, "r");
    const bool ok = static_cast<bool>(f) && !f.isDirectory();
    const size_t total = ok ? f.size() : 0u;
    if (!ok) {
        if (f) f.close();
        if (isSd) bus_.release();
        sendTextP(404, PSTR("file not found"));
        return;
    }
    if (isSd) bus_.release();

    constexpr size_t kMaxPreview = 4096u;
    const size_t toRead = total < kMaxPreview ? total : kMaxPreview;
    char sizeHdr[24];
    std::snprintf(sizeHdr, sizeof(sizeHdr), "%u", static_cast<unsigned>(total));
    g_server.sendHeader(F("X-File-Size"), sizeHdr);
    g_server.sendHeader(F("X-Truncated"), total > kMaxPreview ? F("1") : F("0"));
    g_server.setContentLength(toRead);
    g_server.send_P(200, kMimeUtf8TextP, PSTR(""));

    WiFiClient client = g_server.client();
    uint8_t buf[512];
    size_t rem = toRead;
    while (rem > 0 && client.connected()) {
        platform::wdtFeed();
        const size_t chunk = rem < sizeof(buf) ? rem : sizeof(buf);
        if (isSd) bus_.acquire(BusMode::kSpiSd);
        const size_t n = f.read(buf, chunk);
        if (isSd) bus_.release();
        if (n == 0) break;
        if (!writeAllToClient(client, buf, n)) break;
        rem -= n;
        platform::yieldTask();
    }
    if (isSd) bus_.acquire(BusMode::kSpiSd);
    f.close();
    if (isSd) bus_.release();
}

void WebTransferService::routeFsMkdir() {
    if (!authorized()) return;
    bool isSd = false;
    char path[96];
    if (!parseStorageAndPath(isSd, path, sizeof(path))) return;

    if (isSd) bus_.acquire(BusMode::kSpiSd);
    fs::FS& fs = isSd ? storage_.sdFs() : storage_.internalFs();
    int status = 200;
    if (fs.exists(path)) {
        status = 409;
    } else if (!fs.mkdir(path)) {
        status = 500;
    }
    if (isSd) bus_.release();
    if (status == 200 && !isSd) storage_.invalidateLittleFsSpace();
    sendTextP(status, status == 200 ? PSTR("ok") : (status == 409 ? PSTR("already exists") : PSTR("mkdir failed")));
}

void WebTransferService::routeFsRename() {
    if (!authorized()) return;
    bool isSd = false;
    char from[96], to[96];
    if (!parseStorageAndPath(isSd, from, sizeof(from), nullptr, true, "from")) return;
    if (!copyValidatedArg("to", to, sizeof(to)) ||
        !services::PathUtil::isSafeAbsolutePath(to, 96u, false) ||
        services::PathUtil::isProtectedPath(to)) {
        sendTextP(400, PSTR("invalid path"));
        return;
    }
    if (library_.isActiveBook(from, isSd) || isActiveFontPath(from, isSd)) {
        sendTextP(409, PSTR("file in use"));
        return;
    }
    if (isSd) bus_.acquire(BusMode::kSpiSd);
    fs::FS& fs = isSd ? storage_.sdFs() : storage_.internalFs();
    int status = 200;
    if (!fs.exists(from)) {
        status = 404;
    } else if (fs.exists(to)) {
        status = 409;
    } else if (!fs.rename(from, to)) {
        status = 500;
    }
    if (isSd) bus_.release();
    if (status == 200 && services::PathUtil::hasExtIgnoreCase(from, ".txt")) {
        library_.removeIndexCache(from, isSd);
        storage_.invalidateLittleFsSpace();
    } else if (status == 200 && !isSd) {
        storage_.invalidateLittleFsSpace();
    }
    sendTextP(status, status == 200 ? PSTR("ok") :
              (status == 404 ? PSTR("not found") : (status == 409 ? PSTR("conflict") : PSTR("rename failed"))));
}

void WebTransferService::routeFsDelete() {
    if (!authorized()) return;
    bool isSd = false;
    char path[96];
    if (!parseStorageAndPath(isSd, path, sizeof(path))) return;
    const bool permanent = (g_server.arg("permanent") == "1");
    if (library_.isActiveBook(path, isSd) || isActiveFontPath(path, isSd)) {
        sendTextP(409, PSTR("file in use"));
        return;
    }
    if (!permanent && services::PathUtil::hasExtIgnoreCase(path, ".txt")) {
        const bool ok = library_.deleteBookByPath(path, isSd);
        if (ok) storage_.invalidateLittleFsSpace();
        sendTextP(ok ? 200 : 500, ok ? PSTR("ok") : PSTR("delete failed"));
        return;
    }

    if (isSd) bus_.acquire(BusMode::kSpiSd);
    fs::FS& fs = isSd ? storage_.sdFs() : storage_.internalFs();
    int status = 200;
    uint32_t removedSize = 0u;
    if (!fs.exists(path)) {
        status = 404;
    } else {
        File f = fs.open(path, "r");
        const bool isDir = f && f.isDirectory();
        if (f && !isDir) removedSize = static_cast<uint32_t>(f.size());
        if (f) f.close();
        if (isDir) {
            platform::DirIterator d;
            char dummy[8]{};
            bool dummyDir = false;
            uint32_t dummySz = 0u;
            const bool hasChild = d.open(fs, path) && d.next(dummy, sizeof(dummy), dummyDir, dummySz);
            d.close();
            if (hasChild) {
                status = 409;
            } else if (!fs.rmdir(path)) {
                status = 500;
            }
        } else if (!fs.remove(path)) {
            status = 500;
        }
    }
    if (isSd) bus_.release();
    if (status == 200) {
        if (isSd) {
            if (removedSize > 0u) storage_.adjustSdUsedBytes(-static_cast<int64_t>(removedSize));
        } else {
            storage_.invalidateLittleFsSpace();
        }
        if (services::PathUtil::hasExtIgnoreCase(path, ".txt")) {
            library_.removeIndexCache(path, isSd);
            storage_.invalidateLittleFsSpace();
        }
    }
    sendTextP(status, status == 200 ? PSTR("ok") :
              (status == 404 ? PSTR("not found") : (status == 409 ? PSTR("not empty") : PSTR("delete failed"))));
}

void WebTransferService::routeWifiScan() {
    if (!authorized()) return;
    if (isApMode()) {
        platform::wifiPrepareApScan();
    }
    const int n = WiFi.scanNetworks(false, false);

    struct ScannedAp {
        char ssid[33];
        int8_t rssi;
        bool enc;
    };
    constexpr int kMaxNets = 12;
    ScannedAp nets[kMaxNets]{};
    int count = 0;

    if (n > 0) {
        for (int i = 0; i < n; ++i) {
            const String ssidStr = WiFi.SSID(i);
            const size_t slen = ssidStr.length();
            if (slen == 0 || slen >= sizeof(nets[0].ssid)) continue;
            const char* s = ssidStr.c_str();
            const int32_t rssiRaw = WiFi.RSSI(i);
            const int8_t rssi = static_cast<int8_t>(rssiRaw < -127 ? -127 : (rssiRaw > 0 ? 0 : rssiRaw));
            const bool enc = platform::wifiScanNetworkEncrypted(i);

            int dup = -1;
            for (int j = 0; j < count; ++j) {
                if (std::strcmp(nets[j].ssid, s) == 0) {
                    dup = j;
                    break;
                }
            }
            if (dup >= 0) {
                if (rssi > nets[dup].rssi) {
                    nets[dup].rssi = rssi;
                    nets[dup].enc = enc;
                }
            } else if (count < kMaxNets) {
                std::memcpy(nets[count].ssid, s, slen + 1);
                nets[count].rssi = rssi;
                nets[count].enc = enc;
                ++count;
            } else {
                int weakest = 0;
                for (int j = 1; j < count; ++j) {
                    if (nets[j].rssi < nets[weakest].rssi) weakest = j;
                }
                if (rssi > nets[weakest].rssi) {
                    std::memcpy(nets[weakest].ssid, s, slen + 1);
                    nets[weakest].rssi = rssi;
                    nets[weakest].enc = enc;
                }
            }
        }
        for (int i = 0; i < count; ++i) {
            for (int j = i + 1; j < count; ++j) {
                if (nets[j].rssi > nets[i].rssi) {
                    const ScannedAp tmp = nets[i];
                    nets[i] = nets[j];
                    nets[j] = tmp;
                }
            }
        }
    }
    WiFi.scanDelete();

    ChunkedJsonWriter jw;
    jw.begin();
    jw.ch('[');
    for (int i = 0; i < count; ++i) {
        if (i > 0) jw.ch(',');
        jw.ch('{');
        jw.kvStr(PSTR("ssid"), nets[i].ssid, false);
        jw.kvI32(PSTR("rssi"), nets[i].rssi);
        jw.kvBool(PSTR("enc"), nets[i].enc);
        jw.ch('}');
    }
    jw.ch(']');
    jw.end();
}

void WebTransferService::routeOtaDone() {
    if (!authorized()) return;
    const int st = otaStatus_;
    otaStatus_ = 400;
    if (st == 200) {
        otaError_[0] = '\0';
        sendJsonP(200, PSTR("{\"ok\":true,\"rebooting\":true}"));
        return;
    }
    char errCopy[sizeof(otaError_)];
    std::memcpy(errCopy, otaError_, sizeof(errCopy));
    otaError_[0] = '\0';
    char body[112];
    snprintf_P(body, sizeof(body), PSTR("{\"ok\":false,\"error\":\"%s\"}"),
               errCopy[0] ? errCopy : "ota failed");
    g_server.send(st, FPSTR(kMimeJsonP), body);
}

void WebTransferService::routeGetBookmarks() {
    if (!authorized()) return;
    bool isSd = false;
    char path[96];
    if (!parseStorageAndPath(isSd, path, sizeof(path), ".txt", false)) return;
    uint32_t fsize = 0u;
    if (!resolveBookFileSize(isSd, path, fsize)) {
        sendTextP(404, PSTR("book not found"));
        return;
    }
    reader::BookmarkStore bmk;
    const bool isAct = library_.isActiveBook(path, isSd);
    const reader::BookmarkStore* src = nullptr;
    if (isAct && activeBookmarks_) {
        src = activeBookmarks_;
    } else {
        loadBookmarksForBook(storage_.isLittleFsReady(), isSd, path, fsize, bmk);
        src = &bmk;
    }
    const uint32_t resumeOff = src->hasResume() ? src->resumeOffset() : 0u;

    ChunkedJsonWriter jw;
    jw.begin();
    jw.ch('{');
    jw.kvStr(PSTR("path"), path, false);
    jw.kvBool(PSTR("sd"), isSd);
    jw.kvU32(PSTR("size"), fsize);
    jw.kvU32(PSTR("resumeOffset"), resumeOff);
    jw.kvU32(PSTR("progressPct"), calcProgressPct(resumeOff, fsize));
    jw.keyP(PSTR("bookmarks"));
    jw.ch('[');
    for (uint8_t i = 0; i < src->count(); ++i) {
        const uint32_t off = src->offsetAt(i);
        if (i > 0) jw.ch(',');
        jw.ch('{');
        jw.kvU32(PSTR("offset"), off, false);
        jw.kvU32(PSTR("pct"), calcProgressPct(off, fsize));
        jw.ch('}');
    }
    jw.rawP(PSTR("]}"));
    jw.end();
}

void WebTransferService::routeDeleteBookmarks() {
    if (!authorized()) return;
    bool isSd = false;
    char path[96];
    if (!parseStorageAndPath(isSd, path, sizeof(path), ".txt", false)) return;
    if (!storage_.isLittleFsReady()) {
        sendTextP(503, PSTR("storage unavailable"));
        return;
    }
    uint32_t fsize = 0u;
    if (!resolveBookFileSize(isSd, path, fsize)) {
        sendTextP(404, PSTR("book not found"));
        return;
    }
    char bmkPath[32];
    FsBookLibrary::bookmarkStorePath(isSd, path, bmkPath, sizeof(bmkPath));
    LittleFsIndexStore store(bmkPath);
    reader::BookmarkStore bmk;
    const bool isAct = library_.isActiveBook(path, isSd);
    if (isAct && activeBookmarks_) {
        bmk = *activeBookmarks_;
    } else {
        bmk.load(store, fsize);
    }

    const String offArg = g_server.arg("offset");
    if (offArg.length()) {
        char* end = nullptr;
        const unsigned long off = std::strtoul(offArg.c_str(), &end, 10);
        if (end == offArg.c_str() || *end != '\0') {
            sendTextP(400, PSTR("invalid offset"));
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
        sendTextP(500, PSTR("save failed"));
        return;
    }
    storage_.invalidateLittleFsSpace();
    if (isAct && activeBookmarks_) {
        *activeBookmarks_ = bmk;
    }
    sendTextP(200, PSTR("ok"));
}

void WebTransferService::routeResetProgress() {
    if (!authorized()) return;
    bool isSd = false;
    char path[96];
    if (!parseStorageAndPath(isSd, path, sizeof(path), ".txt", false)) return;
    if (!storage_.isLittleFsReady()) {
        sendTextP(503, PSTR("storage unavailable"));
        return;
    }
    uint32_t fsize = 0u;
    if (!resolveBookFileSize(isSd, path, fsize)) {
        sendTextP(404, PSTR("book not found"));
        return;
    }
    char bmkPath[32];
    FsBookLibrary::bookmarkStorePath(isSd, path, bmkPath, sizeof(bmkPath));
    LittleFsIndexStore store(bmkPath);
    reader::BookmarkStore bmk;
    const bool isAct = library_.isActiveBook(path, isSd);
    if (isAct && activeBookmarks_) {
        bmk = *activeBookmarks_;
    } else {
        bmk.load(store, fsize);
    }
    bmk.setResume(0u);
    if (!bmk.save(store, fsize)) {
        sendTextP(500, PSTR("save failed"));
        return;
    }
    storage_.invalidateLittleFsSpace();
    if (isAct && activeBookmarks_) {
        *activeBookmarks_ = bmk;
    }
    sendTextP(200, PSTR("ok"));
}

void WebTransferService::routeScreen() {
    if (!authorized()) return;
    if (!canvas_) {
        sendTextP(503, PSTR("canvas unavailable"));
        return;
    }
    char wBuf[8], hBuf[8];
    std::snprintf(wBuf, sizeof(wBuf), "%u", static_cast<unsigned>(canvas_->width()));
    std::snprintf(hBuf, sizeof(hBuf), "%u", static_cast<unsigned>(canvas_->height()));
    g_server.sendHeader(F("X-Width"), wBuf);
    g_server.sendHeader(F("X-Height"), hBuf);
    g_server.sendHeader(F("X-Portrait"), canvas_->isPortrait() ? F("1") : F("0"));
    g_server.sendHeader(F("X-Inverted"), cfg_.invertDisplay ? F("1") : F("0"));
    g_server.setContentLength(canvas_->size());
    g_server.send_P(200, kMimeOctetP, PSTR(""));

    WiFiClient client = g_server.client();
    const uint8_t* ptr = canvas_->data();
    size_t rem = canvas_->size();
    while (rem > 0 && client.connected()) {
        const size_t chunk = rem < 512u ? rem : 512u;
        if (!writeAllToClient(client, ptr, chunk)) break;
        ptr += chunk;
        rem -= chunk;
    }
}

void WebTransferService::routeDeviceAction() {
    if (!authorized()) return;
    const String act = g_server.arg("action");
    if (act == F("full_refresh")) {
        pendingAction_ = DeviceAction::kFullRefresh;
        pendingActionAtMs_ = 0u;
    } else if (act == F("exit_transfer")) {
        pendingAction_ = DeviceAction::kExitTransfer;
        pendingActionAtMs_ = platform::millisNow() + 350u;
    } else if (act == F("sleep")) {
        pendingAction_ = DeviceAction::kSleep;
        pendingActionAtMs_ = platform::millisNow() + 350u;
    } else if (act == F("storage_clear")) {
        pendingAction_ = DeviceAction::kStorageClear;
        pendingActionAtMs_ = platform::millisNow() + 350u;
    } else if (act == F("reboot")) {
        pendingAction_ = DeviceAction::kReboot;
        pendingActionAtMs_ = platform::millisNow() + 350u;
    } else {
        sendJsonP(400, PSTR("{\"ok\":false,\"error\":\"invalid_action\"}"));
        return;
    }
    char body[64];
    snprintf_P(body, sizeof(body), PSTR("{\"ok\":true,\"action\":\"%s\"}"), act.c_str());
    g_server.send(200, FPSTR(kMimeJsonP), body);
}

void WebTransferService::routeGetSleepNote() {
    if (!authorized()) return;
    ChunkedJsonWriter jw;
    jw.begin();
    jw.ch('{');
    jw.kvStr(PSTR("title"), sleepNote_ ? sleepNote_->title : "", false);
    jw.kvStr(PSTR("body"), sleepNote_ ? sleepNote_->body : "");
    jw.kvStr(PSTR("qr"), sleepNote_ ? sleepNote_->qrPayload : "");
    jw.ch('}');
    jw.end();
}

void WebTransferService::routeSaveSleepNote() {
    if (!authorized()) return;
    if (!sleepNote_ || !sleepNoteStore_ || !storage_.isLittleFsReady()) {
        sendTextP(503, PSTR("note store unavailable"));
        return;
    }
    const String title = g_server.arg("title");
    const String body = g_server.arg("body");
    const String qr = g_server.arg("qr");
    if (title.length() >= sizeof(sleepNote_->title) ||
        body.length() >= sizeof(sleepNote_->body) ||
        qr.length() >= sizeof(sleepNote_->qrPayload)) {
        sendTextP(400, PSTR("note too long"));
        return;
    }
    services::SleepNote next{};
    std::snprintf(next.title, sizeof(next.title), "%s", title.c_str());
    std::snprintf(next.body, sizeof(next.body), "%s", body.c_str());
    std::snprintf(next.qrPayload, sizeof(next.qrPayload), "%s", qr.c_str());
    if (!services::SleepNoteStore::save(*sleepNoteStore_, next)) {
        sendTextP(500, PSTR("save failed"));
        return;
    }
    storage_.invalidateLittleFsSpace();
    *sleepNote_ = next;
    sendTextP(200, PSTR("ok"));
}

void WebTransferService::routeWallpaperDone() {
    if (!authorized()) return;
    const int st = wallStatus_;
    wallStatus_ = 400;
    sendTextP(st, st == 200 ? PSTR("ok") : PSTR("wallpaper upload failed"));
}

void WebTransferService::routeDeleteWallpaper() {
    if (!authorized()) return;
    if (!storage_.isLittleFsReady()) {
        sendTextP(503, PSTR("storage unavailable"));
        return;
    }
    auto& fs = storage_.internalFs();
    if (fs.exists("/config/sleep.bin")) {
        fs.remove("/config/sleep.bin");
        storage_.invalidateLittleFsSpace();
    }
    sendTextP(200, PSTR("ok"));
}

bool WebTransferService::isActiveFontPath(const char* path, bool isSd) const {
    if (!path || cfg_.activeFontPath[0] == '\0') return false;
    return isSd ? (strcasecmp(path, cfg_.activeFontPath) == 0)
                : (std::strcmp(path, cfg_.activeFontPath) == 0);
}

bool WebTransferService::authorized(bool respond, bool cacheable) {
    if (!isRunning() || !pin_[0] || !sessionToken_[0]) {
        if (respond) {
            g_server.sendHeader(F("Cache-Control"), F("no-store"));
            sendJsonP(401, PSTR("{\"error\":\"pin_required\"}"));
        }
        return false;
    }
    String tok = g_server.header(F("X-Reader-Token"));
    tok.trim();
    const bool tokenOk = constantTimeEquals(tok.c_str(), sessionToken_);
    const bool basicOk = !tokenOk && g_server.authenticate("admin", pin_);
    if (!tokenOk && !basicOk) {
        if (respond) {
            g_server.sendHeader(F("Cache-Control"), F("no-store"));
            sendJsonP(401, PSTR("{\"error\":\"pin_required\"}"));
        }
        return false;
    }
    if (g_server.method() != HTTP_GET) {
        String readerHdr = g_server.header(F("X-Reader"));
        readerHdr.trim();
        if (readerHdr != "1") {
            if (respond) sendTextP(403, PSTR("missing request header"));
            return false;
        }
    }
    session_.activity(platform::millisNow());
    if (respond && !cacheable) g_server.sendHeader(F("Cache-Control"), F("no-store"));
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
        if (!authorized(false)) {
            uploadStatus_ = 401;
            return;
        }
        const String sdArg = g_server.arg("sd");
        if (fromFileManager || sdArg.length()) {
            if (sdArg.length()) {
                if (sdArg != "0" && sdArg != "1") { uploadStatus_ = 400; return; }
                uploadToSd_ = (sdArg == "1");
            } else {
                uploadToSd_ = storage_.isSdReady();
            }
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
            const String dirArg = g_server.arg("dir");
            const char* dirPath = dirArg.length() ? dirArg.c_str() : "/";
            if (!services::PathUtil::isSafeAbsolutePath(dirPath, 96u, true) ||
                services::PathUtil::isProtectedPath(dirPath)) {
                uploadStatus_ = 400;
            } else if (std::strcmp(dirPath, "/") != 0 && !fs.exists(dirPath)) {
                uploadStatus_ = 404;
            } else {
                uploadStatus_ = upload_.prepareInDir(fs, dirPath, part.filename.c_str(), platform::randomU32());
            }
        } else {
            const bool isRfnt = services::PathUtil::hasExtIgnoreCase(part.filename.c_str(), ".rfnt");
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
        if (uploadStatus_ == 200) {
            if (uploadToSd_) {
                storage_.adjustSdUsedBytes(static_cast<int64_t>(part.totalSize));
            } else {
                storage_.invalidateLittleFsSpace();
            }
        }
    }
    if (uploadStatus_ >= 400 && upload_.pending()) {
        if (uploadFile_) uploadFile_.close();
        upload_.cancel(fs);
    }
    if (uploadToSd_) bus_.release();
}

void WebTransferService::cancelWallpaperUpload(bool resetStatus) {
    if (wallFile_) wallFile_.close();
    if (storage_.isLittleFsReady()) {
        auto& fs = storage_.internalFs();
        if (fs.exists("/config/sleep.bin.part")) {
            fs.remove("/config/sleep.bin.part");
        }
    }
    wallBytes_ = 0;
    if (resetStatus) wallStatus_ = 400;
}

void WebTransferService::handleWallpaperUpload() {
    auto& part = g_server.upload();
    if (part.status == UPLOAD_FILE_START) {
        cancelWallpaperUpload(true);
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
            cancelWallpaperUpload(true);
            return;
        }
        if (wallFile_.write(part.buf, part.currentSize) != part.currentSize) {
            wallStatus_ = 507;
            cancelWallpaperUpload(false);
            return;
        }
        wallBytes_ += part.currentSize;
    } else if (part.status == UPLOAD_FILE_END) {
        if (!wallFile_ || wallStatus_ != 0) {
            // Preserve 401/503/507 error status set during START or WRITE.
            cancelWallpaperUpload(wallStatus_ == 0);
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
            storage_.invalidateLittleFsSpace();
        } else {
            fs.remove("/config/sleep.bin.part");
            wallStatus_ = 500;
        }
    } else if (part.status == UPLOAD_FILE_ABORTED) {
        cancelWallpaperUpload(true);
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
            snprintf_P(otaError_, sizeof(otaError_), PSTR("unauthorized"));
            return;
        }
        if (!services::PathUtil::hasExtIgnoreCase(part.filename.c_str(), ".bin")) {
            otaStatus_ = 400;
            snprintf_P(otaError_, sizeof(otaError_), PSTR("expected .bin firmware"));
            return;
        }
        const uint32_t maxSpace = platform::otaMaxFirmwareBytes();
        if (maxSpace < 65536u || !platform::otaBegin(maxSpace)) {
            otaStatus_ = 507;
            snprintf_P(otaError_, sizeof(otaError_), PSTR("not enough flash space"));
            return;
        }
        otaActive_ = true;
        otaSawHeader_ = false;
        Serial.printf_P(PSTR("[OTA] Begin %s (max=%u)\n"), part.filename.c_str(),
                        static_cast<unsigned>(maxSpace));
    } else if (part.status == UPLOAD_FILE_WRITE) {
        if (!otaActive_) return;
        session_.activity(platform::millisNow());
        platform::wdtFeed();
        if (!otaSawHeader_ && part.currentSize > 0) {
            otaSawHeader_ = true;
            if (!platform::otaValidateHeader(part.buf, part.currentSize)) {
                cancelOta();
                otaStatus_ = 400;
                snprintf_P(otaError_, sizeof(otaError_), PSTR("invalid firmware image magic"));
                return;
            }
        }
        if (platform::otaWrite(part.buf, part.currentSize) != part.currentSize) {
            cancelOta();
            otaStatus_ = 500;
            snprintf_P(otaError_, sizeof(otaError_), PSTR("flash write failed"));
        }
    } else if (part.status == UPLOAD_FILE_END) {
        if (!otaActive_) return;
        otaActive_ = false;
        if (!otaSawHeader_ || part.totalSize < 65536u) {
            platform::otaEnd(false);
            otaStatus_ = 400;
            snprintf_P(otaError_, sizeof(otaError_), PSTR("firmware file too small"));
            return;
        }
        if (platform::otaEnd(true)) {
            otaStatus_ = 200;
            otaError_[0] = '\0';
            otaRebootAtMs_ = platform::millisNow() + 800u;
            Serial.printf_P(PSTR("[OTA] Verified %u bytes, reboot scheduled\n"),
                            static_cast<unsigned>(part.totalSize));
        } else {
            otaStatus_ = 500;
            snprintf_P(otaError_, sizeof(otaError_), PSTR("verify failed (%u)"),
                       static_cast<unsigned>(platform::otaErrorCode()));
        }
    } else if (part.status == UPLOAD_FILE_ABORTED) {
        cancelOta();
        otaStatus_ = 499;
        snprintf_P(otaError_, sizeof(otaError_), PSTR("upload aborted"));
    }
}

void WebTransferService::commitConfig(const services::ReaderConfig& next, bool font) {
    if (!storage_.isLittleFsReady() || !services::ConfigStore::save(cfgStore_, next)) {
        sendTextP(500, PSTR("not persisted"));
        return;
    }
    storage_.invalidateLittleFsSpace();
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
    sendTextP(200, PSTR("ok"));
}

}  // namespace drivers
#endif

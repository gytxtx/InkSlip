#include "net/transfer_server.h"

#include <Arduino.h>
#include <DNSServer.h>

#include <cstdio>
#include <cstring>
#include <new>

#if defined(FIRMWARE_TARGET_ESP8266)
#include <ESP8266WebServer.h>
#include <coredecls.h>
#include <lwip/apps/sntp.h>
using HttpServer = ESP8266WebServer;
#else
#include <WebServer.h>
#include <esp_sntp.h>
using HttpServer = WebServer;
#endif

#include "api_codecs.h"
#include "api_contract_generated.h"
#include "app_runtime.h"
#include "auth_service.h"
#include "boards/board_select.h"
#include "captive_portal_policy.h"
#include "chunked_json_writer.h"
#include "config_store.h"
#include "file_browser.h"
#include "book_repository.h"
#include "fhs_paths.h"
#include "json_extract.h"
#include "i18n_generated.h"
#include "net/web_ui_html.h"
#include "net/wifi_manager.h"
#include "platform/platform_hal.h"
#include "request_policy.h"
#include "resource_package.h"
#include "wifi_history.h"

namespace net {

namespace {

#if defined(FIRMWARE_TARGET_ESP8266)
// The core dispatches this callback on the loop. It never borrows a TransferServer.
uint32_t sntpGeneration = 0;
#endif

constexpr size_t kMaxAuthBodyBytes = 64u;
using JsonWriter = services::ChunkedJsonWriter<128>;

// Copies a PROGMEM string (api:: paths / error codes / model keys) into a small stack buffer.
class Pgm {
public:
    static constexpr size_t kCap = 32u;
    template <size_t N>
    explicit Pgm(const char (&p)[N]) {
        static_assert(N <= kCap, "PROGMEM string too long for Pgm buffer");
        INKSLIP_PGM_STRNCPY(buf_, p, N);
        buf_[N - 1u] = '\0';
    }
    const char* c_str() const { return buf_; }

private:
    char buf_[kCap];
};
#define PGM_C(x) (::net::Pgm(x).c_str())

uint32_t randomForAuth(void*) { return platform::randomU32(); }

// Surfaces a failed start / SoftAP fallback: toast and leave TransferMode via the command queue.
void reportFailure(runtime::AppRuntime& rt, uint32_t nowMs) {
    using namespace services::i18n;
    rt.compositor().showToast(tr(langFromConfig(rt.config().locale), StrId::kTransferStartFailed),
                              nowMs, 3000u);
    rt.commands().push(core::Command::simple(core::CommandType::kExitTransfer));
}

class TransferServer {
public:
    explicit TransferServer(runtime::AppRuntime& rt) : rt_(rt), server_(80) {}

    bool begin(uint32_t nowMs) {
        auth_.begin(randomForAuth, nullptr, nowMs);

        loadWifiHistory();
        const services::Config& cfg = rt_.config();
        const bool trySta = services::shouldStartWifiSta(cfg.wifiAutoConnectEnabled, cfg.wifiSsid);
        wifi_.start(trySta ? cfg.wifiSsid : "", trySta ? cfg.wifiPassword : "", nowMs);
        if (wifi_.mode() == WifiManager::Mode::kOff) return false;

        const char* keys[] = {api::kHeaderCsrf, api::kHeaderAuthToken};
        server_.collectHeaders(keys, 2u);
        server_.on(PGM_C(api::kPathAuth), HTTP_POST, []() { self().handleAuth(); });
        server_.on(PGM_C(api::kPathSystemInfo), HTTP_GET, []() { self().handleSystemInfo(); });
        server_.on(PGM_C(api::kPathSystemTime), HTTP_POST, []() { self().handleSystemTime(); });
        server_.on(PGM_C(api::kPathSystemScreen), HTTP_GET, []() { self().handleSystemScreen(); });
        server_.on(PGM_C(api::kPathConfigGet), HTTP_GET, []() { self().handleConfigGet(); });
        server_.on(PGM_C(api::kPathConfigPatch), HTTP_PATCH, []() { self().handleConfigPatch(); });
        server_.on(PGM_C(api::kPathConfigReset), HTTP_POST, []() { self().handleConfigReset(); });
        server_.on(PGM_C(api::kPathFsList), HTTP_GET, []() { self().handleFsList(); });
        server_.on(PGM_C(api::kPathFsDownload), HTTP_GET, []() { self().handleFsDownload(); });
        server_.on(PGM_C(api::kPathFsUpload), HTTP_POST, []() { self().handleFsUploadRequest(); },
                   []() { self().handleFsUploadChunk(); });
        server_.on(PGM_C(api::kPathFsMkdir), HTTP_POST, []() { self().handleFsMkdir(); });
        server_.on(PGM_C(api::kPathFsMove), HTTP_POST, []() { self().handleFsMove(); });
        server_.on(PGM_C(api::kPathFsDelete), HTTP_DELETE, []() { self().handleFsDelete(); });
        server_.on(PGM_C(api::kPathBookStateGet), HTTP_GET, []() { self().handleBookStateGet(); });
        server_.on(PGM_C(api::kPathBookStateDelete), HTTP_DELETE, []() { self().handleBookStateDelete(); });
        server_.on(PGM_C(api::kPathFontsList), HTTP_GET, []() { self().handleFontsList(); });
        server_.on(PGM_C(api::kPathFontsSetActive), HTTP_PUT, []() { self().handleFontsSetActive(); });
        server_.on(PGM_C(api::kPathFontsInstallSystem), HTTP_POST, []() { self().handleFontsInstallSystem(); });
        server_.on(PGM_C(api::kPathWallpaperPut), HTTP_PUT, []() { self().handleWallpaperRequest(); },
                   []() { self().handleWallpaperChunk(); });
        server_.on(PGM_C(api::kPathWallpaperDelete), HTTP_DELETE, []() { self().handleWallpaperDelete(); });
        server_.on(PGM_C(api::kPathWifiScan), HTTP_GET, []() { self().handleWifiScan(); });
        server_.on(PGM_C(api::kPathWifiNetworks), HTTP_GET, []() { self().handleWifiNetworks(); });
        server_.on(PGM_C(api::kPathWifiNetworks), HTTP_DELETE, []() { self().handleWifiForget(); });
        server_.on(PGM_C(api::kPathWifiSetActive), HTTP_PUT, []() { self().handleWifiSetActive(); });
        server_.on(PGM_C(api::kPathOtaUpload), HTTP_POST, []() { self().handleOtaRequest(); },
                   []() { self().handleOtaChunk(); });
        server_.on(PGM_C(api::kPathWeatherPut), HTTP_PUT, []() { self().handleWeatherPut(); });
        server_.on(PGM_C(api::kPathMemoGet), HTTP_GET, []() { self().handleMemoGet(); });
        server_.on(PGM_C(api::kPathMemoPut), HTTP_PUT, []() { self().handleMemoPut(); });
        server_.on(PGM_C(api::kPathSystemCacheClear), HTTP_POST, []() { self().handleCacheClear(); });
        server_.on(PGM_C(api::kPathSystemAction), HTTP_POST, []() { self().handleSystemAction(); });
        server_.on("/", HTTP_GET, []() { self().handleRoot(); });
        server_.onNotFound([]() { self().handleNotFound(); });
        server_.begin();
        publishPending_ = true;
        return true;
    }

    void tick(uint32_t nowMs) {
        const bool modeChanged = wifi_.tick(nowMs);
        if (modeChanged) publishPending_ = true;
        if (wifi_.mode() == WifiManager::Mode::kOff) {
            // SoftAP fallback failed after a STA timeout: nothing left to serve.
            stopCaptiveDns();
            if (!failureReported_) {
                failureReported_ = true;
                reportFailure(rt_, nowMs);
            }
            return;
        }
        tickCaptiveDns();
        publishWorkspace();
        server_.handleClient();
        pollTimeSync(nowMs);
    }

    void shutdown() {
        stopTimeSync();
        stopCaptiveDns();
        server_.stop();
        wifi_.stop();
        auth_.end();
        if (uploadWriter_) {
            uploadWriter_->abort();
            uploadWriter_ = nullptr;
        }
        uploadAuthorized_ = false;
        uploadFailed_ = false;
        uploadPath_[0] = '\0';
        if (wallpaperWriter_) {
            wallpaperWriter_->abort();
            wallpaperWriter_ = nullptr;
        }
        wallpaperBytes_ = 0u;
        wallpaperFailed_ = false;
        otaAuthorized_ = false;
        otaFailed_ = false;
        otaFinished_ = false;
        otaBytes_ = 0u;
        platform::otaAbort();
        if (runtime::TransferWorkspace* ws = rt_.arena().transfer()) {
            ws->active = false;
            std::memset(ws->pairingPin, 0, sizeof(ws->pairingPin));
            std::memset(ws->apPass, 0, sizeof(ws->apPass));
        }
    }

    WifiManager::Mode wifiMode() const { return wifi_.mode(); }

    static TransferServer*& instance() {
        static TransferServer* p = nullptr;  // zero-initialized: .bss, 4 B
        return p;
    }

private:
    static TransferServer& self() { return *instance(); }

    // Mirrors session state into the TransferWorkspace shown by TransferScreen. The screen may
    // release/re-acquire the workspace (suspend/resume) or seed placeholders, so verify each tick.
    void publishWorkspace() {
        runtime::TransferWorkspace* ws = rt_.arena().transfer();
        if (!ws) {
            publishPending_ = true;
            return;
        }
        if (!publishPending_ && std::strcmp(ws->pairingPin, auth_.pin()) == 0) return;

        const bool ap = wifi_.mode() == WifiManager::Mode::kAp;
        const bool connecting = wifi_.mode() == WifiManager::Mode::kStaConnecting;
        std::snprintf(ws->pairingPin, sizeof(ws->pairingPin), "%s", auth_.pin());
        std::snprintf(ws->apSsid, sizeof(ws->apSsid), "%s", wifi_.apSsid());
        std::snprintf(ws->apPass, sizeof(ws->apPass), "%s", wifi_.apPass());
        std::snprintf(ws->staIp, sizeof(ws->staIp), "%s", ap ? "" : wifi_.ip());
        if (connecting || wifi_.ip()[0] == '\0') {
            ws->url[0] = '\0';
        } else {
            snprintf_P(ws->url, sizeof(ws->url), PSTR("http://%s"), wifi_.ip());
        }
        ws->isApMode = ap;
        ws->staConnecting = connecting;
        ws->active = true;
        publishPending_ = false;
        rt_.compositor().invalidate(rt_.compositor().contentRect());
    }

    // ---- response helpers ----

    void beginJson(uint16_t status) {
        server_.sendHeader(String(F("Cache-Control")), api::kHeaderCacheControl);
        server_.setContentLength(CONTENT_LENGTH_UNKNOWN);
        server_.send(status, String(F("application/json")), String());
    }

    static bool sink(void* ctx, const char* data, size_t len) {
        if (len > 0u) static_cast<HttpServer*>(ctx)->sendContent(data, len);
        return true;
    }

    void endJson(JsonWriter& w) {
        w.finish();
        server_.sendContent("");  // terminate chunked body
    }

    template <size_t N>
    void sendError(const char (&code)[N], uint16_t status, uint32_t retryAfterMs = 0u) {
        beginJson(status);
        JsonWriter w;
        w.begin(sink, &server_);
        w.objectStart();
        w.key(PGM_C(api::kModelErrorBodyError));
        w.str(Pgm(code).c_str());
        if (retryAfterMs != 0u) {
            w.key(PGM_C(api::kModelErrorBodyRetryAfterMs));
            w.u32(retryAfterMs);
        }
        w.objectEnd();
        endJson(w);
    }

    // Applies CSRF / token policy; sends the error response and returns false on rejection.
    bool authorize(services::AuthLevel level, bool csrfRequired) {
        String csrf = server_.header(api::kHeaderCsrf);
        String token = server_.header(api::kHeaderAuthToken);
        services::RequestView view;
        view.csrfHeader = csrf.length() ? csrf.c_str() : nullptr;
        view.tokenHeader = token.length() ? token.c_str() : nullptr;
        switch (services::checkRequest(view, level, csrfRequired, auth_)) {
            case services::PolicyError::kOk:
                return true;
            case services::PolicyError::kMissingCsrf:
                sendError(api::kErrMissingCsrf, api::kErrMissingCsrfStatus);
                return false;
            default:
                sendError(api::kErrUnauthorized, api::kErrUnauthorizedStatus);
                return false;
        }
    }

    // ---- captive portal ----

    void tickCaptiveDns() {
        if (wifi_.mode() != WifiManager::Mode::kAp) {
            stopCaptiveDns();
            return;
        }
        if (!dnsStarted_) {
            if (dnsAttempted_) return;
            dnsAttempted_ = true;
            unsigned a = 0u, b = 0u, c = 0u, d = 0u;
            char extra = '\0';
            if (std::sscanf(wifi_.ip(), "%u.%u.%u.%u%c", &a, &b, &c, &d, &extra) != 4 ||
                a > 255u || b > 255u || c > 255u || d > 255u) {
                return;
            }
            const IPAddress apIp(static_cast<uint8_t>(a), static_cast<uint8_t>(b),
                                 static_cast<uint8_t>(c), static_cast<uint8_t>(d));
            if (!dns_.start(53u, String(F("*")), apIp)) return;
            dnsStarted_ = true;
        }
        // Bound work per loop iteration; phone probes usually send A and AAAA together.
        for (uint8_t i = 0u; i < 4u; ++i) dns_.processNextRequest();
    }

    void stopCaptiveDns() {
        if (dnsStarted_) {
            dns_.stop();
            dnsStarted_ = false;
        }
        dnsAttempted_ = false;
    }

    void sendPortalRedirect() {
        char location[32];
        std::snprintf(location, sizeof(location), "http://%s/", wifi_.ip());
        server_.sendHeader(String(F("Cache-Control")), api::kHeaderCacheControl);
        server_.sendHeader(String(F("Location")), String(location));
        server_.send_P(302, PSTR("text/html; charset=utf-8"),
                       PSTR("<!doctype html><a href=\"/\">InkSlip</a>"));
    }

    bool isApMode() const { return wifi_.mode() == WifiManager::Mode::kAp; }

    bool redirectPortalHost(const char* path) {
        const String host = server_.hostHeader();
        if (!services::shouldRedirectPortalRequest(isApMode(), true, path, host.c_str(),
                                                   wifi_.ip())) {
            return false;
        }
        sendPortalRedirect();
        return true;
    }

    // ---- handlers ----

    void handleRoot() {
        if (redirectPortalHost("/")) return;
        server_.sendHeader(String(F("Cache-Control")), api::kHeaderCacheControl);
        server_.sendHeader(String(F("Content-Encoding")), String(F("gzip")));
        server_.send_P(200, PSTR("text/html; charset=utf-8"),
                       reinterpret_cast<const char*>(kWebUiHtmlGzip), kWebUiHtmlGzipLen);
    }

    void handleNotFound() {
        const String path = server_.uri();
        const bool getOrHead = server_.method() == HTTP_GET || server_.method() == HTTP_HEAD;
        if (services::shouldRedirectMissingPortalPath(isApMode(), getOrHead, path.c_str())) {
            sendPortalRedirect();
            return;
        }
        sendError(api::kErrNotFound, api::kErrNotFoundStatus);
    }

    void handleAuth() {
        if (!authorize(services::AuthLevel::kNone, true)) return;
        const uint32_t now = platform::millisNow();
        if (auth_.isLocked(now)) {
            sendError(api::kErrRateLimited, api::kErrRateLimitedStatus, auth_.retryAfterMs(now));
            return;
        }
        String body = server_.arg(String(F("plain")));
        char pin[8];
        if (body.length() == 0u || body.length() > kMaxAuthBodyBytes ||
            !services::jsonFindString(body.c_str(), PGM_C(api::kModelAuthRequestPin), pin, sizeof(pin))) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        char token[services::AuthService::kTokenBufBytes];
        switch (auth_.authenticate(pin, now, token)) {
            case services::AuthService::Result::kOk: {
                beginJson(200);
                JsonWriter w;
                w.begin(sink, &server_);
                w.objectStart();
                w.key(PGM_C(api::kModelAuthResponseToken));
                w.str(token);
                w.objectEnd();
                endJson(w);
                std::memset(token, 0, sizeof(token));
                break;
            }
            case services::AuthService::Result::kBadPin:
                sendError(api::kErrUnauthorized, api::kErrUnauthorizedStatus, auth_.retryAfterMs(now));
                break;
            case services::AuthService::Result::kLockedOut:
                sendError(api::kErrRateLimited, api::kErrRateLimitedStatus, auth_.retryAfterMs(now));
                break;
            default:
                sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
                break;
        }
    }

    void stopTimeSync() {
        if (!syncPending_) return;
#if defined(FIRMWARE_TARGET_ESP8266)
        sntp_stop();
#else
        esp_sntp_stop();
#endif
        syncPending_ = false;
    }

    void pollTimeSync(uint32_t nowMs) {
        const auto& cfg = rt_.config();
        if (!cfg.autoTimeSyncEnabled || wifi_.mode() != WifiManager::Mode::kSta) {
            stopTimeSync();
            return;
        }
        if (!syncAttempted_) {
            syncAttempted_ = true;
            syncPending_ = true;
            syncStart_ = nowMs;
#if defined(FIRMWARE_TARGET_ESP8266)
            syncGeneration_ = sntpGeneration;
            settimeofday_cb([](bool fromSntp) { if (fromSntp) ++sntpGeneration; });
#else
            sntp_set_sync_status(SNTP_SYNC_STATUS_RESET);
#endif
            // Both server strings outlive this transfer, including any pending DNS resolution.
            configTime(0, 0, cfg.ntpServer[0] ? cfg.ntpServer : "pool.ntp.org");
            return;
        }
        if (!syncPending_) return;
#if defined(FIRMWARE_TARGET_ESP8266)
        const bool ready = syncGeneration_ != sntpGeneration;
#else
        const bool ready = sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED;
#endif
        if (!ready && nowMs - syncStart_ < 20000u) return;
        stopTimeSync();
        uint32_t utc;
        const bool ok = ready && services::runtimeUtcSeconds(time(nullptr), utc) && rt_.syncUtcSeconds(utc);
        using namespace services::i18n;
        rt_.compositor().showToast(tr(langFromConfig(cfg.locale),
                                      ok ? StrId::kSettingsSynced : StrId::kSettingsSyncFailed),
                                   nowMs, 2200u);
    }

    void handleSystemTime() {
        if (!authorize(services::AuthLevel::kToken, true)) return;
        String body = server_.arg(String(F("plain")));
        uint32_t parsed;
        if (body.length() > 64u || !services::parseSystemTimeJson(body.c_str(), parsed)) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        syncAttempted_ = true;
        stopTimeSync();
        if (!rt_.syncUtcSeconds(parsed)) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        rt_.mutableState().timeValid = true;
        rt_.mutableState().utcSeconds = parsed;
        sendOk();
    }

    void handleSystemScreen() {
        if (!authorize(services::AuthLevel::kToken, false)) return;
        const uint8_t* data = nullptr;
        size_t bytes = 0u;
        uint16_t width = 0u, height = 0u;
        if (!rt_.screenSnapshot(data, bytes, width, height) || !data || bytes == 0u) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        char header[32];
        const int headerLen = std::snprintf(header, sizeof(header), "P4\n%u %u\n",
                                            static_cast<unsigned>(width), static_cast<unsigned>(height));
        if (headerLen <= 0 || static_cast<size_t>(headerLen) >= sizeof(header)) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        server_.sendHeader(String(F("Cache-Control")), api::kHeaderCacheControl);
        server_.setContentLength(static_cast<size_t>(headerLen) + bytes);
        server_.send(200, String(F("image/x-portable-bitmap")), String());
        server_.sendContent(header, static_cast<size_t>(headerLen));
        server_.sendContent(reinterpret_cast<const char*>(data), bytes);
    }

    void handleConfigGet() {
        if (!authorize(services::AuthLevel::kToken, false)) return;
        beginJson(200);
        JsonWriter w;
        w.begin(sink, &server_);
        if (!services::writePublicConfigJson(rt_.config(), w)) {
            endJson(w);
            return;
        }
        endJson(w);
    }

    void handleConfigPatch() {
        if (!authorize(services::AuthLevel::kToken, true)) return;
        String body = server_.arg(String(F("plain")));
        if (body.length() == 0u || body.length() > 512u) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        services::Config scratch = rt_.config();
        if (!services::applyConfigPatchJson(body.c_str(), scratch)) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        const bool wifiChanged =
            std::strcmp(rt_.config().wifiSsid, scratch.wifiSsid) != 0 ||
            std::strcmp(rt_.config().wifiPassword, scratch.wifiPassword) != 0;
        if (wifiChanged) {
            const bool historyChanged =
                history_.syncWithConfig(scratch.wifiSsid, scratch.wifiPassword);
            if ((historyChanged || !historyPersisted_) && !saveWifiHistory()) {
                (void)reloadWifiHistory();
                sendError(api::kErrInternal, api::kErrInternalStatus);
                return;
            }
        }
        if (!rt_.commands().push(core::Command::simple(core::CommandType::kSaveConfig))) {
            if (wifiChanged) {
                (void)history_.syncWithConfig(rt_.config().wifiSsid, rt_.config().wifiPassword);
                (void)saveWifiHistory();
            }
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        rt_.config() = scratch;
        sendOk();
    }

    void handleConfigReset() {
        if (!authorize(services::AuthLevel::kToken, true)) return;
        services::Config scratch = rt_.config();
        services::ConfigStore::resetDefaults(scratch, true);
        const bool wifiChanged =
            std::strcmp(rt_.config().wifiSsid, scratch.wifiSsid) != 0 ||
            std::strcmp(rt_.config().wifiPassword, scratch.wifiPassword) != 0;
        if (wifiChanged) {
            const bool historyChanged =
                history_.syncWithConfig(scratch.wifiSsid, scratch.wifiPassword);
            if ((historyChanged || !historyPersisted_) && !saveWifiHistory()) {
                (void)reloadWifiHistory();
                sendError(api::kErrInternal, api::kErrInternalStatus);
                return;
            }
        }
        if (!rt_.commands().push(core::Command::simple(core::CommandType::kSaveConfig))) {
            if (wifiChanged) {
                (void)history_.syncWithConfig(rt_.config().wifiSsid, rt_.config().wifiPassword);
                (void)saveWifiHistory();
            }
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        rt_.config() = scratch;
        sendOk();
    }

    void sendOk() {
        beginJson(200);
        JsonWriter w;
        w.begin(sink, &server_);
        w.objectStart();
        w.key(PGM_C(api::kModelOkResponseOk));
        w.boolean(true);
        w.objectEnd();
        endJson(w);
    }

    bool normalizeUserPathArg(const char* name, char* out, size_t cap, bool allowRoot) {
        if (!server_.hasArg(name)) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return false;
        }
        const String raw = server_.arg(name);
        if (!vfs::normalizePath(raw.c_str(), out, cap) ||
            (!allowRoot && !vfs::isUserVisiblePath(out)) ||
            (allowRoot && std::strcmp(out, "/") != 0 && !vfs::isUserVisiblePath(out))) {
            sendError(api::kErrForbiddenPath, api::kErrForbiddenPathStatus);
            return false;
        }
        return true;
    }

    void handleFsList() {
        if (!authorize(services::AuthLevel::kToken, false)) return;
        char path[vfs::MountTable::kMaxPathLen];
        if (!normalizeUserPathArg("path", path, sizeof(path), true)) return;
        runtime::TransferWorkspace* ws = rt_.arena().transfer();
        if (!ws || !rt_.vfs()) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        if (std::strcmp(path, "/") != 0) {
            const core::VfsStat st = rt_.vfs()->stat(path);
            if (!st.exists || !st.isDir) {
                sendError(api::kErrNotFound, api::kErrNotFoundStatus);
                return;
            }
        }
        vfs::FileBrowser browser(*rt_.vfs(), rt_.sdStorage());
        const size_t count = browser.list(path, ws->fileEntries, runtime::TransferWorkspace::kMaxFileEntries,
                                          nullptr, rt_.config().showSystemFilesEnabled);
        beginJson(200);
        JsonWriter w;
        w.begin(sink, &server_);
        w.objectStart();
        w.key(PGM_C(api::kModelFsListResponsePath));
        w.str(path);
        w.key(PGM_C(api::kModelFsListResponseEntries));
        w.arrayStart();
        for (size_t i = 0; i < count; ++i) {
            const core::VfsDirEntry& entry = ws->fileEntries[i];
            w.objectStart();
            w.key(PGM_C(api::kModelFsEntryName));
            w.str(entry.name);
            w.key(PGM_C(api::kModelFsEntrySize));
            w.u32(entry.size);
            w.key(PGM_C(api::kModelFsEntryIsDir));
            w.boolean(entry.isDir);
            w.objectEnd();
        }
        w.arrayEnd();
        w.objectEnd();
        endJson(w);
    }

    void handleFsDownload() {
        if (!authorize(services::AuthLevel::kToken, false)) return;
        char path[vfs::MountTable::kMaxPathLen];
        if (!normalizeUserPathArg("path", path, sizeof(path), false)) return;
        if (!rt_.vfs()) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        const core::VfsStat st = rt_.vfs()->stat(path);
        if (!st.exists || st.isDir) {
            sendError(api::kErrNotFound, api::kErrNotFoundStatus);
            return;
        }
        runtime::TransferWorkspace* ws = rt_.arena().transfer();
        if (!ws) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        server_.sendHeader(String(F("Cache-Control")), api::kHeaderCacheControl);
        server_.setContentLength(st.size);
        server_.send(200, String(F("application/octet-stream")), String());
        uint32_t offset = 0u;
        while (offset < st.size) {
            const size_t want = (st.size - offset) < sizeof(ws->ioBuf) ? st.size - offset : sizeof(ws->ioBuf);
            const size_t got = rt_.vfs()->readAt(path, offset, ws->ioBuf, want);
            if (got == 0u || got > want) {
                // Headers already advertised the full file. Signal a truncated response.
                server_.client().stop();
                return;
            }
            server_.sendContent(reinterpret_cast<const char*>(ws->ioBuf), got);
            offset += static_cast<uint32_t>(got);
            platform::yieldCpu();
        }
    }

    void handleFsUploadChunk() {
        HTTPUpload& upload = server_.upload();
        if (upload.status == UPLOAD_FILE_START) {
            if (uploadWriter_) uploadWriter_->abort();
            uploadFailed_ = false;
            uploadResponded_ = false;
            uploadAuthorized_ = authorize(services::AuthLevel::kToken, true);
            uploadWriter_ = nullptr;
            uploadPath_[0] = '\0';
            if (!uploadAuthorized_) {
                uploadFailed_ = true;
                return;
            }
            if (!normalizeUserPathArg("path", uploadPath_, sizeof(uploadPath_), false)) {
                uploadResponded_ = true;
                uploadFailed_ = true;
                return;
            }
            if (!rt_.vfs()) {
                uploadFailed_ = true;
                return;
            }
            uploadWriter_ = rt_.vfs()->openWriteStream(uploadPath_);
            if (!uploadWriter_) uploadFailed_ = true;
            return;
        }
        if (!uploadAuthorized_ || uploadFailed_ || !uploadWriter_) return;
        if (upload.status == UPLOAD_FILE_WRITE) {
            if (!uploadWriter_->write(upload.buf, upload.currentSize)) uploadFailed_ = true;
        } else if (upload.status == UPLOAD_FILE_END) {
            if (!uploadWriter_->commit()) uploadFailed_ = true;
            uploadWriter_ = nullptr;
        } else if (upload.status == UPLOAD_FILE_ABORTED) {
            uploadWriter_->abort();
            uploadWriter_ = nullptr;
            uploadFailed_ = true;
        }
    }

    void handleFsUploadRequest() {
        if (!uploadAuthorized_ || uploadResponded_) return;
        if (uploadWriter_) {
            uploadWriter_->abort();
            uploadWriter_ = nullptr;
            uploadFailed_ = true;
        }
        if (uploadFailed_) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        sendOk();
    }

    void handleFsMkdir() {
        if (!authorize(services::AuthLevel::kToken, true)) return;
        char path[vfs::MountTable::kMaxPathLen];
        if (!normalizeUserPathArg("path", path, sizeof(path), false) || !rt_.vfs()) return;
        vfs::FileBrowser browser(*rt_.vfs(), rt_.sdStorage());
        if (!browser.mkdir(path)) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        sendOk();
    }

    void handleFsMove() {
        if (!authorize(services::AuthLevel::kToken, true)) return;
        runtime::TransferWorkspace* ws = rt_.arena().transfer();
        if (!ws || !rt_.vfs()) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        static_assert(sizeof(ws->ioBuf) >= vfs::MountTable::kMaxPathLen * 4u);
        char* from = reinterpret_cast<char*>(ws->ioBuf);
        char* to = from + vfs::MountTable::kMaxPathLen;
        char* rawFrom = to + vfs::MountTable::kMaxPathLen;
        char* rawTo = rawFrom + vfs::MountTable::kMaxPathLen;
        String body = server_.arg(String(F("plain")));
        if (body.length() == 0u || body.length() > 360u ||
            !services::jsonFindString(body.c_str(), "from", rawFrom, vfs::MountTable::kMaxPathLen) ||
            !services::jsonFindString(body.c_str(), "to", rawTo, vfs::MountTable::kMaxPathLen)) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        const services::PolicyError policy =
            services::checkMove(rawFrom, rawTo, from, to, vfs::MountTable::kMaxPathLen);
        if (policy == services::PolicyError::kCrossMount) {
            sendError(api::kErrCrossMount, api::kErrCrossMountStatus);
            return;
        }
        if (policy == services::PolicyError::kForbiddenPath) {
            sendError(api::kErrForbiddenPath, api::kErrForbiddenPathStatus);
            return;
        }
        if (policy != services::PolicyError::kOk || !rt_.vfs()) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        vfs::FileBrowser browser(*rt_.vfs(), rt_.sdStorage());
        if (!browser.rename(from, to)) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        sendOk();
    }

    void handleFsDelete() {
        if (!authorize(services::AuthLevel::kToken, true)) return;
        if (server_.hasArg("soft") && server_.arg("soft") == "1") {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        char path[vfs::MountTable::kMaxPathLen];
        if (!normalizeUserPathArg("path", path, sizeof(path), false) || !rt_.vfs()) return;
        vfs::FileBrowser browser(*rt_.vfs(), rt_.sdStorage());
        if (!browser.remove(path)) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        sendOk();
    }

    bool loadBookState(const char* path, runtime::TransferWorkspace& ws) {
        if (!rt_.vfs() || !ws.bookStream.open(*rt_.vfs(), path)) return false;
        if (!reader::computeBookIdentity(ws.bookStream, path, ws.bookIdentity)) return false;
        char statePath[64];
        if (!vfs::bookStatePathByIdentity(ws.bookIdentity.contentKey(), ws.bookIdentity.fileSize,
                                         statePath, sizeof(statePath))) return false;
        vfs::VfsRecordStore store(*rt_.vfs(), statePath);
        return ws.bookState.load(store, ws.bookIdentity);
    }

    void handleBookStateGet() {
        if (!authorize(services::AuthLevel::kToken, false)) return;
        char path[vfs::MountTable::kMaxPathLen];
        if (!normalizeUserPathArg("path", path, sizeof(path), false) || !rt_.vfs()) return;
        const core::VfsStat st = rt_.vfs()->stat(path);
        if (!st.exists || st.isDir) {
            sendError(api::kErrNotFound, api::kErrNotFoundStatus);
            return;
        }
        runtime::TransferWorkspace* ws = rt_.arena().transfer();
        if (!ws || !loadBookState(path, *ws)) {
            sendError(api::kErrNotFound, api::kErrNotFoundStatus);
            return;
        }
        beginJson(200);
        JsonWriter w;
        w.begin(sink, &server_);
        w.objectStart();
        w.key(PGM_C(api::kModelBookStateResponsePath));
        w.str(path);
        w.key(PGM_C(api::kModelBookStateResponseFileSize));
        w.u32(ws->bookIdentity.fileSize);
        w.key(PGM_C(api::kModelBookStateResponseHasResume));
        w.boolean(ws->bookState.hasResume());
        w.key(PGM_C(api::kModelBookStateResponseResumeOffset));
        w.u32(ws->bookState.resumeOffset());
        w.key(PGM_C(api::kModelBookStateResponsePreference));
        w.u32(static_cast<uint32_t>(ws->bookState.preference()));
        w.key(PGM_C(api::kModelBookStateResponseBookmarks));
        w.arrayStart();
        for (uint8_t i = 0; i < ws->bookState.bookmarkCount(); ++i) w.u32(ws->bookState.bookmarkAt(i));
        w.arrayEnd();
        w.objectEnd();
        endJson(w);
    }

    void handleBookStateDelete() {
        if (!authorize(services::AuthLevel::kToken, true)) return;
        char path[vfs::MountTable::kMaxPathLen];
        if (!normalizeUserPathArg("path", path, sizeof(path), false) || !rt_.vfs()) return;
        reader::BookRepository repo(*rt_.vfs());
        if (!repo.deleteBookState(path)) {
            sendError(api::kErrNotFound, api::kErrNotFoundStatus);
            return;
        }
        sendOk();
    }

    bool appendFonts(const char* dir, runtime::TransferWorkspace& ws, size_t& count) {
        if (!rt_.vfs() || count >= runtime::TransferWorkspace::kMaxFileEntries) return true;
        static_assert(sizeof(ws.ioBuf) >=
                      sizeof(core::VfsDirEntry) * runtime::TransferWorkspace::kMaxFileEntries +
                          vfs::MountTable::kMaxPathLen);
        auto* entries = reinterpret_cast<core::VfsDirEntry*>(ws.ioBuf);
        char* path = reinterpret_cast<char*>(ws.ioBuf + sizeof(core::VfsDirEntry) *
                                                            runtime::TransferWorkspace::kMaxFileEntries);
        const size_t n = rt_.vfs()->listDir(dir, entries,
                                             runtime::TransferWorkspace::kMaxFileEntries);
        for (size_t i = 0; i < n && count < runtime::TransferWorkspace::kMaxFileEntries; ++i) {
            if (entries[i].isDir || !vfs::hasExtensionIgnoreCase(entries[i].name, ".rfnt")) continue;
            if (!vfs::joinPath(dir, entries[i].name, path, vfs::MountTable::kMaxPathLen)) continue;
            const size_t pathLen = std::strlen(path);
            if (pathLen >= sizeof(ws.fileEntries[count].name)) continue;
            std::memcpy(ws.fileEntries[count].name, path, pathLen + 1u);
            ws.fileEntries[count].size = entries[i].size;
            ws.fileEntries[count].isDir = false;
            ++count;
        }
        return true;
    }

    void handleFontsList() {
        if (!authorize(services::AuthLevel::kToken, false)) return;
        runtime::TransferWorkspace* ws = rt_.arena().transfer();
        if (!ws || !rt_.vfs()) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        size_t count = 0u;
        appendFonts(vfs::kSystemFontsDir, *ws, count);
        appendFonts(vfs::kFontsDir, *ws, count);
        if (const core::ISdStorage* sd = rt_.sdStorage()) {
            const uint8_t total = sd->partitionCount();
            for (uint8_t i = 0u; i < total && count < runtime::TransferWorkspace::kMaxFileEntries; ++i) {
                core::PartitionInfo info{};
                if (!sd->partitionAt(i, info) || info.state != core::PartitionState::kMounted) continue;
                char dir[48]{};
                if (std::snprintf(dir, sizeof(dir), "%s/fonts", info.path) > 0) {
                    appendFonts(dir, *ws, count);
                }
            }
        }
        beginJson(200);
        JsonWriter w;
        w.begin(sink, &server_);
        w.objectStart();
        w.key(PGM_C(api::kModelFontsListResponseActivePath));
        w.str(rt_.config().readingFontPath);
        w.key(PGM_C(api::kModelFontsListResponseActiveUiPath));
        w.str(rt_.config().uiFontPath);
        w.key(PGM_C(api::kModelFontsListResponseEntries));
        w.arrayStart();
        for (size_t i = 0; i < count; ++i) {
            const auto& entry = ws->fileEntries[i];
            w.objectStart();
            w.key(PGM_C(api::kModelFontEntryPath));
            w.str(entry.name);
            w.key(PGM_C(api::kModelFontEntrySize));
            w.u32(entry.size);
            const bool system = vfs::pathHasPrefix(entry.name, vfs::kSystemFontsDir);
            w.key(PGM_C(api::kModelFontEntrySystem));
            w.boolean(system);
            w.key(PGM_C(api::kModelFontEntryValid));
            w.boolean(services::ResourcePackageValidator::validateRfntFile(*rt_.vfs(), entry.name).ok());
            w.objectEnd();
        }
        w.arrayEnd();
        w.objectEnd();
        endJson(w);
    }

    void handleFontsSetActive() {
        if (!authorize(services::AuthLevel::kToken, true)) return;
        String body = server_.arg(String(F("plain")));
        char raw[vfs::MountTable::kMaxPathLen];
        char path[vfs::MountTable::kMaxPathLen];
        char target[12] = "reading";
        if (std::strstr(body.c_str(), "\"target\"") != nullptr &&
            !services::jsonFindString(body.c_str(), "target", target, sizeof(target))) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        const bool uiFont = std::strcmp(target, "ui") == 0;
        if (!uiFont && std::strcmp(target, "reading") != 0) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        if (body.length() == 0u || body.length() > 220u ||
            !services::jsonFindString(body.c_str(), "path", raw, sizeof(raw)) ||
            !vfs::normalizePath(raw, path, sizeof(path)) ||
            std::strlen(path) >= sizeof(rt_.config().readingFontPath) ||
            (!vfs::isUserVisiblePath(path) && !vfs::pathHasPrefix(path, vfs::kSystemFontsDir)) ||
            services::ResourcePackageValidator::validateRfntFile(*rt_.vfs(), path).ok() == false) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        char* targetPath = uiFont ? rt_.config().uiFontPath : rt_.config().readingFontPath;
        const size_t targetCap =
            uiFont ? sizeof(rt_.config().uiFontPath) : sizeof(rt_.config().readingFontPath);
        const size_t pathLen = std::strlen(path);
        if (pathLen >= targetCap) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        std::memcpy(targetPath, path, pathLen + 1u);
        if (!rt_.commands().push(core::Command::simple(core::CommandType::kSaveConfig))) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        sendOk();
    }

    void handleFontsInstallSystem() {
        if (!authorize(services::AuthLevel::kToken, true)) return;
        if (!rt_.vfs()) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        char sdFontPath[64]{};
        bool haveSdFont = false;
        if (const core::ISdStorage* sd = rt_.sdStorage()) {
            const uint8_t total = sd->partitionCount();
            for (uint8_t i = 0u; i < total; ++i) {
                core::PartitionInfo info{};
                if (!sd->partitionAt(i, info) || info.state != core::PartitionState::kMounted) continue;
                char candidate[64]{};
                if (std::snprintf(candidate, sizeof(candidate), "%s/fonts/fusion12.rfnt", info.path) > 0 &&
                    rt_.vfs()->exists(candidate)) {
                    std::snprintf(sdFontPath, sizeof(sdFontPath), "%s", candidate);
                    haveSdFont = true;
                    break;
                }
            }
        }
        const char* source = haveSdFont
                                 ? sdFontPath
                                 : (rt_.vfs()->exists(vfs::kFontsDefaultFont) ? vfs::kFontsDefaultFont
                                                                              : nullptr);
        runtime::TransferWorkspace* ws = rt_.arena().transfer();
        if (!source || !ws || !ws->bookStream.open(*rt_.vfs(), source)) {
            sendError(api::kErrNotFound, api::kErrNotFoundStatus);
            return;
        }
        core::IStreamWriter* writer = rt_.vfs()->openWriteStream(vfs::kSystemDefaultFontTmp);
        if (!writer) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        bool ok = true;
        uint32_t offset = 0u;
        while (offset < ws->bookStream.size()) {
            const size_t want = (ws->bookStream.size() - offset) < sizeof(ws->ioBuf)
                                    ? ws->bookStream.size() - offset : sizeof(ws->ioBuf);
            const size_t got = ws->bookStream.readAt(offset, ws->ioBuf, want);
            if (got == 0u || got > want || !writer->write(ws->ioBuf, got)) { ok = false; break; }
            offset += static_cast<uint32_t>(got);
            platform::yieldCpu();
        }
        if (ok) ok = writer->commit(); else writer->abort();
        if (!ok || !services::ResourcePackageValidator::installValidatedFont(
                       *rt_.vfs(), vfs::kSystemDefaultFontTmp, vfs::kSystemDefaultFont).ok()) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        // Empty uiFontPath selects the system default, so a font installation must
        // reopen the permanent UI source to pick up the replaced file and clear stale caches.
        const char* activeUi = rt_.config().uiFontPath;
        if (activeUi[0] == '\0' || std::strcmp(activeUi, vfs::kSystemDefaultFont) == 0) {
            (void)rt_.reloadUiFont(true, true);
        }
        sendOk();
    }

    static constexpr uint32_t kMaxWallpaperBytes = 32768u;

    void handleWallpaperChunk() {
        HTTPUpload& upload = server_.upload();
        if (upload.status == UPLOAD_FILE_START) {
            if (wallpaperWriter_) wallpaperWriter_->abort();
            wallpaperAuthorized_ = authorize(services::AuthLevel::kToken, true);
            wallpaperFailed_ = !wallpaperAuthorized_;
            wallpaperBytes_ = 0u;
            wallpaperWriter_ = nullptr;
            if (!wallpaperFailed_ && rt_.vfs()) {
                wallpaperWriter_ = rt_.vfs()->openWriteStream(vfs::kWallpaperStatePath);
                if (!wallpaperWriter_) wallpaperFailed_ = true;
            } else {
                wallpaperFailed_ = true;
            }
            return;
        }
        if (!wallpaperAuthorized_ || wallpaperFailed_ || !wallpaperWriter_) return;
        if (upload.status == UPLOAD_FILE_WRITE) {
            if (upload.currentSize > kMaxWallpaperBytes - wallpaperBytes_ ||
                !wallpaperWriter_->write(upload.buf, upload.currentSize)) {
                wallpaperFailed_ = true;
            } else {
                wallpaperBytes_ += static_cast<uint32_t>(upload.currentSize);
            }
        } else if (upload.status == UPLOAD_FILE_END) {
            if (wallpaperBytes_ == 0u || !wallpaperWriter_->commit()) wallpaperFailed_ = true;
            wallpaperWriter_ = nullptr;
        } else if (upload.status == UPLOAD_FILE_ABORTED) {
            wallpaperWriter_->abort();
            wallpaperWriter_ = nullptr;
            wallpaperFailed_ = true;
        }
    }

    void handleWallpaperRequest() {
        if (!wallpaperAuthorized_) return;
        if (wallpaperWriter_) {
            wallpaperWriter_->abort();
            wallpaperWriter_ = nullptr;
            wallpaperFailed_ = true;
        }
        if (wallpaperFailed_) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        sendOk();
    }

    void handleOtaChunk() {
        HTTPUpload& upload = server_.upload();
        if (upload.status == UPLOAD_FILE_START) {
            otaAuthorized_ = authorize(services::AuthLevel::kToken, true);
            otaFinished_ = false;
            otaFailed_ = !otaAuthorized_ || !platform::otaSupported() ||
                         !platform::otaBegin(upload.totalSize);
            otaBytes_ = 0u;
            if (otaFailed_ && otaAuthorized_ && platform::otaSupported()) platform::otaAbort();
            return;
        }
        if (!otaAuthorized_ || otaFailed_) return;
        if (upload.status == UPLOAD_FILE_WRITE) {
            const size_t written = platform::otaWrite(upload.buf, upload.currentSize);
            otaBytes_ += static_cast<uint32_t>(written);
            if (written != upload.currentSize) otaFailed_ = true;
        } else if (upload.status == UPLOAD_FILE_END) {
            if (otaBytes_ == 0u || !platform::otaEnd()) otaFailed_ = true;
            otaFinished_ = !otaFailed_;
        } else if (upload.status == UPLOAD_FILE_ABORTED) {
            platform::otaAbort();
            otaFailed_ = true;
        }
    }

    void handleOtaRequest() {
        if (!otaAuthorized_) return;
        if (otaFailed_ || !otaFinished_) {
            platform::otaAbort();
            if (platform::otaSupported()) sendError(api::kErrInternal, api::kErrInternalStatus);
            else sendError(api::kErrUnsupported, api::kErrUnsupportedStatus);
            otaAuthorized_ = false;
            return;
        }
        sendOk();
        otaAuthorized_ = false;
        otaFinished_ = false;
        (void)rt_.commands().push(core::Command::simple(core::CommandType::kReboot));
    }

    void handleWifiScan() {
        if (!authorize(services::AuthLevel::kToken, false)) return;
        WifiManager::ScanNetwork networks[WifiManager::kMaxScanNetworks]{};
        const size_t count = wifi_.scan(networks, WifiManager::kMaxScanNetworks);
        beginJson(200);
        JsonWriter w;
        w.begin(sink, &server_);
        w.objectStart();
        w.key(PGM_C(api::kModelWifiScanResponseNetworks));
        w.arrayStart();
        for (size_t i = 0; i < count; ++i) {
            w.objectStart();
            w.key(PGM_C(api::kModelWifiNetworkSsid));
            w.str(networks[i].ssid);
            w.key(PGM_C(api::kModelWifiNetworkRssi));
            w.i32(networks[i].rssi);
            w.key(PGM_C(api::kModelWifiNetworkChannel));
            w.u32(networks[i].channel);
            w.key(PGM_C(api::kModelWifiNetworkEncrypted));
            w.boolean(networks[i].encrypted);
            w.objectEnd();
        }
        w.arrayEnd();
        w.objectEnd();
        endJson(w);
    }

    void loadWifiHistory() {
        history_.reset();
        historyPersisted_ = false;
        bool loaded = false;
        if (rt_.vfs()) {
            vfs::VfsRecordStore store(*rt_.vfs(), vfs::kWifiHistoryStatePath);
            loaded = services::WifiHistoryStore::load(store, history_);
        }
        const bool changed =
            history_.syncWithConfig(rt_.config().wifiSsid, rt_.config().wifiPassword);
        if (loaded && !changed) {
            historyPersisted_ = true;
        } else {
            historyPersisted_ = saveWifiHistory();
        }
    }

    bool reloadWifiHistory() {
        history_.reset();
        historyPersisted_ = false;
        if (!rt_.vfs()) return false;
        vfs::VfsRecordStore store(*rt_.vfs(), vfs::kWifiHistoryStatePath);
        historyPersisted_ = services::WifiHistoryStore::load(store, history_);
        return historyPersisted_;
    }

    bool saveWifiHistory() {
        if (!rt_.vfs()) return false;
        vfs::VfsRecordStore store(*rt_.vfs(), vfs::kWifiHistoryStatePath);
        const bool ok = services::WifiHistoryStore::save(store, history_);
        if (ok) historyPersisted_ = true;
        return ok;
    }

    void handleWifiNetworks() {
        if (!authorize(services::AuthLevel::kToken, false)) return;
        beginJson(200);
        JsonWriter w;
        w.begin(sink, &server_);
        w.objectStart();
        w.key(PGM_C(api::kModelWifiSavedNetworksResponseMaxNetworks));
        w.u32(services::WifiHistory::kMaxSavedNetworks);
        w.key(PGM_C(api::kModelWifiSavedNetworksResponseNetworks));
        w.arrayStart();
        for (uint8_t i = 0u; i < history_.count && i < services::WifiHistory::kMaxSavedNetworks; ++i) {
            w.objectStart();
            w.key(PGM_C(api::kModelWifiSavedNetworkSsid));
            w.str(history_.entries[i].ssid);
            w.key(PGM_C(api::kModelWifiSavedNetworkActive));
            w.boolean(history_.activeIndex == i);
            w.objectEnd();
        }
        w.arrayEnd();
        w.objectEnd();
        endJson(w);
    }

    void handleWifiSetActive() {
        if (!authorize(services::AuthLevel::kToken, true)) return;
        String body = server_.arg(String(F("plain")));
        char raw[64]{};
        if (body.length() == 0u || body.length() > 160u ||
            !services::jsonFindString(body.c_str(), "ssid", raw, sizeof(raw)) ||
            !services::WifiHistory::validSsid(raw)) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        const int idx = history_.find(raw);
        if (idx < 0) {
            sendError(api::kErrNotFound, api::kErrNotFoundStatus);
            return;
        }
        const uint8_t oldActive = history_.activeIndex;
        history_.activeIndex = static_cast<uint8_t>(idx);
        if (!saveWifiHistory()) {
            history_.activeIndex = oldActive;
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        const services::WifiSavedNetwork* active = history_.active();
        if (!active) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        if (!rt_.commands().push(core::Command::simple(core::CommandType::kSaveConfig))) {
            history_.activeIndex = oldActive;
            (void)saveWifiHistory();
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        std::snprintf(rt_.config().wifiSsid, sizeof(rt_.config().wifiSsid), "%s", active->ssid);
        std::snprintf(rt_.config().wifiPassword, sizeof(rt_.config().wifiPassword), "%s", active->pass);
        sendOk();
    }

    void handleWifiForget() {
        if (!authorize(services::AuthLevel::kToken, true)) return;
        if (!server_.hasArg("ssid")) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        const String arg = server_.arg(String(F("ssid")));
        char ssid[33]{};
        if (arg.length() == 0u || arg.length() >= sizeof(ssid)) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        std::memcpy(ssid, arg.c_str(), arg.length());
        ssid[arg.length()] = '\0';
        if (!services::WifiHistory::validSsid(ssid)) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        const int idx = history_.find(ssid);
        if (idx < 0) {
            sendError(api::kErrNotFound, api::kErrNotFoundStatus);
            return;
        }
        const uint8_t pos = static_cast<uint8_t>(idx);
        const uint8_t oldActive = history_.activeIndex;
        const bool wasActive = oldActive == pos;
        const services::WifiSavedNetwork removed = history_.entries[pos];
        if (!history_.forget(ssid)) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        if (!saveWifiHistory()) {
            (void)reloadWifiHistory();
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        if (wasActive &&
            !rt_.commands().push(core::Command::simple(core::CommandType::kSaveConfig))) {
            if (history_.count < services::WifiHistory::kMaxSavedNetworks) {
                for (uint8_t i = history_.count; i > pos; --i) {
                    history_.entries[i] = history_.entries[i - 1u];
                }
                history_.entries[pos] = removed;
                ++history_.count;
                history_.activeIndex = oldActive;
                (void)saveWifiHistory();
            }
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        if (wasActive) {
            rt_.config().wifiSsid[0] = '\0';
            rt_.config().wifiPassword[0] = '\0';
        }
        sendOk();
    }

    void handleWallpaperDelete() {
        if (!authorize(services::AuthLevel::kToken, true)) return;
        if (!rt_.vfs() || !rt_.vfs()->remove(vfs::kWallpaperStatePath)) {
            sendError(api::kErrNotFound, api::kErrNotFoundStatus);
            return;
        }
        sendOk();
    }

    void handleWeatherPut() {
        if (!authorize(services::AuthLevel::kToken, true)) return;
        if (!rt_.vfs()) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        String body = server_.arg(String(F("plain")));
        if (body.length() == 0u || body.length() > 900u) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        services::WeatherSnapshot snap;
        if (!services::parseWeatherJson(body.c_str(), rt_.state().utcSeconds, snap)) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        vfs::VfsRecordStore store(*rt_.vfs(), vfs::kWeatherStatePath);
        if (!services::WeatherStore::save(store, snap)) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        rt_.mutableState().weather = snap;
        rt_.compositor().invalidate(rt_.compositor().contentRect());
        sendOk();
    }

    void handleMemoGet() {
        if (!authorize(services::AuthLevel::kToken, false)) return;
        if (!rt_.vfs()) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        services::MemoSlip slip;
        vfs::VfsRecordStore store(*rt_.vfs(), vfs::kMemoSlipStatePath);
        if (!services::MemoSlipStore::load(store, slip)) {
            sendError(api::kErrNotFound, api::kErrNotFoundStatus);
            return;
        }
        beginJson(200);
        JsonWriter w;
        w.begin(sink, &server_);
        (void)services::writeMemoSlipJson(slip, w);
        endJson(w);
    }

    void handleMemoPut() {
        if (!authorize(services::AuthLevel::kToken, true)) return;
        if (!rt_.vfs()) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        String body = server_.arg(String(F("plain")));
        if (body.length() == 0u || body.length() > 420u) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        services::MemoSlip slip;
        if (!services::parseMemoSlipJson(body.c_str(), slip)) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        vfs::VfsRecordStore store(*rt_.vfs(), vfs::kMemoSlipStatePath);
        if (!services::MemoSlipStore::save(store, slip)) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        sendOk();
    }

    void handleCacheClear() {
        if (!authorize(services::AuthLevel::kToken, true)) return;
        if (!rt_.commands().push(core::Command::simple(core::CommandType::kClearCache))) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        sendOk();
    }

    void handleSystemAction() {
        if (!authorize(services::AuthLevel::kToken, true)) return;
        String body = server_.arg(String(F("plain")));
        char action[24];
        if (body.length() == 0u || body.length() > 96u ||
            !services::jsonFindString(body.c_str(), "action", action, sizeof(action))) {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        core::Command command{};
        if (std::strcmp(action, "sleep") == 0) {
            command = core::Command::sleep(core::SleepReason::kManual);
        } else if (std::strcmp(action, "reboot") == 0) {
            command = core::Command::simple(core::CommandType::kReboot);
        } else if (std::strcmp(action, "exitTransfer") == 0) {
            command = core::Command::simple(core::CommandType::kExitTransfer);
        } else if (std::strcmp(action, "storageClear") == 0) {
            command = core::Command::simple(core::CommandType::kStorageClear);
        } else {
            sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
            return;
        }
        if (!rt_.commands().push(command)) {
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
        sendOk();
    }

    void handleSystemInfo() {
        if (!authorize(services::AuthLevel::kToken, false)) return;
        const runtime::AppState& st = rt_.state();
        beginJson(200);
        JsonWriter w;
        w.begin(sink, &server_);
        w.objectStart();
        w.key(PGM_C(api::kModelSystemInfoApiVersion));
        w.u32(api::kApiVersion);
        w.key(PGM_C(api::kModelSystemInfoBoard));
        w.str(board::kBoardName);
        w.key(PGM_C(api::kModelSystemInfoCaps));
        w.u32(st.boardCaps);
        w.key(PGM_C(api::kModelSystemInfoWifiMode));
        const char* wifiMode = "off";
        switch (wifi_.mode()) {
            case WifiManager::Mode::kAp: wifiMode = "ap"; break;
            case WifiManager::Mode::kStaConnecting: wifiMode = "sta_connecting"; break;
            case WifiManager::Mode::kSta: wifiMode = "sta_connected"; break;
            case WifiManager::Mode::kOff: break;
        }
        w.str(wifiMode);
        w.key(PGM_C(api::kModelSystemInfoTransferActive));
        w.boolean(st.transferActive);
        w.key(PGM_C(api::kModelSystemInfoSdMounted));
        w.boolean(st.sdMounted);
        w.key(PGM_C(api::kModelSystemInfoTimeValid));
        w.boolean(st.timeValid);
        w.key(PGM_C(api::kModelSystemInfoUtcSeconds));
        w.u32(st.timeValid ? services::systemUnixSeconds(st.utcSeconds) : 0u);
        w.key(PGM_C(api::kModelSystemInfoBatteryValid));
        w.boolean(st.batteryValid);
        w.key(PGM_C(api::kModelSystemInfoBatteryPct));
        w.u32(st.batteryPct);
        w.key(PGM_C(api::kModelSystemInfoFreeHeap));
        w.u32(platform::freeHeapBytes());
        w.key(PGM_C(api::kModelSystemInfoMaxFreeBlock));
        w.u32(platform::maxFreeBlockBytes());
        w.key(PGM_C(api::kModelSystemInfoUptimeMs));
        w.u32(platform::millisNow());
        if (core::ISdStorage* sd = rt_.sdStorage()) {
            sd->refreshStorageStats();
            w.key(PGM_C(api::kModelSystemInfoPartitions));
            w.arrayStart();
            const uint8_t total = sd->partitionCount();
            for (uint8_t i = 0u; i < total; ++i) {
                core::PartitionInfo info{};
                if (!sd->partitionAt(i, info)) continue;
                w.objectStart();
                w.key(PGM_C(api::kModelPartitionInfoNumber));
                w.u32(info.number);
                w.key(PGM_C(api::kModelPartitionInfoPath));
                w.str(info.path);
                w.key(PGM_C(api::kModelPartitionInfoLabel));
                w.str(info.label);
                w.key(PGM_C(api::kModelPartitionInfoState));
                const char* stateText = "mount_failed";
                switch (info.state) {
                    case core::PartitionState::kMounted: stateText = "mounted"; break;
                    case core::PartitionState::kUnsupportedFs: stateText = "unsupported_fs"; break;
                    case core::PartitionState::kLimitExceeded: stateText = "limit_exceeded"; break;
                    case core::PartitionState::kMountFailed:
                    default: break;
                }
                w.str(stateText);
                if (info.state == core::PartitionState::kMounted) {
                    w.key(PGM_C(api::kModelPartitionInfoTotalBytes));
                    w.u64(info.totalBytes);
                    w.key(PGM_C(api::kModelPartitionInfoFreeBytes));
                    w.u64(info.freeBytes);
                }
                w.objectEnd();
            }
            w.arrayEnd();
        }
        w.objectEnd();
        endJson(w);
    }

    runtime::AppRuntime& rt_;
    HttpServer server_;
    WifiManager wifi_;
    services::WifiHistory history_{};
    bool historyPersisted_ = false;
    DNSServer dns_;
    bool dnsStarted_ = false;
    bool dnsAttempted_ = false;
    services::AuthService auth_;
    core::IStreamWriter* uploadWriter_ = nullptr;
    char uploadPath_[vfs::MountTable::kMaxPathLen]{};
    bool uploadAuthorized_ = false;
    bool uploadResponded_ = false;
    bool uploadFailed_ = false;
    core::IStreamWriter* wallpaperWriter_ = nullptr;
    uint32_t wallpaperBytes_ = 0u;
    bool wallpaperAuthorized_ = false;
    bool wallpaperFailed_ = false;
    bool otaAuthorized_ = false;
    bool otaFailed_ = false;
    bool otaFinished_ = false;
    uint32_t otaBytes_ = 0u;
    bool syncAttempted_ = false;
    bool syncPending_ = false;
    uint32_t syncStart_ = 0;
#if defined(FIRMWARE_TARGET_ESP8266)
    uint32_t syncGeneration_ = 0;
#endif
    bool publishPending_ = false;
    bool failureReported_ = false;
};

}  // namespace

#undef PGM_C

bool startTransfer(runtime::AppRuntime& rt, uint32_t nowMs) {
    stopTransfer();
    if ((rt.state().boardCaps & core::kCapWifi) == 0u) {
        reportFailure(rt, nowMs);
        return false;
    }
    auto* srv = new (std::nothrow) TransferServer(rt);
    if (!srv) {
        reportFailure(rt, nowMs);
        return false;
    }
    TransferServer::instance() = srv;
    if (!srv->begin(nowMs)) {
        stopTransfer();
        reportFailure(rt, nowMs);
        return false;
    }
    return true;
}

void tickTransfer(uint32_t nowMs) {
    TransferServer* srv = TransferServer::instance();
    if (srv) srv->tick(nowMs);
}

void stopTransfer() {
    TransferServer*& p = TransferServer::instance();
    if (p) {
        p->shutdown();
        delete p;
        p = nullptr;
    } else {
        platform::stopNetwork();
    }
}

bool transferActive() { return TransferServer::instance() != nullptr; }

}  // namespace net

#include "net/transfer_server_internal.h"
#include "net/web_ui_html.h"

namespace net {

namespace {
#if defined(FIRMWARE_TARGET_ESP8266)
// The core dispatches this callback on the loop. It never borrows a TransferServer.
uint32_t sntpGeneration = 0;
#endif

uint32_t randomForAuth(void*) { return platform::randomU32(); }

// Surfaces a failed start / SoftAP fallback: toast and leave TransferMode via the command queue.
void reportFailure(runtime::AppRuntime& rt, uint32_t nowMs) {
    using namespace services::i18n;
    rt.compositor().showToast(tr(langFromConfig(rt.config().locale), StrId::kTransferStartFailed),
                              nowMs, 3000u);
    rt.commands().push(core::Command::simple(core::CommandType::kExitTransfer));
}
}  // namespace

bool TransferServer::begin(uint32_t nowMs) {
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
    server_.on(PGM_C(api::kPathWeatherGet), HTTP_ANY, []() {
        if (self().server_.method() == HTTP_GET) self().handleWeatherGet();
        else if (self().server_.method() == HTTP_PUT) self().handleWeatherPut();
        else self().sendError(api::kErrMethodNotAllowed, api::kErrMethodNotAllowedStatus);
    });
    server_.on(PGM_C(api::kPathWeatherSync), HTTP_POST, []() { self().handleWeatherSync(); });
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

void TransferServer::tick(uint32_t nowMs) {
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

void TransferServer::shutdown() {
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

void TransferServer::publishWorkspace() {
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
    std::snprintf(ws->staSsid, sizeof(ws->staSsid), "%s", wifi_.staSsid());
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

void TransferServer::beginJson(uint16_t status) {
    server_.sendHeader(String(F("Cache-Control")), api::kHeaderCacheControl);
    server_.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server_.send(status, String(F("application/json")), String());
}

bool TransferServer::sink(void* ctx, const char* data, size_t len) {
    if (len > 0u) static_cast<HttpServer*>(ctx)->sendContent(data, len);
    return true;
}

void TransferServer::endJson(JsonWriter& w) {
    w.finish();
    server_.sendContent("");  // terminate chunked body
}

void TransferServer::sendErrorRaw(const char* code, uint16_t status, uint32_t retryAfterMs) {
    beginJson(status);
    JsonWriter w;
    w.begin(sink, &server_);
    w.objectStart();
    w.key(PGM_C(api::kModelErrorBodyError));
    w.str(code);
    if (retryAfterMs > 0u) {
        w.key(PGM_C(api::kModelErrorBodyRetryAfterMs));
        w.u32(retryAfterMs);
    }
    w.objectEnd();
    endJson(w);
}

bool TransferServer::authorize(services::AuthLevel level, bool csrfRequired) {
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

void TransferServer::tickCaptiveDns() {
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

void TransferServer::stopCaptiveDns() {
    if (dnsStarted_) {
        dns_.stop();
        dnsStarted_ = false;
    }
    dnsAttempted_ = false;
}

void TransferServer::sendPortalRedirect() {
    char location[32];
    std::snprintf(location, sizeof(location), "http://%s/", wifi_.ip());
    server_.sendHeader(String(F("Cache-Control")), api::kHeaderCacheControl);
    server_.sendHeader(String(F("Location")), String(location));
    server_.send_P(302, PSTR("text/html; charset=utf-8"),
                   PSTR("<!doctype html><a href=\"/\">InkSlip</a>"));
}

bool TransferServer::redirectPortalHost(const char* path) {
    const String host = server_.hostHeader();
    if (!services::shouldRedirectPortalRequest(isApMode(), true, path, host.c_str(),
                                               wifi_.ip())) {
        return false;
    }
    sendPortalRedirect();
    return true;
}

void TransferServer::handleRoot() {
    if (redirectPortalHost("/")) return;
    server_.sendHeader(String(F("Cache-Control")), api::kHeaderCacheControl);
    server_.sendHeader(String(F("Content-Encoding")), String(F("gzip")));
    server_.send_P(200, PSTR("text/html; charset=utf-8"),
                   reinterpret_cast<const char*>(kWebUiHtmlGzip), kWebUiHtmlGzipLen);
}

void TransferServer::handleNotFound() {
    const String path = server_.uri();
    const bool getOrHead = server_.method() == HTTP_GET || server_.method() == HTTP_HEAD;
    if (services::shouldRedirectMissingPortalPath(isApMode(), getOrHead, path.c_str())) {
        sendPortalRedirect();
        return;
    }
    sendError(api::kErrNotFound, api::kErrNotFoundStatus);
}

void TransferServer::handleAuth() {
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

void TransferServer::stopTimeSync() {
    if (!syncPending_) return;
#if defined(FIRMWARE_TARGET_ESP8266)
    sntp_stop();
#else
    esp_sntp_stop();
#endif
    syncPending_ = false;
}

void TransferServer::pollTimeSync(uint32_t nowMs) {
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

void TransferServer::sendOk() {
    beginJson(200);
    JsonWriter w;
    w.begin(sink, &server_);
    w.objectStart();
    w.key(PGM_C(api::kModelOkResponseOk));
    w.boolean(true);
    w.objectEnd();
    endJson(w);
}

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

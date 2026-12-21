#include "net/transfer_server.h"

#include <Arduino.h>

#include <cstdio>
#include <cstring>
#include <new>

#if defined(FIRMWARE_TARGET_ESP8266)
#include <ESP8266WebServer.h>
using HttpServer = ESP8266WebServer;
#else
#include <WebServer.h>
using HttpServer = WebServer;
#endif

#include "api_contract_generated.h"
#include "app_runtime.h"
#include "auth_service.h"
#include "boards/board_select.h"
#include "chunked_json_writer.h"
#include "json_extract.h"
#include "net/wifi_manager.h"
#include "platform/platform_hal.h"
#include "request_policy.h"

namespace net {

namespace {

// Placeholder until the Web Console is generated into web_ui_html.h (M3 stage 3).
const char kPlaceholderPage[] PROGMEM =
    "<!doctype html><meta charset=utf-8><title>InkSlip</title>"
    "<p>InkSlip Web Console is not installed in this firmware.</p>";

constexpr size_t kMaxAuthBodyBytes = 64u;
using JsonWriter = services::ChunkedJsonWriter<128>;

uint32_t randomForAuth(void*) { return platform::randomU32(); }

// Surfaces a failed start / SoftAP fallback: toast and leave TransferMode via the command queue.
void reportFailure(runtime::AppRuntime& rt, uint32_t nowMs) {
    rt.compositor().showToast("Wi-Fi start failed", nowMs, 3000u);
    rt.commands().push(core::Command::simple(core::CommandType::kExitTransfer));
}

class TransferServer {
public:
    explicit TransferServer(runtime::AppRuntime& rt) : rt_(rt), server_(80) {}

    bool begin(uint32_t nowMs) {
        auth_.begin(randomForAuth, nullptr, nowMs);

        const services::Config& cfg = rt_.config();
        wifi_.start(cfg.wifiSsid, cfg.wifiPass, nowMs);
        if (wifi_.mode() == WifiManager::Mode::kOff) return false;

        const char* keys[] = {api::kHeaderCsrf, api::kHeaderAuthToken};
        server_.collectHeaders(keys, 2u);
        server_.on(api::kPathAuth, HTTP_POST, []() { self().handleAuth(); });
        server_.on(api::kPathSystemInfo, HTTP_GET, []() { self().handleSystemInfo(); });
        server_.on("/", HTTP_GET, []() { self().handlePlaceholder(); });
        server_.onNotFound([]() { self().sendError(api::kErrNotFound, api::kErrNotFoundStatus); });
        server_.begin();
        publishPending_ = true;
        return true;
    }

    void tick(uint32_t nowMs) {
        const bool modeChanged = wifi_.tick(nowMs);
        if (modeChanged) publishPending_ = true;
        if (wifi_.mode() == WifiManager::Mode::kOff) {
            // SoftAP fallback failed after a STA timeout: nothing left to serve.
            if (!failureReported_) {
                failureReported_ = true;
                reportFailure(rt_, nowMs);
            }
            return;
        }
        publishWorkspace();
        server_.handleClient();
    }

    void shutdown() {
        server_.stop();
        wifi_.stop();
        auth_.end();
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
            std::snprintf(ws->url, sizeof(ws->url), "Connecting...");
        } else {
            std::snprintf(ws->url, sizeof(ws->url), "http://%s", wifi_.ip());
        }
        ws->isApMode = ap;
        ws->staConnecting = connecting;
        ws->active = true;
        publishPending_ = false;
        rt_.compositor().invalidate(rt_.compositor().contentRect());
    }

    // ---- response helpers ----

    void beginJson(uint16_t status) {
        server_.sendHeader("Cache-Control", api::kHeaderCacheControl);
        server_.setContentLength(CONTENT_LENGTH_UNKNOWN);
        server_.send(status, "application/json", "");
    }

    static bool sink(void* ctx, const char* data, size_t len) {
        if (len > 0u) static_cast<HttpServer*>(ctx)->sendContent(data, len);
        return true;
    }

    void endJson(JsonWriter& w) {
        w.finish();
        server_.sendContent("");  // terminate chunked body
    }

    void sendError(const char* code, uint16_t status, uint32_t retryAfterMs = 0u) {
        beginJson(status);
        JsonWriter w;
        w.begin(sink, &server_);
        w.objectStart();
        w.key(api::kModelErrorBodyError);
        w.str(code);
        if (retryAfterMs != 0u) {
            w.key(api::kModelErrorBodyRetryAfterMs);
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

    // ---- handlers ----

    void handlePlaceholder() {
        server_.sendHeader("Cache-Control", api::kHeaderCacheControl);
        server_.send_P(200, PSTR("text/html"), kPlaceholderPage);
    }

    void handleAuth() {
        if (!authorize(services::AuthLevel::kNone, true)) return;
        const uint32_t now = platform::millisNow();
        if (auth_.isLocked(now)) {
            sendError(api::kErrRateLimited, api::kErrRateLimitedStatus, auth_.retryAfterMs(now));
            return;
        }
        String body = server_.arg("plain");
        char pin[8];
        if (body.length() == 0u || body.length() > kMaxAuthBodyBytes ||
            !services::jsonFindString(body.c_str(), api::kModelAuthRequestPin, pin, sizeof(pin))) {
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
                w.key(api::kModelAuthResponseToken);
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

    void handleSystemInfo() {
        if (!authorize(services::AuthLevel::kToken, false)) return;
        const runtime::AppState& st = rt_.state();
        beginJson(200);
        JsonWriter w;
        w.begin(sink, &server_);
        w.objectStart();
        w.key(api::kModelSystemInfoApiVersion);
        w.u32(api::kApiVersion);
        w.key(api::kModelSystemInfoBoard);
        w.str(board::kBoardName);
        w.key(api::kModelSystemInfoCaps);
        w.u32(st.boardCaps);
        w.key(api::kModelSystemInfoWifiMode);
        w.str(wifi_.mode() == WifiManager::Mode::kAp ? "ap" : "sta");
        w.key(api::kModelSystemInfoTransferActive);
        w.boolean(st.transferActive);
        w.key(api::kModelSystemInfoSdMounted);
        w.boolean(st.sdMounted);
        w.key(api::kModelSystemInfoTimeValid);
        w.boolean(st.timeValid);
        w.key(api::kModelSystemInfoUtcSeconds);
        w.u32(st.timeValid ? st.utcSeconds : 0u);
        w.key(api::kModelSystemInfoBatteryValid);
        w.boolean(st.batteryValid);
        w.key(api::kModelSystemInfoBatteryPct);
        w.u32(st.batteryPct);
        w.key(api::kModelSystemInfoFreeHeap);
        w.u32(platform::freeHeapBytes());
        w.key(api::kModelSystemInfoMaxFreeBlock);
        w.u32(platform::maxFreeBlockBytes());
        w.key(api::kModelSystemInfoUptimeMs);
        w.u32(platform::millisNow());
        w.objectEnd();
        endJson(w);
    }

    runtime::AppRuntime& rt_;
    HttpServer server_;
    WifiManager wifi_;
    services::AuthService auth_;
    bool publishPending_ = false;
    bool failureReported_ = false;
};

}  // namespace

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

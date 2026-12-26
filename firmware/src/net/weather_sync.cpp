#include "net/weather_sync.h"

#include <Arduino.h>
#include <cstdio>
#include <cstring>
#include <new>

#if defined(FIRMWARE_TARGET_ESP8266)
#include <ESP8266WiFi.h>
#include <WiFiClient.h>
#include <time.h>
#else
#include <WiFi.h>
#include <WiFiClient.h>
#include <time.h>
#endif

#include "app_runtime.h"
#include "fhs_paths.h"
#include "net/transfer_server.h"
#include "platform/platform_hal.h"
#include "progmem.h"
#include "record_store.h"
#include "i18n_generated.h"
#include "weather_cache.h"
#include "weather_provider.h"

namespace net {

namespace {

services::i18n::StrId weatherSyncErrorStrId(services::WeatherSyncError err) {
    using services::i18n::StrId;
    switch (err) {
        case services::WeatherSyncError::kDisabled: return StrId::kWeatherErrDisabled;
        case services::WeatherSyncError::kMissingConfig: return StrId::kWeatherErrMissingConfig;
        case services::WeatherSyncError::kHttpsUnsupported: return StrId::kWeatherErrHttps;
        case services::WeatherSyncError::kNoWifiCreds: return StrId::kWeatherErrNoWifi;
        case services::WeatherSyncError::kWifiTimeout: return StrId::kWeatherErrWifiTimeout;
        case services::WeatherSyncError::kHttpConnect: return StrId::kWeatherErrHttpConnect;
        case services::WeatherSyncError::kHttpStatus: return StrId::kWeatherErrHttpStatus;
        case services::WeatherSyncError::kHttpTimeout: return StrId::kWeatherErrHttpTimeout;
        case services::WeatherSyncError::kResponseTooLarge: return StrId::kWeatherErrTooLarge;
        case services::WeatherSyncError::kParseFailed: return StrId::kWeatherErrParse;
        case services::WeatherSyncError::kStorageFailed: return StrId::kWeatherErrStorage;
        case services::WeatherSyncError::kCanceled: return StrId::kWeatherErrCanceled;
        default: return StrId::kWeatherErrHttpConnect;
    }
}

const char* weatherSyncErrorText(const runtime::AppRuntime& rt, services::WeatherSyncError err) {
    const auto lang = services::i18n::langFromConfig(rt.config().locale);
    return services::i18n::tr(lang, weatherSyncErrorStrId(err));
}

}  // namespace

namespace {

constexpr uint32_t kWifiConnectTimeoutMs = 15000u;
constexpr uint32_t kHttpStepTimeoutMs = 10000u;
constexpr uint32_t kSntpIntervalMs = 86400000u;  // 24 hours
constexpr uint32_t kUnixEpoch2020 = 1577836800u;
constexpr size_t kMaxHttpBodyBytes = 2048u;

enum class Phase : uint8_t {
    kIdle = 0,
    kWifiConnecting = 1,
    kStepStart = 2,
    kReadHeaders = 3,
    kReadBody = 4,
};

struct SyncSession {
    WiFiClient client;
    services::WeatherSnapshot staged = services::WeatherSnapshot::empty();
    char body[kMaxHttpBodyBytes + 1u]{};
    size_t bodyLen = 0u;
    char hdrTail[4]{};
    char statusLine[48]{};
    size_t statusLen = 0u;
    bool statusLineDone = false;
    bool statusOk = false;
    uint8_t step = 0u;
    uint8_t stepCount = 1u;
    bool ownsWifi = false;
    bool manual = false;
    bool sntpStarted = false;
};

struct ControllerState {
    SyncSession* session = nullptr;  // Heap-allocated only while syncing; 0 B permanent buffer.
    Phase phase = Phase::kIdle;
    uint32_t deadlineMs = 0u;
    uint32_t lastAttemptMs = 0u;
    uint32_t lastSntpMs = 0u;
    bool hasAttempted = false;
    bool manualPending = false;
    bool autoPending = false;
};

ControllerState gSync{};

void releaseSession(bool turnOffWifi) {
    if (gSync.session) {
        gSync.session->client.stop();
        const bool shouldOff = turnOffWifi && gSync.session->ownsWifi && !transferActive();
        delete gSync.session;
        gSync.session = nullptr;
        if (shouldOff) {
            WiFi.disconnect(true);
            WiFi.mode(WIFI_OFF);
        }
    }
    gSync.phase = Phase::kIdle;
}

void pollOpportunisticSntp(runtime::AppRuntime& rt, uint32_t nowMs) {
    if (!gSync.session || !gSync.session->sntpStarted) return;
    const time_t nowEpoch = ::time(nullptr);
    if (nowEpoch >= static_cast<time_t>(kUnixEpoch2020)) {
        const uint32_t utcSec = static_cast<uint32_t>(nowEpoch - static_cast<time_t>(kUnixEpoch2020));
        if (rt.syncUtcSeconds(utcSec)) {
            rt.mutableState().timeValid = true;
            rt.mutableState().utcSeconds = utcSec;
            gSync.lastSntpMs = nowMs;
            gSync.session->sntpStarted = false;
        }
    }
}

void startOpportunisticSntp(const runtime::AppRuntime& rt) {
    if (!gSync.session || !gSync.session->ownsWifi) return;
    const auto& cfg = rt.config();
    if (!cfg.autoTimeSyncEnabled) return;
    const bool needSntp = !rt.state().timeValid || gSync.lastSntpMs == 0u ||
                          (rt.state().nowMs - gSync.lastSntpMs) >= kSntpIntervalMs;
    if (!needSntp) return;
    const char* server = cfg.ntpServer[0] ? cfg.ntpServer : nullptr;
    if (server) {
        ::configTime(0, 0, server);
    } else {
        char srv1[16];
        INKSLIP_PGM_STRNCPY(srv1, INKSLIP_PSTR("pool.ntp.org"), sizeof(srv1) - 1u);
        srv1[sizeof(srv1) - 1u] = '\0';
        ::configTime(0, 0, srv1);
    }
    gSync.session->sntpStarted = true;
}

void finishFailure(runtime::AppRuntime& rt, services::WeatherSyncError err, uint32_t nowMs) {
    const bool manual = gSync.session && gSync.session->manual;
    releaseSession(true);
    auto& ws = rt.mutableState().weatherSync;
    ws.state = services::WeatherSyncState::kError;
    ws.error = err;
    gSync.lastAttemptMs = nowMs;
    if (rt.state().timeValid) ws.lastAttemptUtcSec = rt.state().utcSeconds;
    if (ws.consecutiveFailures < 255u) ++ws.consecutiveFailures;
    gSync.hasAttempted = true;
    rt.notifyWeatherUpdated();
    if (manual) {
        rt.compositor().showToast(weatherSyncErrorText(rt, err), nowMs, 2600u);
    }
}

void finishSuccess(runtime::AppRuntime& rt, uint32_t nowMs) {
    if (!gSync.session) {
        gSync.phase = Phase::kIdle;
        return;
    }
    pollOpportunisticSntp(rt, nowMs);
    const bool manual = gSync.session->manual;
    const uint32_t utcSec = rt.state().timeValid ? rt.state().utcSeconds : 0u;
    if (!services::finalizeSyncedWeather(gSync.session->staged, utcSec)) {
        finishFailure(rt, services::WeatherSyncError::kParseFailed, nowMs);
        return;
    }
    if (!rt.vfs()) {
        finishFailure(rt, services::WeatherSyncError::kStorageFailed, nowMs);
        return;
    }
    vfs::VfsRecordStore store(*rt.vfs(), vfs::kWeatherStatePath);
    if (!services::WeatherStore::save(store, gSync.session->staged)) {
        finishFailure(rt, services::WeatherSyncError::kStorageFailed, nowMs);
        return;
    }
    rt.mutableState().weather = gSync.session->staged;
    releaseSession(true);

    auto& ws = rt.mutableState().weatherSync;
    ws.state = services::WeatherSyncState::kOk;
    ws.error = services::WeatherSyncError::kNone;
    gSync.lastAttemptMs = nowMs;
    ws.consecutiveFailures = 0u;
    if (utcSec != 0u) {
        ws.lastAttemptUtcSec = utcSec;
        ws.lastSuccessUtcSec = utcSec;
    }
    gSync.hasAttempted = true;
    rt.notifyWeatherUpdated();
    if (manual) {
        const auto lang = services::i18n::langFromConfig(rt.config().locale);
        rt.compositor().showToast(services::i18n::tr(lang, services::i18n::StrId::kWeatherManualSynced),
                                  nowMs, 2200u);
    }
}

bool beginSession(runtime::AppRuntime& rt, bool manual, uint32_t nowMs) {
    const auto& cfg = rt.config();
    const auto provider = static_cast<services::WeatherProvider>(cfg.weatherProvider);

    // Pre-validate request parameters before touching the Wi-Fi radio.
    services::HttpRequestSpec checkReq;
    services::WeatherSyncError err = services::WeatherSyncError::kNone;
    if (!services::buildWeatherRequest(provider, cfg.weatherLocation, cfg.weatherApiKey, 0u,
                                       checkReq, err)) {
        auto& ws = rt.mutableState().weatherSync;
        ws.state = services::WeatherSyncState::kError;
        ws.error = err;
        gSync.lastAttemptMs = nowMs;
        if (rt.state().timeValid) ws.lastAttemptUtcSec = rt.state().utcSeconds;
        if (!manual && ws.consecutiveFailures < 255u) ++ws.consecutiveFailures;
        gSync.hasAttempted = true;
        rt.notifyWeatherUpdated();
        if (manual) {
            rt.compositor().showToast(weatherSyncErrorText(rt, err), nowMs, 2600u);
        }
        return false;
    }

    const bool reuseTransferSta = transferActive();
    if (reuseTransferSta) {
        if (WiFi.status() != WL_CONNECTED || WiFi.getMode() != WIFI_STA) {
            if (manual) {
                auto& ws = rt.mutableState().weatherSync;
                ws.state = services::WeatherSyncState::kError;
                ws.error = services::WeatherSyncError::kNoWifiCreds;
                gSync.lastAttemptMs = nowMs;
                rt.notifyWeatherUpdated();
                rt.compositor().showToast(weatherSyncErrorText(rt, services::WeatherSyncError::kNoWifiCreds), nowMs, 2600u);
            }
            return false;
        }
    } else if (cfg.wifiSsid[0] == '\0') {
        auto& ws = rt.mutableState().weatherSync;
        ws.state = services::WeatherSyncState::kError;
        ws.error = services::WeatherSyncError::kNoWifiCreds;
        gSync.lastAttemptMs = nowMs;
        if (!manual && ws.consecutiveFailures < 255u) ++ws.consecutiveFailures;
        gSync.hasAttempted = true;
        rt.notifyWeatherUpdated();
        if (manual) {
            rt.compositor().showToast(weatherSyncErrorText(rt, services::WeatherSyncError::kNoWifiCreds), nowMs, 2600u);
        }
        return false;
    }

    SyncSession* s = new (std::nothrow) SyncSession();
    if (!s) {
        finishFailure(rt, services::WeatherSyncError::kHttpConnect, nowMs);
        return false;
    }
    s->staged = services::WeatherSnapshot::empty();
    s->staged.humidityPct = 0xFFu;
    s->step = 0u;
    s->stepCount = services::weatherProviderStepCount(provider);
    s->ownsWifi = !reuseTransferSta;
    s->manual = manual;
    gSync.session = s;

    auto& ws = rt.mutableState().weatherSync;
    ws.state = services::WeatherSyncState::kSyncing;
    ws.error = services::WeatherSyncError::kNone;
    gSync.lastAttemptMs = nowMs;
    if (rt.state().timeValid) ws.lastAttemptUtcSec = rt.state().utcSeconds;
    if (manual) ws.consecutiveFailures = 0u;
    rt.notifyWeatherUpdated();

    if (reuseTransferSta) {
        gSync.phase = Phase::kStepStart;
        gSync.deadlineMs = nowMs + kHttpStepTimeoutMs;
    } else {
        WiFi.persistent(false);
        WiFi.mode(WIFI_STA);
        WiFi.begin(cfg.wifiSsid, cfg.wifiPassword);
        gSync.phase = Phase::kWifiConnecting;
        gSync.deadlineMs = nowMs + kWifiConnectTimeoutMs;
    }
    return true;
}

bool startHttpStep(runtime::AppRuntime& rt, uint32_t nowMs) {
    SyncSession* s = gSync.session;
    if (!s) return false;
    const auto& cfg = rt.config();
    const auto provider = static_cast<services::WeatherProvider>(cfg.weatherProvider);
    services::HttpRequestSpec req;
    services::WeatherSyncError err = services::WeatherSyncError::kNone;
    if (!services::buildWeatherRequest(provider, cfg.weatherLocation, cfg.weatherApiKey,
                                       s->step, req, err)) {
        finishFailure(rt, err, nowMs);
        return false;
    }

    s->client.stop();
    s->client.setTimeout(3000u);
    if (!s->client.connect(req.host, req.port)) {
        finishFailure(rt, services::WeatherSyncError::kHttpConnect, nowMs);
        return false;
    }

    // Use HTTP/1.0 + identity encoding to avoid chunked framing and gzip overhead on ESP8266.
    s->client.print(F("GET "));
    s->client.print(req.path);
    s->client.print(F(" HTTP/1.0\r\nHost: "));
    s->client.print(req.host);
    s->client.print(F("\r\nUser-Agent: InkSlip/2\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n"));

    s->bodyLen = 0u;
    s->body[0] = '\0';
    std::memset(s->hdrTail, 0, sizeof(s->hdrTail));
    s->statusLen = 0u;
    s->statusLine[0] = '\0';
    s->statusLineDone = false;
    s->statusOk = false;
    gSync.phase = Phase::kReadHeaders;
    gSync.deadlineMs = nowMs + kHttpStepTimeoutMs;
    return true;
}

bool parseCompletedStep(runtime::AppRuntime& rt, uint32_t nowMs) {
    SyncSession* s = gSync.session;
    if (!s) return false;
    const auto provider = static_cast<services::WeatherProvider>(rt.config().weatherProvider);
    bool ok = false;
    if (provider == services::WeatherProvider::kSeniverse) {
        ok = (s->step == 0u) ? services::parseSeniverseNow(s->body, s->staged)
                             : services::parseSeniverseDaily(s->body, s->staged);
    } else if (provider == services::WeatherProvider::kAmap) {
        ok = (s->step == 0u) ? services::parseAmapLive(s->body, s->staged)
                             : services::parseAmapForecast(s->body, s->staged);
    } else if (provider == services::WeatherProvider::kCustomHttp) {
        const uint32_t utcSec = rt.state().timeValid ? rt.state().utcSeconds : 0u;
        ok = services::parseCustomHttpWeather(s->body, utcSec, s->staged);
    }
    if (!ok) {
        finishFailure(rt, services::WeatherSyncError::kParseFailed, nowMs);
        return false;
    }
    if (s->step + 1u < s->stepCount) {
        ++s->step;
        gSync.phase = Phase::kStepStart;
        return true;
    }
    finishSuccess(rt, nowMs);
    return true;
}

bool shouldAutoSync(const runtime::AppRuntime& rt, uint32_t nowMs) {
    const auto& cfg = rt.config();
    if (!cfg.weatherSyncEnabled) return false;
    const auto* top = rt.topScreen();
    const bool inDesk = top && (top->appId() == core::AppId::kWeather ||
                                top->appId() == core::AppId::kClock);
    const bool inTransferSta = transferActive() && WiFi.status() == WL_CONNECTED &&
                               WiFi.getMode() == WIFI_STA;
    if (!inDesk && !inTransferSta) return false;

    const auto& st = rt.state();
    const auto& ws = st.weatherSync;
    if (!gSync.hasAttempted) {
        if (!st.weather.hasData()) return true;
        if (st.timeValid && st.weather.isStale(st.utcSeconds)) return true;
        if (inTransferSta && st.timeValid &&
            st.weather.isStale(st.utcSeconds, static_cast<uint32_t>(cfg.weatherSyncMinutes) * 60u)) {
            return true;
        }
        return false;
    }
    const uint32_t delayMs = services::weatherSyncRetryDelayMs(cfg.weatherSyncMinutes,
                                                               ws.consecutiveFailures);
    return (nowMs - gSync.lastAttemptMs) >= delayMs;
}

}  // namespace

void requestWeatherSync(runtime::AppRuntime& rt, bool manual, uint32_t /*nowMs*/) {
    if (manual) {
        gSync.manualPending = true;
    } else {
        gSync.autoPending = true;
    }
    (void)rt;
}

void abortWeatherSync(runtime::AppRuntime& rt) {
    gSync.manualPending = false;
    gSync.autoPending = false;
    if (gSync.phase == Phase::kIdle && !gSync.session) return;
    releaseSession(true);
    auto& ws = rt.mutableState().weatherSync;
    if (ws.state == services::WeatherSyncState::kSyncing) {
        ws.state = services::WeatherSyncState::kError;
        ws.error = services::WeatherSyncError::kCanceled;
        rt.notifyWeatherUpdated();
    }
}

bool weatherSyncActive() { return gSync.phase != Phase::kIdle || gSync.session != nullptr; }

void tickWeatherSync(runtime::AppRuntime& rt, uint32_t nowMs) {
    if (gSync.phase == Phase::kIdle) {
        if (gSync.manualPending) {
            gSync.manualPending = false;
            gSync.autoPending = false;
            (void)beginSession(rt, true, nowMs);
        } else if (gSync.autoPending || shouldAutoSync(rt, nowMs)) {
            gSync.autoPending = false;
            (void)beginSession(rt, false, nowMs);
        }
        return;
    }

    SyncSession* s = gSync.session;
    if (!s) {
        gSync.phase = Phase::kIdle;
        return;
    }

    if (gSync.phase == Phase::kWifiConnecting) {
        if (WiFi.status() == WL_CONNECTED) {
            startOpportunisticSntp(rt);
            gSync.phase = Phase::kStepStart;
            gSync.deadlineMs = nowMs + kHttpStepTimeoutMs;
            return;
        }
        if (static_cast<int32_t>(nowMs - gSync.deadlineMs) >= 0) {
            finishFailure(rt, services::WeatherSyncError::kWifiTimeout, nowMs);
        }
        return;
    }

    pollOpportunisticSntp(rt, nowMs);

    if (gSync.phase == Phase::kStepStart) {
        (void)startHttpStep(rt, nowMs);
        return;
    }

    // Read headers or body cooperatively (bounded per loop iteration).
    if (gSync.phase == Phase::kReadHeaders) {
        int budget = 256;
        while (budget-- > 0 && s->client.available() > 0) {
            const int ch = s->client.read();
            if (ch < 0) break;
            const char c = static_cast<char>(ch);
            if (!s->statusLineDone) {
                if (c == '\n') {
                    s->statusLineDone = true;
                    s->statusOk = (INKSLIP_PGM_STRSTR(s->statusLine, INKSLIP_PSTR(" 200")) != nullptr);
                } else if (c != '\r' && s->statusLen + 1u < sizeof(s->statusLine)) {
                    s->statusLine[s->statusLen++] = c;
                    s->statusLine[s->statusLen] = '\0';
                }
            }
            s->hdrTail[0] = s->hdrTail[1];
            s->hdrTail[1] = s->hdrTail[2];
            s->hdrTail[2] = s->hdrTail[3];
            s->hdrTail[3] = c;
            if (s->hdrTail[0] == '\r' && s->hdrTail[1] == '\n' &&
                s->hdrTail[2] == '\r' && s->hdrTail[3] == '\n') {
                if (!s->statusOk) {
                    finishFailure(rt, services::WeatherSyncError::kHttpStatus, nowMs);
                    return;
                }
                gSync.phase = Phase::kReadBody;
                break;
            }
        }
        if (gSync.phase == Phase::kReadHeaders) {
            if (!s->client.connected() && s->client.available() == 0) {
                finishFailure(rt, services::WeatherSyncError::kHttpStatus, nowMs);
            } else if (static_cast<int32_t>(nowMs - gSync.deadlineMs) >= 0) {
                finishFailure(rt, services::WeatherSyncError::kHttpTimeout, nowMs);
            }
        }
        return;
    }

    if (gSync.phase == Phase::kReadBody) {
        int budget = 512;
        while (budget-- > 0 && s->client.available() > 0) {
            const int ch = s->client.read();
            if (ch < 0) break;
            if (s->bodyLen >= kMaxHttpBodyBytes) {
                finishFailure(rt, services::WeatherSyncError::kResponseTooLarge, nowMs);
                return;
            }
            s->body[s->bodyLen++] = static_cast<char>(ch);
            s->body[s->bodyLen] = '\0';
        }
        if (!s->client.connected() && s->client.available() == 0) {
            (void)parseCompletedStep(rt, nowMs);
            return;
        }
        if (static_cast<int32_t>(nowMs - gSync.deadlineMs) >= 0) {
            finishFailure(rt, services::WeatherSyncError::kHttpTimeout, nowMs);
        }
    }
}

}  // namespace net

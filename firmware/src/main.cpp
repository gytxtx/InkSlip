#include "app_controller.h"
#include "app_info.h"
#include "auto_turn.h"
#include "board_config.h"
#include "bookmark_store.h"
#include "builtin_fusion_font.h"
#include "canvas.h"
#include "chapter_scanner.h"
#include "config_store.h"
#include "font_renderer.h"
#include "font_resolver.h"
#include "input_state_machine.h"
#include "lunar_calendar.h"
#include "platform/platform_hal.h"
#include "reader_engine.h"
#include "reading_stats.h"
#include "refresh_scheduler.h"
#include "sleep_note.h"
#include "stream_if.h"
#include "stream_rfnt_font.h"
#include "telemetry.h"
#include "weather_cache.h"

namespace {

gfx::BuiltinFusionFont g_builtinFont;
gfx::FontRenderer g_uiFont(&g_builtinFont);

class LocalizedSampleStream : public hal::IReadStream {
public:
    void setLang(ui::Lang lang) { lang_ = lang; }
    ui::Lang lang() const { return lang_; }

    uint32_t size() const override {
        size_t len = 0u;
        (void)ui::sampleBookBodyRaw(lang_, &len);
        return static_cast<uint32_t>(len);
    }

    size_t readAt(uint32_t offset, uint8_t* dst, size_t len) const override {
        return ui::readSampleBookBody(lang_, offset, dst, len);
    }

private:
    ui::Lang lang_ = ui::Lang::kZhCn;
};

void formatLunarLocalized(ui::Lang lang, const services::LunarDate& lunar, char* out, size_t cap) {
    if (!out || cap == 0u) return;
    if (!ui::localeShowLunar(lang) || !lunar.valid) {
        out[0] = '\0';
        return;
    }
    const auto festId = services::lunarFestivalOf(lunar);
    const char* festName = nullptr;
    if (festId != services::LunarFestivalId::kNone) {
        const auto festEnum = static_cast<ui::LunarFestival>(static_cast<uint8_t>(festId) - 1u);
        festName = ui::lunarFestivalName(lang, festEnum);
    }
    services::formatLunarWith(lunar, out, cap,
                              ui::lunarLeapPrefix(lang),
                              festName,
                              ui::lunarMonthName(lang, lunar.month),
                              ui::lunarDayName(lang, lunar.day));
}

}  // namespace

#if INKSLIP_TARGET_EMBEDDED
#include <cstdio>
#include <cstring>

#include "drivers/bus_manager.h"
#include "drivers/epd_driver.h"
#include "drivers/fs_storage.h"
#include "drivers/input_driver.h"
#include "drivers/sd_library.h"
#include "drivers/sensor_driver.h"
#include "drivers/web_service.h"

static gfx::Canvas g_canvas;
static gfx::StreamRfntFont g_extFont;
static gfx::FontRenderer g_font(&g_builtinFont);
static bool g_extFontLoaded = false;
static char g_loadedFontName[32] = "";
static display_sched::RefreshScheduler g_refresh;
static LocalizedSampleStream g_sampleStream;
static bool g_usingSampleBook = false;
static reader::ReaderEngine g_reader(g_font);
static reader::ChapterScanner g_chapters;
static reader::BookmarkStore g_bookmarks;
static ui::AppController g_app(g_canvas, g_font, g_refresh, &g_uiFont);

static drivers::BusManager g_bus;
static drivers::InputDriver g_inputDriver(g_bus);
static drivers::EpdDriver g_epd(g_bus);
static drivers::SensorDriver g_sensors(g_bus);
static drivers::StorageManager g_storage(g_bus);
static drivers::FsBookLibrary g_library(g_bus, g_storage);
static drivers::FsReadStream g_fontStream;
static drivers::LittleFsIndexStore g_cfgStore("/config/reader.cfg");
static drivers::LittleFsIndexStore g_weatherStore("/config/weather.bin");
static drivers::LittleFsIndexStore g_sleepNoteStore("/config/slip.bin");
static drivers::LittleFsIndexStore g_sleepWallStore("/config/sleep.bin");
static services::ReaderConfig g_cfg{};
static services::WeatherSnapshot g_weather{};
static services::SleepNote g_sleepNote{};
static services::IndoorRangeTracker g_indoorRange;
static services::ReadingStats g_readingStats;
static services::AutoTurnController g_autoTurn;
static telemetry::Clock g_clock;
static telemetry::BatteryFilter g_batteryFilter;
static drivers::WebTransferService g_web(g_bus, g_storage, g_library, g_sensors, g_clock, g_cfg, g_cfgStore);
static uint8_t g_lastBatPct = 0;
static uint8_t g_shownBatPct = 0;
static uint32_t g_lastActivityMs = 0;
static uint32_t g_lastBatteryMs = 0;
static constexpr uint32_t kSensorIntervalMs = 30000u;
static uint32_t g_lastTelemetryMs = 0;
static uint32_t g_lastClockTickMs = 0;
static uint32_t g_lastFullRefreshMs = 0;
static uint32_t g_lastBgWorkMs = 0;
static telemetry::ClockText g_clockText;
static char g_lunarStr[24] = "";
static char g_tempStr[12] = "--.-C";
static char g_humiStr[12] = "--.-%";
static char g_indoorRangeStr[40] = "";
static char g_outdoorSummary[32] = "--";
static char g_outdoorDetail[64] = "";
static char g_outdoorTempStr[12] = "";
static char g_outdoorCondStr[24] = "";
static char g_outdoorExtraStr[28] = "";
static char g_forecastStr[3][56]{};
static char g_forecastLabelStr[3][16]{};
static char g_forecastCondStr[3][20]{};
static char g_forecastRangeStr[3][16]{};
static char g_sessionDurStr[16] = "";
static char g_clockSourceStr[12] = "--";

static ui::Lang activeLang() {
    return ui::langFromLocale(g_cfg.localeCode());
}

static void updateWeatherStrings() {
    const ui::Lang lang = activeLang();
    const uint32_t nowUtc = g_clock.valid() ? g_clock.now().seconds() : 0u;
    const bool stale = g_weather.isStale(nowUtc);
    const char* resolvedCond = (g_weather.condCode != 0u)
                                   ? ui::weatherConditionName(lang, g_weather.condCode)
                                   : g_weather.condition;
    if (!resolvedCond || resolvedCond[0] == '\0') resolvedCond = g_weather.condition;
    std::snprintf(g_outdoorCondStr, sizeof(g_outdoorCondStr), "%s",
                  g_weather.hasData() ? resolvedCond : "");
    services::WeatherStore::formatSummary(g_weather, g_outdoorSummary, sizeof(g_outdoorSummary),
                                          stale, g_outdoorCondStr);
    if (g_weather.hasData()) {
        services::WeatherStore::formatDetail(g_weather, g_outdoorDetail, sizeof(g_outdoorDetail),
                                             stale, g_outdoorCondStr);
        const int whole = static_cast<int>(g_weather.tempTenths / 10);
        const int frac = static_cast<int>(g_weather.tempTenths >= 0 ? (g_weather.tempTenths % 10)
                                                                    : (-(g_weather.tempTenths % 10)));
        if (frac == 0) {
            std::snprintf(g_outdoorTempStr, sizeof(g_outdoorTempStr), "%dC", whole);
        } else {
            std::snprintf(g_outdoorTempStr, sizeof(g_outdoorTempStr), "%d.%dC", whole, frac);
        }
        if (g_weather.minTenths != services::WeatherSnapshot::kTempUnset &&
            g_weather.maxTenths != services::WeatherSnapshot::kTempUnset) {
            if (g_weather.humidityPct <= 100u) {
                std::snprintf(g_outdoorExtraStr, sizeof(g_outdoorExtraStr), "%d~%dC %u%%",
                              static_cast<int>(g_weather.minTenths / 10),
                              static_cast<int>(g_weather.maxTenths / 10),
                              static_cast<unsigned>(g_weather.humidityPct));
            } else {
                std::snprintf(g_outdoorExtraStr, sizeof(g_outdoorExtraStr), "%d~%dC",
                              static_cast<int>(g_weather.minTenths / 10),
                              static_cast<int>(g_weather.maxTenths / 10));
            }
        } else if (g_weather.humidityPct <= 100u) {
            std::snprintf(g_outdoorExtraStr, sizeof(g_outdoorExtraStr),
                          ui::tr(lang, ui::StrId::kWeatherHumiFmt),
                          static_cast<unsigned>(g_weather.humidityPct));
        } else {
            g_outdoorExtraStr[0] = '\0';
        }
    } else {
        g_outdoorDetail[0] = '\0';
        g_outdoorTempStr[0] = '\0';
        g_outdoorCondStr[0] = '\0';
        g_outdoorExtraStr[0] = '\0';
    }
    for (uint8_t i = 0; i < 3; ++i) {
        const bool hasDay = i < g_weather.forecastCount &&
                            (g_weather.days[i].label[0] != '\0' || g_weather.dayLabelSlots[i] != 0u);
        if (hasDay) {
            const char* lbl = (g_weather.dayLabelSlots[i] != 0u)
                                  ? ui::weatherDaySlotName(lang, g_weather.dayLabelSlots[i])
                                  : g_weather.days[i].label;
            if (!lbl || lbl[0] == '\0') lbl = g_weather.days[i].label;
            const char* cnd = (g_weather.dayCondCodes[i] != 0u)
                                  ? ui::weatherConditionName(lang, g_weather.dayCondCodes[i])
                                  : g_weather.days[i].cond;
            if (!cnd || cnd[0] == '\0') cnd = g_weather.days[i].cond;
            std::snprintf(g_forecastLabelStr[i], sizeof(g_forecastLabelStr[i]), "%s", lbl);
            std::snprintf(g_forecastCondStr[i], sizeof(g_forecastCondStr[i]), "%s", cnd);
            std::snprintf(g_forecastStr[i], sizeof(g_forecastStr[i]), "%.15s  %.19s  %d~%dC",
                          g_forecastLabelStr[i], g_forecastCondStr[i],
                          static_cast<int>(g_weather.days[i].lowC),
                          static_cast<int>(g_weather.days[i].highC));
            std::snprintf(g_forecastRangeStr[i], sizeof(g_forecastRangeStr[i]), "%d/%dC",
                          static_cast<int>(g_weather.days[i].lowC),
                          static_cast<int>(g_weather.days[i].highC));
        } else {
            g_forecastStr[i][0] = '\0';
            g_forecastLabelStr[i][0] = '\0';
            g_forecastCondStr[i][0] = '\0';
            g_forecastRangeStr[i][0] = '\0';
        }
    }
}

static bool updateClockStrings() {
    g_clock.advance(platform::millisNow());
    const ui::Lang lang = activeLang();
    const char* wdLabel = nullptr;
    char nextLunar[sizeof(g_lunarStr)] = "";
    if (g_clock.valid()) {
        const auto local = telemetry::shifted(g_clock.now(), g_cfg.utcOffsetMinutes);
        wdLabel = ui::weekdayName(lang, local.weekday());
        const auto lunar = services::gregorianToLunar(local);
        formatLunarLocalized(lang, lunar, nextLunar, sizeof(nextLunar));
    }
    const bool changed = g_clockText.update(g_clock.now(), g_cfg.utcOffsetMinutes, wdLabel);
    const bool lunarChanged = std::strcmp(nextLunar, g_lunarStr) != 0;
    if (lunarChanged) std::strcpy(g_lunarStr, nextLunar);
    return changed || lunarChanged;
}

static void pushTelemetryToApp() {
    const ui::Lang lang = activeLang();
    g_readingStats.formatDurationWith(g_sessionDurStr, sizeof(g_sessionDurStr),
                                      ui::durationMinutesFmt(lang),
                                      ui::durationHoursMinutesFmt(lang));
    std::snprintf(g_clockSourceStr, sizeof(g_clockSourceStr), "%s",
                  g_clock.onRtc() ? "RTC" : (g_clock.valid() ? ui::tr(lang, ui::StrId::kClockSourceSw) : "--"));
    ui::SystemTelemetry tel{};
    tel.batteryPct = g_lastBatPct;
    tel.timeText = g_clockText.time;
    tel.dateText = g_clockText.date;
    tel.lunarText = g_lunarStr;
    tel.clockSource = g_clockSourceStr;
    tel.outdoorWeather = g_outdoorSummary;
    tel.outdoorDetail = g_outdoorDetail;
    tel.outdoorTemp = g_outdoorTempStr;
    tel.outdoorCond = g_outdoorCondStr;
    tel.outdoorCondCode = g_weather.hasData() ? g_weather.condCode : 0u;
    tel.outdoorCity = g_weather.hasData() ? g_weather.city : "";
    tel.outdoorExtra = g_outdoorExtraStr;
    for (int i = 0; i < 3; ++i) {
        tel.forecastLines[i] = g_forecastStr[i];
        if (i < g_weather.forecastCount && g_forecastLabelStr[i][0] != '\0') {
            tel.forecastDays[i] = {g_forecastLabelStr[i], g_forecastCondStr[i],
                                   g_forecastRangeStr[i], g_weather.dayCondCodes[i]};
        }
    }
    tel.indoorTemp = g_tempStr;
    tel.indoorHumi = g_humiStr;
    tel.indoorRange = g_indoorRangeStr;
    tel.sessionTimeText = g_sessionDurStr;
    tel.ipAddress = g_web.ipString();
    tel.wifiSsid = g_web.ssid();
    tel.hotspotKey = g_web.hotspotKey();
    tel.webPassword = g_web.password();
    tel.sdDiag = g_storage.sdDiagText();
    tel.freeHeapBytes = platform::freeHeapBytes();
    tel.sdReady = g_storage.isSdReady();
    tel.externalFontLoaded = g_extFontLoaded;
    tel.loadedFontName = g_loadedFontName;
    g_app.setTelemetry(tel);
}

static bool tryOpenFontFile(const char* candidatePath) {
    if (!candidatePath || candidatePath[0] == '\0') return false;
    if (g_storage.isSdReady() && g_fontStream.open(g_storage.sdFs(), candidatePath, &g_bus, true)) {
        if (g_extFont.open(&g_fontStream)) return true;
        g_fontStream.close();
    }
    if (g_storage.isLittleFsReady() && g_fontStream.open(g_storage.internalFs(), candidatePath)) {
        if (g_extFont.open(&g_fontStream)) return true;
        g_fontStream.close();
    }
    return false;
}

static bool loadActiveFont() {
    g_extFont.close();
    g_fontStream.close();
    char candidates[4][64]{};
    uint8_t targetPx = gfx::BuiltinFusionFont::kPixelSize;
    const uint8_t count = services::resolveFontCandidates(
        g_cfg.activeFontPath, g_cfg.fontPixelSize, candidates, targetPx);

    const char* loadedPath = nullptr;
    for (uint8_t i = 0; i < count; ++i) {
        if (tryOpenFontFile(candidates[i])) {
            loadedPath = candidates[i];
            break;
        }
    }

    if (loadedPath) {
        g_font.setChain(&g_extFont, &g_builtinFont);
        g_font.setTargetPixelSize(targetPx);
        g_extFontLoaded = true;
        const char* slash = std::strrchr(loadedPath, '/');
        const char* base = slash ? (slash + 1) : loadedPath;
        std::snprintf(g_loadedFontName, sizeof(g_loadedFontName), "%.*s",
                      static_cast<int>(sizeof(g_loadedFontName) - 1), base);
        Serial.printf("[FONT] Loaded %s (%u glyphs, native=%upx, target=%upx)\n",
                      loadedPath,
                      static_cast<unsigned>(g_extFont.glyphCount()),
                      static_cast<unsigned>(g_extFont.pixelSize()),
                      static_cast<unsigned>(targetPx));
        return true;
    }
    g_extFontLoaded = false;
    g_loadedFontName[0] = '\0';
    g_font.setChain(&g_builtinFont);
    g_font.setTargetPixelSize(targetPx);
    Serial.printf("[FONT] UI: Fusion Pixel 12px, built-in reading font: %upx, target=%upx\n",
                  static_cast<unsigned>(g_font.nativePixelSize()), static_cast<unsigned>(targetPx));
    return false;
}

static bool refreshTelemetry() {
    const bool wasRtc = g_clock.onRtc();
    const auto rtc = g_sensors.readRtcReadOnly(g_cfg.rtcChipType);
    g_clock.observe(rtc, platform::millisNow());
    const auto env = g_sensors.readSht30();
    char temp[sizeof(g_tempStr)] = "--.-C";
    char humi[sizeof(g_humiStr)] = "--.-%";
    if (env.valid) {
        std::snprintf(temp, sizeof(temp), "%.1fC", env.tempC);
        std::snprintf(humi, sizeof(humi), "%.1f%%", env.humiPct);
        uint16_t dayKey = 0;
        if (g_clock.valid()) {
            const auto local = telemetry::shifted(g_clock.now(), g_cfg.utcOffsetMinutes);
            dayKey = static_cast<uint16_t>(local.month * 32u + local.day);
        }
        g_indoorRange.observe(dayKey, env.tempC, env.humiPct);
        if (g_indoorRange.hasData()) {
            std::snprintf(g_indoorRangeStr, sizeof(g_indoorRangeStr),
                          "%.1f~%.1fC  %.0f~%.0f%%",
                          g_indoorRange.minTemp(), g_indoorRange.maxTemp(),
                          g_indoorRange.minHumi(), g_indoorRange.maxHumi());
        }
    }
    const bool changed = wasRtc != g_clock.onRtc() ||
                         std::strcmp(temp, g_tempStr) || std::strcmp(humi, g_humiStr);
    std::strcpy(g_tempStr, temp);
    std::strcpy(g_humiStr, humi);
    g_lastTelemetryMs = platform::millisNow();
    Serial.printf("[RTC] status=%u source=%s\n", static_cast<unsigned>(rtc.status),
                  g_clock.onRtc() ? "RTC" : (g_clock.valid() ? "SW" : "unset"));
    return changed;
}

static bool showsTelemetry(ui::PageId page) {
    return page == ui::PageId::kClock || page == ui::PageId::kWeather ||
           page == ui::PageId::kModeSelect;
}

static void bindLocalizedSampleBook() {
    const ui::Lang lang = activeLang();
    g_sampleStream.setLang(lang);
    g_reader.open(&g_sampleStream);
    g_chapters.scanAll(g_sampleStream);
    g_app.bindReader(&g_reader, ui::sampleBookTitle(lang));
    g_usingSampleBook = true;
}

static void refreshSampleBookLocaleIfActive() {
    if (!g_usingSampleBook || g_library.hasActiveBook()) return;
    if (g_sampleStream.lang() != activeLang()) {
        bindLocalizedSampleBook();
    }
}

static void restoreReadingSession() {
    g_reader.setYieldHook([] {
        platform::wdtFeed();
        platform::yieldTask();
    });
    g_app.bindReader(&g_reader);
    if (g_app.resumeLastBook()) {
        g_usingSampleBook = false;
        return;
    }
    // The last book may live on a removed SD card. Do not replace its identity.
    bindLocalizedSampleBook();
}

static void syncWebModeState(ui::RenderResult& res) {
    if (res.activePage == ui::PageId::kTransfer && !g_web.isRunning()) {
        g_web.start(g_lastBatPct);
        updateClockStrings();
        pushTelemetryToApp();
        res = g_app.forceFullRedraw();
    } else if (res.activePage != ui::PageId::kTransfer && g_web.isRunning()) {
        g_web.stop();
        const bool configChanged = g_web.consumeConfigChanged();
        const bool fontChanged = g_web.consumeFontChanged();
        const bool weatherChanged = g_web.consumeWeatherChanged();
        if (configChanged) {
            g_bus.setRightKeyPin(g_cfg.rightKeyPin);
            g_inputDriver.setLockedRightPin(g_cfg.rightKeyPin);
            g_refresh.setPolicy({.fullCleanEveryPages = g_cfg.fullCleanEveryPages});
            g_epd.setInverted(g_cfg.invertDisplay);
            refreshTelemetry();
        }
        if (fontChanged) loadActiveFont();
        if (fontChanged || configChanged) {
            refreshSampleBookLocaleIfActive();
            g_app.applyConfigToReader();
        }
        if (weatherChanged || configChanged) updateWeatherStrings();
        updateClockStrings();
        pushTelemetryToApp();
        res = g_app.forceFullRedraw();
    }
}

static void syncLocalConfigChanges() {
    if (g_app.consumeConfigChanged()) {
        g_bus.setRightKeyPin(g_cfg.rightKeyPin);
        g_inputDriver.setLockedRightPin(g_cfg.rightKeyPin);
        g_refresh.setPolicy({.fullCleanEveryPages = g_cfg.fullCleanEveryPages});
        g_epd.setInverted(g_cfg.invertDisplay);
        refreshSampleBookLocaleIfActive();
        updateClockStrings();
        updateWeatherStrings();
        pushTelemetryToApp();
        if (g_storage.isLittleFsReady()) {
            const bool ok = services::ConfigStore::save(g_cfgStore, g_cfg);
            Serial.printf("[CFG] Saved (%s): clean=%u sleep=%u r2s=%u rtc=%u rpin=%u\n",
                          ok ? "ok" : "fail",
                          static_cast<unsigned>(g_cfg.fullCleanEveryPages),
                          static_cast<unsigned>(g_cfg.autoSleepMinutes),
                          static_cast<unsigned>(g_cfg.rightHold2sAction),
                          static_cast<unsigned>(g_cfg.rtcChipType),
                          static_cast<unsigned>(g_cfg.rightKeyPin));
        }
    }
    if (g_app.consumeTelemetryRefreshRequested()) {
        refreshTelemetry();
        updateClockStrings();
        pushTelemetryToApp();
    }
}

static void enterSafeDeepSleep(ui::SleepReason reason = ui::SleepReason::kManual) {
    platform::setCpuLowPower(false);
    g_web.stop();
    // Indefinite sleep has no known elapsed duration. On reboot only a live
    // RTC or a new sync can establish UTC, never a saved pre-sleep snapshot.
    const bool progressSaved = g_app.saveProgress();
    const bool configSaved = g_storage.isLittleFsReady() && services::ConfigStore::save(g_cfgStore, g_cfg);
    updateClockStrings();
    pushTelemetryToApp();
    const ui::RenderResult sleepRes = g_app.renderSleepScreen(reason, progressSaved && configSaved);
    if (sleepRes.refreshMode != hal::RefreshMode::kNone) {
        g_epd.setInverted(g_app.lastSleepShouldInvert());
        g_epd.flush(g_canvas.data(), g_canvas.width(), g_canvas.height(),
                    sleepRes.refreshMode, sleepRes.dirtyRect);
    }
    g_library.closeActiveBook();
    g_fontStream.close();
    g_storage.unmountSd();
    g_epd.hibernate();
    g_bus.release();
    platform::endSerial();
    platform::enterDeepSleep(board::kPinWakeup, board::kKeyActiveLow);
}

static void flushResult(const ui::RenderResult& res) {
    if (res.refreshMode != hal::RefreshMode::kNone) {
        platform::setCpuLowPower(false);
        g_epd.setInverted(g_cfg.invertDisplay);
        if (res.activePage == ui::PageId::kClock ||
            (res.activePage == ui::PageId::kModeSelect && res.dirtyRect.y == 0))
            g_shownBatPct = g_lastBatPct;
        if (res.refreshMode == hal::RefreshMode::kFullClean) g_lastFullRefreshMs = platform::millisNow();
        const uint32_t t0 = platform::millisNow();
        g_epd.flush(g_canvas.data(), g_canvas.width(), g_canvas.height(),
                    res.refreshMode, res.dirtyRect);
        const uint32_t dt = platform::millisNow() - t0;
        Serial.printf("[EPD] mode=%u dirty=(%d,%d,%dx%d) cost=%ums heap=%u maxblk=%u\n",
                      static_cast<unsigned>(res.refreshMode),
                      res.dirtyRect.x, res.dirtyRect.y, res.dirtyRect.w, res.dirtyRect.h,
                      static_cast<unsigned>(dt),
                      static_cast<unsigned>(platform::freeHeapBytes()),
                      static_cast<unsigned>(platform::maxAllocBlockBytes()));
    }
}

static void commitPageTurns() {
    if (!g_refresh.hasPendingPageDelta()) return;
    const int16_t delta = g_refresh.consumePendingPageDelta();
    const uint32_t absDelta = static_cast<uint32_t>(delta < 0 ? -delta : delta);
    const uint32_t now = platform::millisNow();
    g_readingStats.onPageTurn(now, absDelta);
    g_autoTurn.onManualInteraction(now);
    flushResult(g_app.turnPages(delta));
    syncLocalConfigChanges();
}

static void handleKey(input::InputEvent event) {
    platform::setCpuLowPower(false);
    if (g_app.canQueueTurns() &&
        (event == input::InputEvent::kMidShort || event == input::InputEvent::kRightShort)) {
        g_refresh.enqueuePageDelta(event == input::InputEvent::kMidShort ? -1 : 1, platform::millisNow());
        return;
    }
    commitPageTurns();
    auto res = g_app.handleEvent(event);
    if (g_app.consumeStorageClearRequested()) {
        enterSafeDeepSleep(ui::SleepReason::kStorageClear);
    }
    if (g_app.consumeFontChanged()) {
        loadActiveFont();
        pushTelemetryToApp();
        g_app.applyConfigToReader();
        res = g_app.forceFullRedraw();
    }
    syncLocalConfigChanges();
    syncWebModeState(res);
    if (showsTelemetry(res.activePage) && platform::millisNow() - g_lastTelemetryMs >= kSensorIntervalMs) {
        refreshTelemetry();
        updateClockStrings();
        pushTelemetryToApp();
        res = g_app.forceFullRedraw();
    }
    flushResult(res);
}

void setup() {
    platform::earlyInit();
    platform::initSerial(115200, board::kSerialTxOnly);
    const auto sysInfo = platform::systemInfo();
    Serial.printf("\n=== %s v%s Boot (%s / %s, %uMHz x%u, heap=%u%s) ===\n",
                  app_info::kName, app_info::kVersion,
                  sysInfo.chipName, sysInfo.boardName,
                  static_cast<unsigned>(sysInfo.cpuMhz),
                  static_cast<unsigned>(sysInfo.cpuCores),
                  static_cast<unsigned>(sysInfo.freeHeapBytes),
                  sysInfo.hasPsram ? ", PSRAM" : "");

    g_bus.init(board::kPinKeyRightAuto);

    // Sample before switching SD_CS to an output. Remember the boot shortcut
    // even if a shared button must be released before ADC/SD access.
    const auto bootShortcut = g_inputDriver.sampleBootShortcut();
    float bootVolts = 0.0f;
    if constexpr (board::kHasBatteryAdc) {
        const uint32_t started = platform::millisNow();
        while (!g_sensors.tryReadBattery(bootVolts)) {
            if (platform::millisNow() - started >= 10000u) {
                Serial.println("[BAT] Shared pin busy, cannot verify boot voltage");
                platform::enterDeepSleep(board::kPinWakeup, board::kKeyActiveLow);
            }
            platform::delayMs(25);
        }
        Serial.printf("[BAT] boot=%.3fV (%u%%)\n", bootVolts,
                      static_cast<unsigned>(drivers::SensorDriver::voltageToPercent(bootVolts)));
        if (bootVolts > 0.5f && bootVolts <= board::kBatteryBootMinVolt) {
            Serial.println("[BAT] Low voltage protection -> deepSleep");
            g_bus.release();
            platform::enterDeepSleep(board::kPinWakeup, board::kKeyActiveLow);
        }
    }

    if (g_storage.mountLittleFs()) {
        const bool loaded = services::ConfigStore::load(g_cfgStore, g_cfg);
        (void)services::WeatherStore::load(g_weatherStore, g_weather);
        (void)services::SleepNoteStore::load(g_sleepNoteStore, g_sleepNote);
        Serial.printf("[FS] LittleFS mounted, cfg=%s (rpin=%u)\n",
                      loaded ? "loaded" : "default",
                      static_cast<unsigned>(g_cfg.rightKeyPin));
    } else {
        Serial.println("[FS] LittleFS mount failed (autoFormat disabled)");
    }
    const uint8_t prevRightPin = g_cfg.rightKeyPin;
    const bool forceModeSelect = g_inputDriver.resolveBootShortcut(bootShortcut, g_cfg.rightKeyPin);
    if (g_cfg.rightKeyPin != prevRightPin && g_storage.isLittleFsReady()) {
        services::ConfigStore::save(g_cfgStore, g_cfg);
    }
    g_bus.setRightKeyPin(g_cfg.rightKeyPin);
    g_inputDriver.setLockedRightPin(g_cfg.rightKeyPin);

    const bool sdOk = g_storage.mountSd();
    Serial.printf("[SD] mount=%s (%s)\n", sdOk ? "ok" : "none", g_storage.sdDiagText());

    (void)loadActiveFont();

    g_refresh.setPolicy({.fullCleanEveryPages = g_cfg.fullCleanEveryPages});

    if constexpr (board::kHasBatteryAdc) {
        g_sensors.tryReadBattery(bootVolts, g_cfg.batteryCalMv);
        g_lastBatPct = drivers::SensorDriver::voltageToPercent(bootVolts);
    } else {
        g_lastBatPct = 100u;
    }
    refreshTelemetry();
    updateClockStrings();
    updateWeatherStrings();
    pushTelemetryToApp();
    Serial.printf("[TEL] time=%s date=%s indoor=%s/%s\n",
                  g_clockText.time, g_clockText.date, g_tempStr, g_humiStr);

    g_epd.init();
    g_epd.setInverted(g_cfg.invertDisplay);
    g_app.bindConfig(&g_cfg);
    g_app.bindLibrary(&g_library);
    g_app.bindChapters(&g_chapters);
    g_app.bindBookmarks(&g_bookmarks);
    g_app.bindSleepAssets(&g_sleepNote, &g_sleepWallStore);
    g_web.bindWeather(&g_weather, &g_weatherStore);
    g_web.bindSleepAssets(&g_sleepNote, &g_sleepNoteStore, &g_sleepWallStore);
    g_web.bindDiagnostics(&g_refresh, &g_readingStats, g_tempStr, g_humiStr);
    g_web.bindScreenAndTime(&g_canvas, g_clockText.time, g_clockText.date, g_lunarStr, &g_bookmarks);

    restoreReadingSession();

    const ui::PageId bootPage = (g_cfg.bootToReader() && !forceModeSelect)
                                    ? ui::PageId::kReader
                                    : ui::PageId::kModeSelect;
    const ui::RenderResult bootRes = g_app.init(bootPage);
    flushResult(bootRes);

    g_lastActivityMs = platform::millisNow();
    g_lastBatteryMs = g_lastActivityMs;
    g_lastClockTickMs = g_lastActivityMs;
}

void loop() {
    if (g_web.isRunning()) {
        const bool connecting = g_web.connecting();
        g_web.handleClient();
        if ((connecting && !g_web.connecting()) || g_web.consumeLiveRefreshNeeded()) {
            refreshSampleBookLocaleIfActive();
            updateClockStrings();
            updateWeatherStrings();
            pushTelemetryToApp();
            flushResult(g_app.forceFullRedraw());
        }
        switch (g_web.consumeDeviceAction()) {
            case drivers::WebTransferService::DeviceAction::kFullRefresh:
                pushTelemetryToApp();
                flushResult(g_app.forceFullRedraw());
                break;
            case drivers::WebTransferService::DeviceAction::kExitTransfer:
                g_lastActivityMs = platform::millisNow();
                handleKey(input::InputEvent::kMidHold2s);
                break;
            case drivers::WebTransferService::DeviceAction::kSleep:
                enterSafeDeepSleep(ui::SleepReason::kManual);
                break;
            case drivers::WebTransferService::DeviceAction::kStorageClear:
                enterSafeDeepSleep(ui::SleepReason::kStorageClear);
                break;
            case drivers::WebTransferService::DeviceAction::kReboot:
                g_web.stop();
                g_app.saveProgress();
                g_library.closeActiveBook();
                g_fontStream.close();
                g_storage.unmountSd();
                platform::delayMs(50);
                platform::restart();
                break;
            case drivers::WebTransferService::DeviceAction::kNone:
                break;
        }
    }
    const uint32_t now = platform::millisNow();
    const auto page = g_app.router().current().page;
    const bool bgWorkPending = !g_web.isRunning() &&
                               ((!g_chapters.isComplete() && g_library.activeStream() != nullptr) ||
                                !g_reader.isIndexComplete() ||
                                g_refresh.hasPendingPageDelta());
    const auto powerPlan = ui::computeIdlePowerPlan(
        page, static_cast<uint32_t>(now - g_lastActivityMs),
        g_cfg.lowPowerIdle, g_web.isRunning(), bgWorkPending, false);
    g_app.tickProgress(now);
    syncLocalConfigChanges();
    if (g_web.isRunning() && g_web.idle(now)) {
        g_lastActivityMs = now;
        handleKey(input::InputEvent::kMidHold2s);
    }
    bool batteryChanged = false;
    if constexpr (board::kHasBatteryAdc) {
        float volts = 0;
        if (now - g_lastBatteryMs >= powerPlan.batteryIntervalMs &&
            g_sensors.tryReadBattery(volts, g_cfg.batteryCalMv)) {
            g_lastBatteryMs = now;
            float average;
            if (g_batteryFilter.add(volts, average)) {
                const uint8_t pct = drivers::SensorDriver::voltageToPercent(average);
                batteryChanged = pct != g_lastBatPct;
                g_lastBatPct = pct;
                g_web.setBattery(pct);
                if (average <= board::kBatteryLowSleepVolt) {
                    enterSafeDeepSleep(ui::SleepReason::kLowBattery);
                }
            }
        }
    }

    if (page == ui::PageId::kReader) {
        g_readingStats.onEnterReader(now);
        g_readingStats.tick(now);
    } else {
        g_readingStats.onLeaveReader(now);
    }
    if (g_app.autoTurnSeconds() != g_autoTurn.intervalSeconds()) {
        g_autoTurn.setIntervalSeconds(g_app.autoTurnSeconds(), now);
    }

    const bool visible = showsTelemetry(page);
    const bool sampleDue = visible && now - g_lastTelemetryMs >= powerPlan.sensorIntervalMs;
    if (sampleDue || now - g_lastClockTickMs >= powerPlan.clockTickMs || batteryChanged) {
        g_lastClockTickMs = now;
        const bool sensorsChanged = sampleDue && refreshTelemetry();
        const bool clockChanged = updateClockStrings();
        if (clockChanged) updateWeatherStrings();
        pushTelemetryToApp();
        if (visible && (clockChanged || (sensorsChanged && page != ui::PageId::kModeSelect) ||
                        (sampleDue && g_lastBatPct != g_shownBatPct && page != ui::PageId::kWeather))) {
            flushResult(now - g_lastFullRefreshMs >= 1800000u ?
                        g_app.forceFullRedraw() : g_app.refreshTelemetryPage());
        }
    }

    const auto keys = g_inputDriver.poll(now);
    const bool anyKeyDown = keys.anyKeyDown;
    if (anyKeyDown) {
        g_lastActivityMs = now;
        platform::setCpuLowPower(false);
    }

    if (keys.newlyLockedRightPin != 0u) {
        g_cfg.rightKeyPin = keys.newlyLockedRightPin;
        g_bus.setRightKeyPin(keys.newlyLockedRightPin);
        if (g_storage.isLittleFsReady()) {
            services::ConfigStore::save(g_cfgStore, g_cfg);
        }
        Serial.printf("[KEY] Auto-detected right key on GPIO%u\n",
                      static_cast<unsigned>(keys.newlyLockedRightPin));
    }

    if (keys.midEvent != input::InputEvent::kNone) {
        g_lastActivityMs = now;
        handleKey(keys.midEvent);
    }
    if (keys.rightEvent != input::InputEvent::kNone) {
        g_lastActivityMs = now;
        if (keys.rightEvent == input::InputEvent::kRightHold2s && g_cfg.rightHold2sAction == 0) {
            commitPageTurns();
            enterSafeDeepSleep(ui::SleepReason::kManual);
        }
        handleKey(keys.rightEvent);
    }

    if (!anyKeyDown && g_refresh.pageTurnDue(platform::millisNow())) commitPageTurns();

    if (!g_web.isRunning() && !anyKeyDown && !g_refresh.hasPendingPageDelta()) {
        const bool inReaderBody = g_app.canQueueTurns();
        const bool atEof = g_reader.isOpen() && g_reader.currentLayout().reachedEof;
        if (g_autoTurn.poll(now, inReaderBody, atEof)) {
            g_lastActivityMs = now;
            g_readingStats.onPageTurn(now, 1);
            flushResult(g_app.turnPages(1));
            syncLocalConfigChanges();
        }
    }

    if (!g_web.isRunning()) {
        // Cooperative background indexing & chapter scan only when idle (>=1s) and throttled (400ms)
        if (!anyKeyDown &&
            static_cast<uint32_t>(now - g_lastActivityMs) >= 1000u &&
            static_cast<uint32_t>(now - g_lastBgWorkMs) >= 400u) {
            g_lastBgWorkMs = now;
            if (!g_chapters.isComplete()) {
                const hal::IReadStream* curStream = g_library.activeStream();
                if (curStream) {
                    const uint16_t prevCount = g_chapters.count();
                    g_chapters.scanStep(*curStream, 32768);
                    platform::wdtFeed();
                    if ((g_chapters.count() != prevCount || g_chapters.isComplete()) &&
                        g_app.router().current().page == ui::PageId::kToc) {
                        flushResult(g_app.forceFullRedraw());
                    }
                }
            } else if (!g_reader.isIndexComplete()) {
                g_reader.backgroundIndexStep(8);
                platform::wdtFeed();
            }
        }

        const uint32_t timeout = g_autoTurn.isRunning()
                                     ? 0u
                                     : ui::idleTimeoutMs(g_app.router().current().page, g_cfg.autoSleepMinutes);
        if (timeout && now - g_lastActivityMs >= timeout) enterSafeDeepSleep(ui::SleepReason::kAutoTimeout);
    }

    const auto loopPlan = ui::computeIdlePowerPlan(
        g_app.router().current().page,
        static_cast<uint32_t>(platform::millisNow() - g_lastActivityMs),
        g_cfg.lowPowerIdle, g_web.isRunning(), bgWorkPending, anyKeyDown);
    platform::setCpuLowPower(loopPlan.cpuLowPower);
    platform::delayMs(loopPlan.pollDelayMs);
}

#elif defined(NATIVE_SIM)
#include <cstdio>
#include <cstring>

class FileReadStream : public hal::IReadStream {
public:
    ~FileReadStream() override { close(); }
    bool open(const char* path) {
        close();
        fp_ = std::fopen(path, "rb");
        if (!fp_) return false;
        std::fseek(fp_, 0, SEEK_END);
        const long sz = std::ftell(fp_);
        size_ = (sz > 0) ? static_cast<uint32_t>(sz) : 0u;
        return true;
    }
    void close() {
        if (fp_) {
            std::fclose(fp_);
            fp_ = nullptr;
        }
        size_ = 0;
    }
    uint32_t size() const override { return size_; }
    size_t readAt(uint32_t offset, uint8_t* dst, size_t len) const override {
        if (!fp_ || !dst || offset >= size_ || len == 0) return 0;
        std::fseek(fp_, static_cast<long>(offset), SEEK_SET);
        return std::fread(dst, 1, len, fp_);
    }

private:
    FILE* fp_ = nullptr;
    uint32_t size_ = 0;
};

static const char* refreshModeName(hal::RefreshMode m) {
    switch (m) {
        case hal::RefreshMode::kPartialRect: return "PARTIAL_RECT";
        case hal::RefreshMode::kPartialFull: return "PARTIAL_FULL";
        case hal::RefreshMode::kFullClean:   return "FULL_CLEAN";
        case hal::RefreshMode::kNone:
        default:                             return "NONE";
    }
}

static bool writePbm(const char* path, const gfx::Canvas& canvas) {
    FILE* fp = std::fopen(path, "wb");
    if (!fp) return false;
    std::fprintf(fp, "P4\n%u %u\n", static_cast<unsigned>(canvas.width()), static_cast<unsigned>(canvas.height()));
    const uint8_t* raw = canvas.data();
    for (size_t i = 0; i < canvas.size(); ++i) {
        std::fputc(static_cast<uint8_t>(~raw[i]), fp);
    }
    std::fclose(fp);
    return true;
}

static void emitJsonFrame(const ui::RenderResult& res, const gfx::Canvas& canvas, bool invert = false) {
    static const char kHex[] = "0123456789abcdef";
    std::printf(
        "{\"page\":%u,\"focus\":%u,\"refresh\":\"%s\",\"dirty\":[%d,%d,%d,%d],\"w\":%u,\"h\":%u,\"fb\":\"",
        static_cast<unsigned>(res.activePage),
        static_cast<unsigned>(res.focusIndex),
        refreshModeName(res.refreshMode),
        res.dirtyRect.x, res.dirtyRect.y, res.dirtyRect.w, res.dirtyRect.h,
        static_cast<unsigned>(canvas.width()), static_cast<unsigned>(canvas.height()));
    const uint8_t* raw = canvas.data();
    const uint8_t xorMask = invert ? 0xFFu : 0x00u;
    for (size_t i = 0; i < canvas.size(); ++i) {
        const uint8_t b = static_cast<uint8_t>(raw[i] ^ xorMask);
        std::putchar(kHex[b >> 4]);
        std::putchar(kHex[b & 0x0Fu]);
    }
    std::printf("\"}\n");
    std::fflush(stdout);
}

struct SimClockFixture {
    telemetry::ClockText clock;
    char lunar[24] = "";
    const telemetry::DateTime utc{2026, 12, 19, 17, 45};

    void update(const services::ReaderConfig& config) {
        const ui::Lang lang = ui::langFromLocale(config.localeCode());
        const auto local = telemetry::shifted(utc, config.utcOffsetMinutes);
        clock.update(utc, config.utcOffsetMinutes, ui::weekdayName(lang, local.weekday()));
        const auto l = services::gregorianToLunar(local);
        formatLunarLocalized(lang, l, lunar, sizeof(lunar));
    }

    ui::SystemTelemetry buildTelemetry() const {
        ui::SystemTelemetry demo{};
        demo.timeText = clock.time;
        demo.dateText = clock.date;
        demo.lunarText = lunar;
        demo.wifiSsid = app_info::kApSsid;
        demo.hotspotKey = "K7M3P9W2";
        demo.webPassword = "482916";
        return demo;
    }
};

static int runInteractive(ui::AppController& app, reader::ReaderEngine& engine,
                          const gfx::Canvas& canvas, const services::ReaderConfig& config,
                          SimClockFixture& fixture) {
    fixture.update(config);
    app.setTelemetry(fixture.buildTelemetry());
    ui::RenderResult last = app.init(ui::PageId::kModeSelect);
    emitJsonFrame(last, canvas, config.invertDisplay);

    char line[64];
    while (std::fgets(line, sizeof(line), stdin)) {
        fixture.update(config);
        line[std::strcspn(line, "\r\n")] = '\0';
        line[std::strcspn(line, "\r\n")] = '\0';
        if (std::strcmp(line, "QUIT") == 0) {
            break;
        } else if (std::strcmp(line, "STATE") == 0) {
            emitJsonFrame(last, canvas, config.invertDisplay);
        } else if (std::strcmp(line, "RESET") == 0) {
            last = app.init(ui::PageId::kModeSelect);
            emitJsonFrame(last, canvas, config.invertDisplay);
        } else if (std::strcmp(line, "FULL_CLEAN") == 0) {
            last = app.forceFullRedraw();
            emitJsonFrame(last, canvas, config.invertDisplay);
        } else if (std::strcmp(line, "MID_SHORT") == 0) {
            last = app.handleEvent(input::InputEvent::kMidShort);
            emitJsonFrame(last, canvas, config.invertDisplay);
        } else if (std::strcmp(line, "MID_LONG") == 0) {
            last = app.handleEvent(input::InputEvent::kMidLong);
            emitJsonFrame(last, canvas, config.invertDisplay);
        } else if (std::strcmp(line, "MID_HOLD2S") == 0) {
            last = app.handleEvent(input::InputEvent::kMidHold2s);
            emitJsonFrame(last, canvas, config.invertDisplay);
        } else if (std::strcmp(line, "RIGHT_SHORT") == 0) {
            last = app.handleEvent(input::InputEvent::kRightShort);
            emitJsonFrame(last, canvas, config.invertDisplay);
        } else if (std::strcmp(line, "RIGHT_LONG") == 0) {
            last = app.handleEvent(input::InputEvent::kRightLong);
            emitJsonFrame(last, canvas, config.invertDisplay);
        } else if (std::strcmp(line, "RIGHT_HOLD2S") == 0) {
            last = app.handleEvent(input::InputEvent::kRightHold2s);
            emitJsonFrame(last, canvas, config.invertDisplay);
        }
        if (!engine.isIndexComplete()) {
            engine.backgroundIndexStep(8);
        }
    }
    return 0;
}

int main(int argc, char** argv) {
    bool interactive = false;
    const char* bookPath = nullptr;
    const char* fontPath = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--interactive") == 0) {
            interactive = true;
        } else if (std::strcmp(argv[i], "--book") == 0 && i + 1 < argc) {
            bookPath = argv[++i];
        } else if (std::strcmp(argv[i], "--font") == 0 && i + 1 < argc) {
            fontPath = argv[++i];
        }
    }

    gfx::Canvas canvas;
    gfx::StreamRfntFont extFont;
    FileReadStream fontStream;
    gfx::FontRenderer font(&g_builtinFont);
    if (fontPath && fontStream.open(fontPath) && extFont.open(&fontStream)) {
        font.setChain(&extFont, &g_builtinFont);
    }

    display_sched::RefreshScheduler scheduler;
    reader::ReaderEngine engine(font);
    reader::ChapterScanner chapters;
    reader::BookmarkStore bookmarks;
    services::ReaderConfig simCfg{};
    const ui::Lang simLang = ui::langFromLocale(simCfg.localeCode());
    LocalizedSampleStream sampleStream;
    sampleStream.setLang(simLang);
    FileReadStream fileStream;

    if (bookPath && fileStream.open(bookPath)) {
        engine.open(&fileStream, nullptr, 0);
        chapters.scanAll(fileStream);
    } else {
        engine.open(&sampleStream, nullptr, 0);
        chapters.scanAll(sampleStream);
    }

    ui::AppController app(canvas, font, scheduler, &g_uiFont);
    app.bindConfig(&simCfg);
    app.bindReader(&engine, bookPath ? bookPath : ui::sampleBookTitle(simLang));
    app.bindChapters(&chapters);
    app.bindBookmarks(&bookmarks);

    SimClockFixture simClock;
    simClock.update(simCfg);
    app.setTelemetry(simClock.buildTelemetry());

    if (interactive) {
        return runInteractive(app, engine, canvas, simCfg, simClock);
    }

    // Snapshot mode for CI & regression (Home starts on Focus 5 = Resume bar since sample/book is bound)
    (void)app.init(ui::PageId::kModeSelect);
    writePbm("sim_preview.pbm", canvas);

    // Focus 5 = Resume bar -> enter Reader directly with single RightLong
    (void)app.handleEvent(input::InputEvent::kRightLong);   // Enter Reader (page 1)
    writePbm("sim_reader.pbm", canvas);

    (void)app.handleEvent(input::InputEvent::kRightShort);  // Turn to page 2
    writePbm("sim_reader_p2.pbm", canvas);

    (void)app.handleEvent(input::InputEvent::kRightLong);   // Open Reader Menu
    writePbm("sim_menu.pbm", canvas);

    (void)app.handleEvent(input::InputEvent::kMidLong);     // Close Menu
    (void)app.handleEvent(input::InputEvent::kMidLong);     // Enter Library
    writePbm("sim_library.pbm", canvas);

    (void)app.handleEvent(input::InputEvent::kMidHold2s);   // Mode Select (focus 5 = Resume)
    (void)app.handleEvent(input::InputEvent::kRightShort);  // Focus 0 = Files
    (void)app.handleEvent(input::InputEvent::kRightShort);  // Focus 1 = Clock
    (void)app.handleEvent(input::InputEvent::kRightLong);   // Enter Clock
    writePbm("sim_clock.pbm", canvas);

    std::printf("NativeSim exported 6 monochrome snapshots (reader pages=%u)\n",
                static_cast<unsigned>(engine.totalPagesKnown()));
    return 0;
}
#endif

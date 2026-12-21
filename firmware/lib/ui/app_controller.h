#pragma once

#include <cstdint>
#include "bookmark_store.h"
#include "canvas.h"
#include "chapter_scanner.h"
#include "config_store.h"
#include "font_renderer.h"
#include "i18n.h"
#include "input_state_machine.h"
#include "library_if.h"
#include "navigation_router.h"
#include "power_policy.h"
#include "reading_session.h"
#include "refresh_scheduler.h"
#include "sleep_note.h"

namespace ui {

struct RenderResult {
    hal::RefreshMode refreshMode = hal::RefreshMode::kNone;
    hal::Rect dirtyRect{};
    PageId activePage = PageId::kModeSelect;
    uint16_t focusIndex = 0;
};

struct ForecastDayTelemetry {
    const char* label = "";
    const char* cond = "";
    const char* tempRange = "";
    uint8_t condCode = 0;
};

struct SystemTelemetry {
    uint8_t batteryPct = 86;
    const char* timeText = "17:45";
    const char* dateText = "2026-12-19 Sat";
    const char* lunarText = "";
    const char* clockSource = "RTC";
    const char* indoorTemp = "23.4C";
    const char* indoorHumi = "48%";
    const char* indoorRange = "";
    const char* outdoorWeather = "Clear 14C";
    const char* outdoorDetail = "";
    const char* outdoorTemp = "";
    const char* outdoorCond = "";
    uint8_t outdoorCondCode = 0;
    const char* outdoorCity = "";
    const char* outdoorExtra = "";
    const char* forecastLines[3] = {"", "", ""};
    ForecastDayTelemetry forecastDays[3]{};
    const char* sessionTimeText = "";
    const char* ipAddress = "192.168.4.1";
    const char* wifiSsid = "";
    const char* webPassword = "";
    const char* hotspotKey = "";
    const char* sdDiag = "None";
    uint32_t freeHeapBytes = 0;
    bool sdReady = false;
    bool externalFontLoaded = false;
    const char* loadedFontName = "";
};

enum class SleepReason : uint8_t {
    kManual = 0,
    kAutoTimeout = 1,
    kLowBattery = 2,
    kStorageClear = 3,
};

// Unified application UI controller shared identically by ESP8266 and PC simulator.
class AppController {
public:
    AppController(gfx::Canvas& canvas, const gfx::FontRenderer& bodyFont,
                  display_sched::RefreshScheduler& scheduler,
                  const gfx::FontRenderer* uiFont = nullptr);

    // Initial full render on boot or mode reset.
    RenderResult init(PageId startPage = PageId::kModeSelect);

    // Handle one semantic button event and redraw minimal dirty region.
    RenderResult handleEvent(input::InputEvent ev);
    RenderResult turnPages(int16_t delta);
    bool canQueueTurns() const {
        return router_.current().page == PageId::kReader && !noticeVisible_ && !quickSleepNotice_;
    }

    // Force a clean full refresh of the current page.
    RenderResult forceFullRedraw();
    RenderResult refreshTelemetryPage();

    // Render a dedicated full-screen sleep / low-battery / storage-clear screen before deepSleep().
    RenderResult renderSleepScreen(SleepReason reason, bool saved = true);
    bool lastSleepShouldInvert() const { return lastSleepShouldInvert_; }

    void setTelemetry(const SystemTelemetry& t) { telemetry_ = t; }
    void bindConfig(services::ReaderConfig* config);
    void bindReader(reader::ReaderEngine* engine, const char* bookTitle = nullptr);
    void bindLibrary(hal::IBookLibrary* library) { library_ = library; }
    void setActiveBookIndex(uint16_t index) { activeBookIndex_ = index; }
    void bindChapters(reader::ChapterScanner* chapters) { chapters_ = chapters; }
    void bindBookmarks(reader::BookmarkStore* bookmarks) { bookmarks_ = bookmarks; }
    void bindSleepAssets(const services::SleepNote* note, const hal::IIndexStore* wallpaperStore) {
        sleepNote_ = note;
        sleepWallpaperStore_ = wallpaperStore;
    }
    void applyConfigToReader();
    bool resumeLastBook();
    bool saveProgress();
    void tickProgress(uint32_t nowMs) { if (session_.due(nowMs)) recordReaderProgress(true); }
    bool consumeConfigChanged();
    bool consumeFontChanged();
    bool consumeTelemetryRefreshRequested();
    bool consumeStorageClearRequested();
    const NavigationRouter& router() const { return router_; }
    uint32_t readerPage() const;
    uint32_t readerTotalPages() const;
    uint16_t autoTurnSeconds() const { return autoTurnSeconds_; }
    void setAutoTurnSeconds(uint16_t sec) { autoTurnSeconds_ = sec; }

private:
    enum class SettingsOverlay : uint8_t {
        kNone = 0,
        kZone,
        kDeviceInfo,
        kResetConfirm,
        kStorageClearConfirm,
    };

    enum class LibraryOverlay : uint8_t {
        kNone = 0,
        kActionSheet,
        kDeleteConfirm,
    };

    bool isPortraitPage(PageId page) const {
        return config_->readerPortrait() &&
               (page == PageId::kReader || page == PageId::kReaderMenu ||
                page == PageId::kToc || page == PageId::kJump ||
                page == PageId::kReaderLayout || page == PageId::kBookInfo);
    }
    bool hasLastBook() const;
    uint16_t defaultHomeFocus() const;
    int32_t currentChapterIndex() const;
    const char* currentChapterTitle() const;

    RenderResult handleModeSelect(input::InputEvent ev);
    RenderResult handleReader(input::InputEvent ev);
    RenderResult handleReaderMenu(input::InputEvent ev);
    RenderResult handleBookInfo(input::InputEvent ev);
    void renderBookInfo();
    StrId encodingWarning() const;
    uint32_t pageBookmark() const;
    RenderResult handleReaderLayout(input::InputEvent ev);
    RenderResult handleJump(input::InputEvent ev);
    RenderResult handleToc(input::InputEvent ev);
    RenderResult handleLibrary(input::InputEvent ev);
    RenderResult handleSettings(input::InputEvent ev);
    RenderResult unchanged() const {
        const auto& cur = router_.current();
        return {hal::RefreshMode::kNone, {}, cur.page, cur.focusIndex};
    }

    void renderCurrentPageFull();
    void renderModeSelectFull();
    void renderModeTileAt(uint16_t index, bool selected);
    void renderLastReadBar(bool selected);
    void renderReaderFull();
    void renderReaderMenuOverlay();
    void renderReaderLayoutFull();
    void renderReaderLayoutRowAt(uint16_t visibleRow, uint16_t itemIndex, bool selected);
    uint16_t libraryRowCount() const;
    void renderLibraryFull();
    void renderLibraryRowAt(uint16_t visibleRow, uint16_t itemIndex, bool selected);
    void renderLibraryActionSheet();
    uint8_t libraryActionCount(const hal::BookEntry& entry) const;
    void renderTocFull();
    void renderJump();
    void renderJumpRowAt(uint16_t visibleRow, uint16_t itemIndex, bool selected);
    void renderJumpScrubber(bool partialOnly = false);
    uint16_t jumpCount() const;
    uint32_t jumpTarget(uint16_t item) const;
    RenderResult jumpTo(uint32_t offset);
    RenderResult notice(StrId message);
    void renderTocRowAt(uint16_t visibleRow, uint16_t itemIndex, bool selected);
    void renderClockFull();
    void renderClockHeader();
    void renderClockTimeRegion();
    void renderClockIndoorValues();
    void renderClockOutdoorSection();
    void renderWeatherFull();
    void renderWeatherOutdoorSection();
    void renderWeatherIndoorStrip();
    void snapshotTelemetryHashes(PageId page);
    uint32_t hashHeaderTelemetry(PageId page) const;
    uint32_t hashClockTimeTelemetry() const;
    uint32_t hashIndoorTelemetry() const;
    uint32_t hashOutdoorTelemetry() const;
    void renderTransferFull();
    void renderSettingsFull();
    void renderSettingsRowAt(uint16_t visibleRow, uint16_t itemIndex, bool selected);
    void renderDeviceInfoOverlay();
    void renderZone(bool partialOnly = false);
    uint16_t activeSettingsCount() const;
    uint16_t settingIdAt(uint16_t idx) const;
    void formatSettingValue(uint16_t itemIndex, char* out, size_t outCap) const;
    void formatSettingsGroupSummary(uint8_t group, char* out, size_t outCap) const;
    RenderResult activateSettingItem(uint16_t itemIndex);
    void flushPendingLayoutIfNeeded();
    bool attachBook(const char* path, const char* name, bool fromSd);
    void recordReaderProgress(bool forceSave, uint32_t turns = 1);
    Lang currentLang() const { return langFromLocale(config_->localeCode()); }
    const char* text(StrId id) const { return tr(currentLang(), id); }

    RenderResult commit(display_sched::RefreshHint hint);

    gfx::Canvas& canvas_;
    const gfx::FontRenderer& font_;    // Body / library / TOC font (supports 16-20px CJK .rfnt)
    const gfx::FontRenderer& uiFont_;  // Compact 12px UI chrome font (tiles, status bar, headers)
    display_sched::RefreshScheduler& scheduler_;
    NavigationRouter router_{PageId::kModeSelect};
    SystemTelemetry telemetry_{};

    services::ReaderConfig localConfig_{};
    services::ReaderConfig* config_ = &localConfig_;
    bool configChanged_ = false;
    bool fontChanged_ = false;
    bool fontReloadPending_ = false;
    bool telemetryRefreshRequested_ = false;
    bool storageClearRequested_ = false;
    bool lastSleepShouldInvert_ = false;
    bool readerLayoutDirty_ = false;
    uint32_t telHeaderHash_ = 0;
    uint32_t telClockTimeHash_ = 0;
    uint32_t telIndoorHash_ = 0;
    uint32_t telOutdoorHash_ = 0;
    const services::SleepNote* sleepNote_ = nullptr;
    const hal::IIndexStore* sleepWallpaperStore_ = nullptr;
    int16_t zoneDraft_ = 0;
    SettingsOverlay settingsOverlay_ = SettingsOverlay::kNone;
    int8_t settingsGroup_ = -1;       // -1 = root 4-group menu, 0..3 = submenu
    uint16_t settingsRootFocus_ = 0;  // Saved root focus when entering a submenu
    bool resetConfirmOkSelected_ = false;

    LibraryOverlay libraryOverlay_ = LibraryOverlay::kNone;
    uint8_t libraryActionFocus_ = 0;
    bool libraryDeleteOkSelected_ = false;

    // Optional real subsystems (gracefully fall back to built-in demo when null)
    reader::ReaderEngine* readerEngine_ = nullptr;
    hal::IBookLibrary* library_ = nullptr;
    reader::ChapterScanner* chapters_ = nullptr;
    reader::BookmarkStore* bookmarks_ = nullptr;
    const char* boundBookTitle_ = nullptr;
    char activeBookName_[64] = {0};
    uint16_t activeBookIndex_ = 0;
    reader::ReadingSession session_;
    uint16_t readerPage_ = 1;
    uint16_t readerTotalPages_ = 24;
    uint16_t lastRenderedTocCount_ = 0;
    bool quickSleepNotice_ = false;
    bool encodingWarningShown_ = false;
    bool noticeVisible_ = false;
    bool hasPreviousPosition_ = false;
    uint32_t previousPosition_ = 0;
    bool jumpScrubbing_ = false;
    uint8_t jumpDraftPct_ = 0;
    uint16_t autoTurnSeconds_ = 0;
    bool transferShowWebQr_ = false;
};

}  // namespace ui

#include "app_controller.h"

#include <cstdio>
#include <cstring>
#include "app_info.h"
#include "builtin_fusion_font.h"
#include "display_numerals.h"
#include "icons.h"
#include "qr_code.h"
#include "telemetry.h"
#include "view_helpers.h"
#include "widgets.h"

namespace ui {

namespace {

constexpr uint16_t kModeCount = 5;
constexpr uint16_t kModeLastReadIdx = 5;
constexpr uint16_t kModeItemCount = 6;  // 5 mode tiles + bottom Resume bar
const StrId kModeLabelIds[kModeCount] = {
    StrId::kModeRead, StrId::kModeClock, StrId::kModeWeather, StrId::kModeSync, StrId::kModeSetup};
const uint8_t* const kModeIcons[kModeCount] = {
    icons::kFolder24, icons::kClock24, icons::kWeather24, icons::kTransfer24, icons::kSettings24};
const PageId kModeTargets[kModeCount] = {
    PageId::kLibrary, PageId::kClock, PageId::kWeather, PageId::kTransfer, PageId::kSettings};

constexpr uint16_t kReaderMenuCount = 5;
const StrId kReaderMenuLabelIds[kReaderMenuCount] = {
    StrId::kMenuToc, StrId::kMenuJump, StrId::kMenuType, StrId::kMenuBooks, StrId::kMenuMore};

constexpr int16_t kModeTileW = 54;
constexpr int16_t kModeTileH = 65;
constexpr int16_t kModeTileGap = 3;
constexpr int16_t kModeTileY = 25;
constexpr int16_t kModeTileStartX = 6;
constexpr int16_t kLastReadBarY = 96;
constexpr int16_t kLastReadBarH = 26;

reader::LayoutConfig buildLayoutConfig(const services::ReaderConfig& cfg) {
    reader::LayoutConfig lc{};
    const uint8_t fs = sanitizeFontSize(cfg.fontPixelSize);
    uint8_t extraGap = 2;
    uint16_t marginX = cfg.readerPortrait() ? 6u : 12u;
    switch (cfg.layoutPreset()) {
        case 1:  // Compact
            extraGap = 1;
            marginX = cfg.readerPortrait() ? 4u : 8u;
            break;
        case 2:  // Comfort
            extraGap = 4;
            break;
        case 3:  // Loose / Large spacing
            extraGap = 6;
            break;
        case 0:  // Standard
        default:
            extraGap = 2;
            break;
    }
    const uint16_t dispW = cfg.readerPortrait() ? gfx::Canvas::kHeight : gfx::Canvas::kWidth;
    const uint16_t availH = cfg.readerPortrait()
                                ? (cfg.hideStatusBar() ? 288u : 276u)
                                : (cfg.hideStatusBar() ? 120u : 108u);
    lc.maxWidthPx = static_cast<uint16_t>(dispW - marginX * 2u);
    lc.fontPixelSize = fs;
    // A changed embedded font also affects pages with missing external glyphs.
    const uint32_t fontKeys[] = {
        gfx::BuiltinFusionFont::dataHash(),
        hal::checksum32(cfg.activeFontPath, std::strlen(cfg.activeFontPath)),
    };
    lc.fontIdentity = hal::checksum32(reinterpret_cast<const uint8_t*>(fontKeys), sizeof(fontKeys));
    lc.lineStepPx = static_cast<uint8_t>(fs + extraGap);
    uint16_t lines = static_cast<uint16_t>((availH + extraGap) / lc.lineStepPx);
    if (lines < 1u) lines = 1u;
    if (lines > reader::PageLayout::kMaxLinesCap) lines = reader::PageLayout::kMaxLinesCap;
    lc.maxLines = static_cast<uint8_t>(lines);
    lc.kinsokuEnabled = cfg.kinsokuEnabled();
    lc.keepAsciiWords = cfg.keepAsciiWords();
    return lc;
}

int16_t modeTileX(uint16_t idx) {
    return static_cast<int16_t>(kModeTileStartX + idx * (kModeTileW + kModeTileGap));
}

// Extract numeric temperature (e.g. "23.4" or "-2") for large/medium display numerals.
void extractTempDigits(const char* src, char* out, size_t outCap) {
    if (!out || outCap == 0) return;
    out[0] = '\0';
    if (!src || src[0] == '\0') {
        std::snprintf(out, outCap, "--");
        return;
    }
    const char* p = src;
    while (*p != '\0' && !((*p >= '0' && *p <= '9') || (*p == '-' && p[1] >= '0' && p[1] <= '9'))) {
        ++p;
    }
    if (*p == '\0') {
        std::snprintf(out, outCap, "--");
        return;
    }
    size_t n = 0;
    if (*p == '-' && n + 1 < outCap) out[n++] = *p++;
    while ((*p >= '0' && *p <= '9') || *p == '.') {
        if (n + 1 < outCap) out[n++] = *p;
        ++p;
    }
    // Append UTF-8 degree symbol U+00B0 (0xC2 0xB0)
    if (n + 2 < outCap) {
        out[n++] = '\xC2';
        out[n++] = '\xB0';
    }
    out[n] = '\0';
}

// Extract non-numeric condition text from a summary string like "Clear 14C" or "晴 14C".
void extractConditionText(const char* src, char* out, size_t outCap) {
    if (!out || outCap == 0) return;
    out[0] = '\0';
    if (!src || src[0] == '\0' || std::strcmp(src, "--") == 0) return;
    size_t n = 0;
    for (const char* p = src; *p != '\0' && n + 1 < outCap; ++p) {
        if ((*p >= '0' && *p <= '9') || (*p == '-' && p[1] >= '0' && p[1] <= '9') || *p == '(') {
            break;
        }
        out[n++] = *p;
    }
    while (n > 0 && out[n - 1] == ' ') --n;
    out[n] = '\0';
}

}  // namespace

AppController::AppController(gfx::Canvas& canvas, const gfx::FontRenderer& bodyFont,
                             display_sched::RefreshScheduler& scheduler,
                             const gfx::FontRenderer* uiFont)
    : canvas_(canvas),
      font_(bodyFont),
      uiFont_(uiFont ? *uiFont : bodyFont),
      scheduler_(scheduler) {}

bool AppController::hasLastBook() const {
    return (config_->lastBookPath[0] != '\0') ||
           (readerEngine_ && readerEngine_->isOpen()) ||
           (boundBookTitle_ && boundBookTitle_[0] != '\0');
}

uint16_t AppController::defaultHomeFocus() const {
    return hasLastBook() ? kModeLastReadIdx : 0u;
}

int32_t AppController::currentChapterIndex() const {
    if (!chapters_ || chapters_->count() == 0 || !readerEngine_ || !readerEngine_->isOpen()) {
        return -1;
    }
    const uint32_t curOff = readerEngine_->readingPosition();
    int32_t best = -1;
    const uint16_t n = chapters_->count();
    for (uint16_t i = 0; i < n; ++i) {
        if (chapters_->entry(i).byteOffset <= curOff) {
            best = static_cast<int32_t>(i);
        } else {
            break;
        }
    }
    return best;
}

const char* AppController::currentChapterTitle() const {
    const int32_t idx = currentChapterIndex();
    if (idx < 0) return nullptr;
    const char* title = chapters_->entry(static_cast<uint16_t>(idx)).title;
    return (title && title[0] != '\0') ? title : nullptr;
}

void AppController::bindConfig(services::ReaderConfig* config) {
    config_ = config ? config : &localConfig_;
    scheduler_.setPolicy({.fullCleanEveryPages = config_->fullCleanEveryPages});
    applyConfigToReader();
}

void AppController::applyConfigToReader() {
    readerLayoutDirty_ = false;
    font_.setTargetPixelSize(sanitizeFontSize(config_->fontPixelSize));
    if (readerEngine_) {
        readerEngine_->updateLayout(buildLayoutConfig(*config_),
                                    library_ ? library_->activeIndexStore() : nullptr);
    }
}

void AppController::flushPendingLayoutIfNeeded() {
    if (fontReloadPending_) {
        fontReloadPending_ = false;
        fontChanged_ = true;
    }
    if (readerLayoutDirty_) {
        applyConfigToReader();
    }
}

bool AppController::attachBook(const char* path, const char* name, bool fromSd) {
    const auto offset = config_->matchesLastBook(path, fromSd) ? config_->lastBookOffset : 0u;
    if (!session_.attach(*library_, *readerEngine_, bookmarks_, chapters_, offset)) return false;
    encodingWarningShown_ = false;
    hasPreviousPosition_ = false;
    if (path != config_->lastBookPath) config_->setLastBook(path, fromSd);
    config_->lastBookOffset = readerEngine_->readingPosition();
    std::snprintf(activeBookName_, sizeof(activeBookName_), "%s", name);
    boundBookTitle_ = activeBookName_;
    return true;
}

bool AppController::resumeLastBook() {
    if (!library_ || !readerEngine_ || !config_->lastBookPath[0]) return false;
    const bool sd = config_->lastBookFromSd != 0;
    const char* path = config_->lastBookPath;
    if (!library_->openBookByPath(path, sd)) return false;
    return attachBook(path, baseFileName(path), sd);
}

bool AppController::saveProgress() {
    if (!session_.active() || !session_.dirty()) return true;
    return session_.save(*library_, *readerEngine_, bookmarks_);
}

void AppController::recordReaderProgress(bool forceSave, uint32_t turns) {
    if (!readerEngine_ || !readerEngine_->isOpen() || !session_.active()) return;
    config_->lastBookOffset = readerEngine_->readingPosition();
    if (session_.moved(turns) || forceSave) {
        saveProgress();
        configChanged_ = true;
    }
}

bool AppController::consumeConfigChanged() {
    const bool v = configChanged_;
    configChanged_ = false;
    return v;
}

bool AppController::consumeFontChanged() {
    const bool v = fontChanged_;
    fontChanged_ = false;
    return v;
}

bool AppController::consumeTelemetryRefreshRequested() {
    const bool v = telemetryRefreshRequested_;
    telemetryRefreshRequested_ = false;
    return v;
}

bool AppController::consumeStorageClearRequested() {
    const bool v = storageClearRequested_;
    storageClearRequested_ = false;
    return v;
}

void AppController::bindReader(reader::ReaderEngine* engine, const char* bookTitle) {
    encodingWarningShown_ = false;
    readerEngine_ = engine;
    if (bookTitle) {
        std::snprintf(activeBookName_, sizeof(activeBookName_), "%s", bookTitle);
        boundBookTitle_ = activeBookName_;
    }
    applyConfigToReader();
}

RenderResult AppController::init(PageId startPage) {
    const uint16_t initFocus = (startPage == PageId::kModeSelect) ? defaultHomeFocus() : 0u;
    router_.resetTo(startPage, initFocus);
    noticeVisible_ = false;
    quickSleepNotice_ = false;
    settingsOverlay_ = SettingsOverlay::kNone;
    settingsGroup_ = -1;
    settingsRootFocus_ = 0;
    resetConfirmOkSelected_ = false;
    libraryOverlay_ = LibraryOverlay::kNone;
    libraryActionFocus_ = 0;
    libraryDeleteOkSelected_ = false;
    jumpScrubbing_ = false;
    jumpDraftPct_ = 0;
    transferShowWebQr_ = false;
    if (startPage == PageId::kLibrary && library_ && library_->supportsFileManager()) {
        library_->browseRoot();
    }
    renderCurrentPageFull();
    return commit(display_sched::RefreshHint::kForceFullClean);
}

RenderResult AppController::forceFullRedraw() {
    renderCurrentPageFull();
    return commit(display_sched::RefreshHint::kForceFullClean);
}

uint32_t AppController::hashHeaderTelemetry(PageId page) const {
    hal::Fnv1a32 h;
    h.updateByte(telemetry_.batteryPct);
    if (page == PageId::kClock) {
        h.updateStr(telemetry_.dateText, 0xFFu);
        h.updateStr(telemetry_.lunarText, 0xFFu);
        h.updateStr(telemetry_.clockSource, 0xFFu);
    } else {
        h.updateStr(telemetry_.timeText, 0xFFu);
    }
    return h.value();
}

uint32_t AppController::hashClockTimeTelemetry() const {
    const char* s = telemetry_.timeText ? telemetry_.timeText : "";
    return hal::checksum32(s, std::strlen(s));
}

uint32_t AppController::hashIndoorTelemetry() const {
    hal::Fnv1a32 h;
    h.updateStr(telemetry_.indoorTemp, 0xFEu);
    h.updateStr(telemetry_.indoorHumi, 0xFEu);
    h.updateStr(telemetry_.indoorRange, 0xFEu);
    return h.value();
}

uint32_t AppController::hashOutdoorTelemetry() const {
    hal::Fnv1a32 h;
    h.updateByte(telemetry_.outdoorCondCode);
    h.updateStr(telemetry_.outdoorWeather, 0xFDu);
    h.updateStr(telemetry_.outdoorDetail, 0xFDu);
    h.updateStr(telemetry_.outdoorTemp, 0xFDu);
    h.updateStr(telemetry_.outdoorCond, 0xFDu);
    h.updateStr(telemetry_.outdoorCity, 0xFDu);
    h.updateStr(telemetry_.outdoorExtra, 0xFDu);
    for (int i = 0; i < 3; ++i) {
        h.updateStr(telemetry_.forecastLines[i], 0xFDu);
        h.updateStr(telemetry_.forecastDays[i].label, 0xFDu);
        h.updateStr(telemetry_.forecastDays[i].cond, 0xFDu);
        h.updateStr(telemetry_.forecastDays[i].tempRange, 0xFDu);
        h.updateByte(telemetry_.forecastDays[i].condCode);
    }
    return h.value();
}

void AppController::snapshotTelemetryHashes(PageId page) {
    telHeaderHash_ = hashHeaderTelemetry(page);
    telClockTimeHash_ = hashClockTimeTelemetry();
    telIndoorHash_ = hashIndoorTelemetry();
    telOutdoorHash_ = hashOutdoorTelemetry();
}

RenderResult AppController::refreshTelemetryPage() {
    const auto page = router_.current().page;
    if (page != PageId::kClock && page != PageId::kWeather && page != PageId::kModeSelect)
        return unchanged();

    // True dirty-rect partial updates: redraw ONLY the regions whose telemetry changed.
    canvas_.setPortrait(false);
    const uint32_t hHead = hashHeaderTelemetry(page);
    const uint32_t hTime = hashClockTimeTelemetry();
    const uint32_t hIn = hashIndoorTelemetry();
    const uint32_t hOut = hashOutdoorTelemetry();
    bool any = false;

    if (page == PageId::kModeSelect) {
        if (hHead != telHeaderHash_) {
            drawHeaderBar(canvas_, uiFont_, app_info::kName, telemetry_.timeText, telemetry_.batteryPct);
            telHeaderHash_ = hHead;
            any = true;
        }
    } else if (page == PageId::kClock) {
        if (hHead != telHeaderHash_) {
            renderClockHeader();
            telHeaderHash_ = hHead;
            any = true;
        }
        if (hTime != telClockTimeHash_) {
            renderClockTimeRegion();
            telClockTimeHash_ = hTime;
            any = true;
        }
        if (hIn != telIndoorHash_) {
            renderClockIndoorValues();
            telIndoorHash_ = hIn;
            any = true;
        }
        if (hOut != telOutdoorHash_) {
            renderClockOutdoorSection();
            telOutdoorHash_ = hOut;
            any = true;
        }
    } else if (page == PageId::kWeather) {
        if (hHead != telHeaderHash_) {
            drawHeaderBar(canvas_, uiFont_, text(StrId::kWeatherHeader), telemetry_.timeText, telemetry_.batteryPct);
            telHeaderHash_ = hHead;
            any = true;
        }
        if (hOut != telOutdoorHash_) {
            renderWeatherOutdoorSection();
            telOutdoorHash_ = hOut;
            any = true;
        }
        if (hIn != telIndoorHash_) {
            renderWeatherIndoorStrip();
            telIndoorHash_ = hIn;
            any = true;
        }
    }
    if (!any) return unchanged();
    return commit(display_sched::RefreshHint::kRegionPartial);
}

RenderResult AppController::renderSleepScreen(SleepReason reason, bool saved) {
    if (reason == SleepReason::kStorageClear) {
        lastSleepShouldInvert_ = false;
        canvas_.setPortrait(false);
        canvas_.clear(true);
        return commit(display_sched::RefreshHint::kForceFullClean);
    }

    lastSleepShouldInvert_ = config_->invertDisplay;

    SleepScreenContent content{};
    content.timeText = telemetry_.timeText;
    content.batteryPct = telemetry_.batteryPct;
    content.wakeHint = text(StrId::kSleepWakeHint);

    if (reason == SleepReason::kLowBattery) {
        content.headerStatus = text(StrId::kSleepLowBatTitle);
        content.icon24 = icons::kBatteryLow24;
        content.primaryTitle = text(StrId::kSleepLowBatTitle);
        content.secondaryLine = text(StrId::kSleepLowBatMsg);
        drawSleepCard(canvas_, uiFont_, content);
        return commit(display_sched::RefreshHint::kForceFullClean);
    }

    // Bistable zero-power sleep display modes (only when state saved cleanly).
    const PageId curPage = router_.current().page;
    if (saved && config_->sleepMode == 1u &&
        curPage != PageId::kTransfer && curPage != PageId::kClock) {
        // Freeze Current Page: zero refresh, preserve exact active screen on e-ink.
        return unchanged();
    }

    if (saved && config_->sleepMode == 3u && sleepWallpaperStore_ &&
        sleepWallpaperStore_->size() == gfx::Canvas::kBufferSize) {
        canvas_.setPortrait(false);
        if (sleepWallpaperStore_->readAt(0, canvas_.mutableBuffer(), gfx::Canvas::kBufferSize) ==
            gfx::Canvas::kBufferSize) {
            lastSleepShouldInvert_ = false;  // Custom 1-bit wallpaper is authored WYSIWYG.
            canvas_.markFullDirty();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
    }

    if (saved && config_->sleepMode == 2u && sleepNote_ && sleepNote_->hasData()) {
        drawSleepNoteScreen(canvas_, uiFont_, *sleepNote_, telemetry_.dateText,
                            telemetry_.batteryPct, text(StrId::kSleepNoteDefaultTitle),
                            text(StrId::kSleepNoteEmpty), config_->invertDisplay);
        return commit(display_sched::RefreshHint::kForceFullClean);
    }

    content.headerStatus = text(StrId::kSleepStatus);
    if (saved && curPage == PageId::kReader &&
        readerEngine_ && readerEngine_->isOpen()) {
        content.icon24 = icons::kBookOpen24;
        content.primaryTitle = boundBookTitle_ ? boundBookTitle_ : text(StrId::kDefaultBookTitle);
        content.secondaryLine = currentChapterTitle();
        content.showProgress = true;
        content.progressPct = readerEngine_->progressPercent();
        content.sessionText = telemetry_.sessionTimeText;
    } else {
        content.icon24 = icons::kMoon24;
        content.primaryTitle = text(reason == SleepReason::kAutoTimeout
                                        ? StrId::kSetAutoSleep
                                        : StrId::kQuickSleepTitle);
        content.secondaryLine = text(saved ? StrId::kQuickSleepMsg : StrId::kSaveFailed);
    }

    drawSleepCard(canvas_, uiFont_, content);
    return commit(display_sched::RefreshHint::kForceFullClean);
}

RenderResult AppController::commit(display_sched::RefreshHint hint) {
    const hal::Rect dirty = canvas_.dirtyRectAligned();
    const hal::RefreshMode mode = scheduler_.decide(hint, dirty);
    canvas_.clearDirty();
    return {mode, dirty, router_.current().page, router_.current().focusIndex};
}

uint32_t AppController::readerPage() const {
    if (readerEngine_ && readerEngine_->isOpen()) {
        return readerEngine_->currentPageNumber();
    }
    return readerPage_;
}

uint32_t AppController::readerTotalPages() const {
    if (readerEngine_ && readerEngine_->isOpen()) {
        return readerEngine_->totalPagesKnown();
    }
    return readerTotalPages_;
}

RenderResult AppController::turnPages(int16_t delta) {
    if (router_.current().page != PageId::kReader || !delta) return unchanged();
    const auto before = readerPage();
    if (readerEngine_ && readerEngine_->isOpen()) {
        if (!readerEngine_->turnPages(delta)) return unchanged();
    } else {
        int32_t target = readerPage_ + delta;
        readerPage_ = target < 1 ? 1 : (target > readerTotalPages_ ? readerTotalPages_ : target);
    }
    const auto after = readerPage();
    if (before == after) return unchanged();
    recordReaderProgress(false, after > before ? after - before : before - after);
    renderReaderFull();
    return commit(display_sched::RefreshHint::kPageTurn);
}

RenderResult AppController::handleEvent(input::InputEvent ev) {
    if (ev == input::InputEvent::kNone) {
        return unchanged();
    }

    if (noticeVisible_) {
        noticeVisible_ = false;
        if (ev != input::InputEvent::kMidHold2s && ev != input::InputEvent::kRightHold2s) {
            return forceFullRedraw();
        }
    }

    if (ev == input::InputEvent::kMidHold2s || ev == input::InputEvent::kRightHold2s) {
        libraryOverlay_ = LibraryOverlay::kNone;
        libraryActionFocus_ = 0;
        libraryDeleteOkSelected_ = false;
        jumpScrubbing_ = false;
    }

    // Global rule: Middle button held >= 2s immediately enters Home (Mode Select) from anywhere.
    if (ev == input::InputEvent::kMidHold2s) {
        flushPendingLayoutIfNeeded();
        if (session_.dirty()) {
            recordReaderProgress(true);
        }
        if (router_.current().page != PageId::kModeSelect || quickSleepNotice_ ||
            settingsOverlay_ != SettingsOverlay::kNone || settingsGroup_ >= 0) {
            router_.resetTo(PageId::kModeSelect, defaultHomeFocus());
            quickSleepNotice_ = false;
            settingsOverlay_ = SettingsOverlay::kNone;
            settingsGroup_ = -1;
            settingsRootFocus_ = 0;
            renderCurrentPageFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        return unchanged();
    }

    // Global rule: Right button held >= 2s triggers configured shortcut.
    if (ev == input::InputEvent::kRightHold2s) {
        flushPendingLayoutIfNeeded();
        settingsOverlay_ = SettingsOverlay::kNone;
        if (config_->rightHold2sAction == 1) {  // WebSync
            quickSleepNotice_ = false;
            if (router_.current().page != PageId::kTransfer) {
                if (session_.dirty()) recordReaderProgress(true);
                transferShowWebQr_ = false;
                router_.pushOrReplace(PageId::kTransfer, 0);
                renderCurrentPageFull();
                return commit(display_sched::RefreshHint::kForceFullClean);
            }
            return unchanged();
        }
        if (config_->rightHold2sAction == 2) {  // FullClean
            quickSleepNotice_ = false;
            return forceFullRedraw();
        }
        // Default 0 = QuickSleep confirm overlay (stays in current orientation!)
        quickSleepNotice_ = !quickSleepNotice_;
        if (quickSleepNotice_) {
            drawConfirmDialog(canvas_, uiFont_, text(StrId::kQuickSleepTitle),
                              text(StrId::kQuickSleepMsg), text(StrId::kQuickSleepStay),
                              text(StrId::kQuickSleepOk), false, icons::kMoon16);
            return commit(display_sched::RefreshHint::kRegionPartial);
        }
        renderCurrentPageFull();
        return commit(display_sched::RefreshHint::kForceFullClean);
    }

    if (quickSleepNotice_) {
        quickSleepNotice_ = false;
        renderCurrentPageFull();
        return commit(display_sched::RefreshHint::kForceFullClean);
    }

    PageFrame& cur = router_.current();

    switch (cur.page) {
        case PageId::kModeSelect: return handleModeSelect(ev);
        case PageId::kReader: return handleReader(ev);
        case PageId::kReaderMenu: return handleReaderMenu(ev);
        case PageId::kReaderLayout: return handleReaderLayout(ev);
        case PageId::kBookInfo: return handleBookInfo(ev);
        case PageId::kJump: return handleJump(ev);
        case PageId::kToc: return handleToc(ev);
        case PageId::kLibrary: return handleLibrary(ev);
        case PageId::kSettings: return handleSettings(ev);
        case PageId::kClock:
        case PageId::kWeather:
            // Short press seamlessly toggles between Clock <-> Weather!
            if (ev == input::InputEvent::kMidShort || ev == input::InputEvent::kRightShort) {
                cur.page = (cur.page == PageId::kClock) ? PageId::kWeather : PageId::kClock;
                renderCurrentPageFull();
                return commit(display_sched::RefreshHint::kForceFullClean);
            }
            if (ev == input::InputEvent::kMidLong && router_.pop()) {
                renderCurrentPageFull();
                return commit(display_sched::RefreshHint::kForceFullClean);
            }
            break;
        case PageId::kTransfer:
        default: {
            if (cur.page == PageId::kTransfer &&
                (ev == input::InputEvent::kMidShort || ev == input::InputEvent::kRightShort)) {
                const bool ap = telemetry_.hotspotKey && telemetry_.hotspotKey[0] != '\0';
                const bool ready = telemetry_.webPassword && telemetry_.webPassword[0] != '\0';
                if (ap && ready) {
                    transferShowWebQr_ = !transferShowWebQr_;
                    renderCurrentPageFull();
                    return commit(display_sched::RefreshHint::kForceFullClean);
                }
                return unchanged();
            }
            if (ev == input::InputEvent::kMidLong) {
                const bool transfer = cur.page == PageId::kTransfer;
                if (transfer) transferShowWebQr_ = false;
                if (router_.pop()) {
                    if (transfer && router_.current().page == PageId::kLibrary && library_ &&
                        library_->supportsFileManager()) {
                        library_->browseRoot();
                        router_.current().focusIndex = 0;
                    }
                    renderCurrentPageFull();
                    return commit(display_sched::RefreshHint::kForceFullClean);
                }
            }
            break;
        }
    }

    return unchanged();
}

RenderResult AppController::handleModeSelect(input::InputEvent ev) {
    auto& cur = router_.current();
    if (ev == input::InputEvent::kMidShort || ev == input::InputEvent::kRightShort) {
        const uint16_t prev = cur.focusIndex;
        cur.focusIndex = (ev == input::InputEvent::kRightShort)
                             ? static_cast<uint16_t>((cur.focusIndex + 1u) % kModeItemCount)
                             : static_cast<uint16_t>((cur.focusIndex + kModeItemCount - 1u) % kModeItemCount);
        if (prev < kModeCount) {
            renderModeTileAt(prev, false);
        } else {
            renderLastReadBar(false);
        }
        if (cur.focusIndex < kModeCount) {
            renderModeTileAt(cur.focusIndex, true);
        } else {
            renderLastReadBar(true);
        }
        return commit(display_sched::RefreshHint::kRegionPartial);
    }
    if (ev == input::InputEvent::kRightLong) {
        if (cur.focusIndex == kModeLastReadIdx) {
            flushPendingLayoutIfNeeded();
            if (!hasLastBook() && library_) {
                if (library_->supportsFileManager()) library_->browseRoot();
                router_.pushOrReplace(PageId::kLibrary, 0);
            } else {
                router_.showReader();
            }
        } else {
            const PageId target = kModeTargets[cur.focusIndex];
            if (target == PageId::kLibrary && library_ && library_->supportsFileManager()) {
                library_->browseRoot();
            }
            if (target == PageId::kTransfer) {
                transferShowWebQr_ = false;
            }
            if (target == PageId::kSettings) {
                settingsGroup_ = -1;
                settingsRootFocus_ = 0;
            }
            router_.pushOrReplace(target, 0);
        }
        renderCurrentPageFull();
        return commit(display_sched::RefreshHint::kForceFullClean);
    }
    return unchanged();
}

RenderResult AppController::handleReader(input::InputEvent ev) {
    if (ev == input::InputEvent::kMidShort) return turnPages(-1);
    if (ev == input::InputEvent::kRightShort) return turnPages(1);
    if (ev == input::InputEvent::kMidLong) {
        if (session_.dirty()) {
            recordReaderProgress(true);
        }
        if (library_ && library_->supportsFileManager()) {
            library_->browseRoot();
            router_.pushOrReplace(PageId::kLibrary, 0);
        } else {
            router_.pushOrReplace(PageId::kLibrary, activeBookIndex_);
        }
        renderCurrentPageFull();
        return commit(display_sched::RefreshHint::kForceFullClean);
    }
    if (ev == input::InputEvent::kRightLong) {
        // Stays in current orientation (landscape bottom strip OR portrait bottom drawer)!
        router_.pushOrReplace(PageId::kReaderMenu, 0);
        renderReaderMenuOverlay();
        return commit(display_sched::RefreshHint::kRegionPartial);
    }
    return unchanged();
}

RenderResult AppController::handleReaderMenu(input::InputEvent ev) {
    auto& cur = router_.current();
    if (ev == input::InputEvent::kMidShort || ev == input::InputEvent::kRightShort) {
        cur.focusIndex = (ev == input::InputEvent::kRightShort)
                             ? static_cast<uint16_t>((cur.focusIndex + 1u) % kReaderMenuCount)
                             : static_cast<uint16_t>((cur.focusIndex + kReaderMenuCount - 1u) % kReaderMenuCount);
        renderReaderMenuOverlay();
        return commit(display_sched::RefreshHint::kRegionPartial);
    }
    if (ev == input::InputEvent::kMidLong) {
        router_.pop();
        renderReaderFull();
        return commit(display_sched::RefreshHint::kForceFullClean);
    }
    if (ev == input::InputEvent::kRightLong) {
        const uint16_t item = cur.focusIndex;
        if (item == 0 && chapters_) {  // TOC (stays portrait if portrait reading)
            if (!chapters_->isComplete() && library_ && library_->activeStream()) {
                chapters_->scanStep(*library_->activeStream(), 8192u);
            }
            if (chapters_->count() > 0 || !chapters_->isComplete()) {
                router_.pop();
                router_.pushOrReplace(PageId::kToc, 0);
                renderCurrentPageFull();
                return commit(display_sched::RefreshHint::kForceFullClean);
            }
        }
        if (item == 1 && readerEngine_ && readerEngine_->isOpen()) {  // Jump
            router_.pop();
            jumpScrubbing_ = false;
            router_.pushOrReplace(PageId::kJump, 0);
            renderCurrentPageFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        if (item == 2) {  // Reader Layout
            router_.pop();
            router_.pushOrReplace(PageId::kReaderLayout, 0);
            renderCurrentPageFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        if (item == 3) {  // Library (landscape system page)
            if (session_.dirty()) recordReaderProgress(true);
            router_.pop();
            if (library_ && library_->supportsFileManager()) {
                library_->browseRoot();
                router_.pushOrReplace(PageId::kLibrary, 0);
            } else {
                router_.pushOrReplace(PageId::kLibrary, activeBookIndex_);
            }
            renderCurrentPageFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        if (item == 4 && bookmarks_ && readerEngine_ && readerEngine_->isOpen()) {  // Toggle bookmark
            if (session_.active() && !library_->activeBookmarkStore()) return notice(StrId::kSaveFailed);
            if (readerEngine_->currentByteOffset() >= readerEngine_->currentFileSize())
                return notice(StrId::kOpenFailed);
            if (bookmarks_->count() == reader::BookmarkStore::kMaxBookmarks &&
                !bookmarks_->contains(pageBookmark())) return notice(StrId::kBookmarkFull);
            bookmarks_->toggle(pageBookmark());
            recordReaderProgress(true);
            if (session_.dirty()) return notice(StrId::kSaveFailed);
        }
        router_.pop();
        renderReaderFull();
        return commit(display_sched::RefreshHint::kForceFullClean);
    }
    return unchanged();
}

void AppController::renderCurrentPageFull() {
    const PageId page = router_.current().page;
    canvas_.setPortrait(isPortraitPage(page));
    canvas_.clear(true);
    switch (page) {
        case PageId::kModeSelect:   renderModeSelectFull(); break;
        case PageId::kReader:       renderReaderFull(); break;
        case PageId::kReaderMenu:
            renderReaderFull();
            renderReaderMenuOverlay();
            break;
        case PageId::kReaderLayout: renderReaderLayoutFull(); break;
        case PageId::kBookInfo:     renderBookInfo(); break;
        case PageId::kLibrary:      renderLibraryFull(); break;
        case PageId::kJump:         renderJump(); break;
        case PageId::kToc:          renderTocFull(); break;
        case PageId::kClock:        renderClockFull(); break;
        case PageId::kWeather:      renderWeatherFull(); break;
        case PageId::kTransfer:     renderTransferFull(); break;
        case PageId::kSettings:     renderSettingsFull(); break;
        default:                    renderModeSelectFull(); break;
    }
}

void AppController::renderModeSelectFull() {
    drawHeaderBar(canvas_, uiFont_, app_info::kName, telemetry_.timeText, telemetry_.batteryPct);

    for (uint16_t i = 0; i < kModeCount; ++i) {
        renderModeTileAt(i, i == router_.current().focusIndex);
    }
    renderLastReadBar(router_.current().focusIndex == kModeLastReadIdx);
    snapshotTelemetryHashes(PageId::kModeSelect);
}

void AppController::renderModeTileAt(uint16_t index, bool selected) {
    if (index >= kModeCount) return;
    drawModeTile(canvas_, uiFont_, modeTileX(index), kModeTileY,
                 kModeTileW, kModeTileH, kModeIcons[index], 24, text(kModeLabelIds[index]), selected);
}

void AppController::renderLastReadBar(bool selected) {
    const int16_t x = layout::kMarginX;
    const int16_t w = static_cast<int16_t>(gfx::Canvas::kWidth - layout::kMarginX * 2);
    const int16_t y = kLastReadBarY;
    const int16_t h = kLastReadBarH;

    canvas_.fillRect(x, y, w, h, selected);
    canvas_.drawRect(x, y, w, h, true);

    // Left inverted badge block ("续读" / "READ") — B-style high contrast tag
    const char* badgeTxt = text(StrId::kResumeBadge);
    const uint16_t badgeTw = uiFont_.measureText(badgeTxt);
    int16_t tagW = static_cast<int16_t>(badgeTw + 14);
    if (tagW < 40) tagW = 40;
    if (tagW > 56) tagW = 56;
    canvas_.fillRect(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1),
                     tagW, static_cast<int16_t>(h - 2), !selected);
    const int16_t textY = static_cast<int16_t>(y + (h - uiFont_.pixelSize()) / 2);
    const int16_t badgeX = static_cast<int16_t>(x + 1 + (tagW - static_cast<int16_t>(badgeTw)) / 2);
    uiFont_.drawText(canvas_, badgeX, textY, badgeTxt, selected);

    const bool fgBlack = !selected;
    const bool hasBook = hasLastBook();
    const char* bookTitle = boundBookTitle_;
    if (!bookTitle || bookTitle[0] == '\0') {
        bookTitle = (config_->lastBookPath[0] != '\0') ? baseFileName(config_->lastBookPath)
                                                       : text(StrId::kNoRecentBook);
    }

    int16_t rightEdge = static_cast<int16_t>(x + w - 6);
    if (hasBook) {
        uint8_t pct = 0;
        if (readerEngine_ && readerEngine_->isOpen()) {
            pct = readerEngine_->progressPercent();
        } else if (readerTotalPages_ > 0) {
            pct = static_cast<uint8_t>((static_cast<uint32_t>(readerPage_) * 100u) / readerTotalPages_);
        }
        char pctBuf[8];
        std::snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(pct));
        const uint16_t pw = uiFont_.measureText(pctBuf);
        const int16_t px = static_cast<int16_t>(rightEdge - static_cast<int16_t>(pw));
        uiFont_.drawText(canvas_, px, textY, pctBuf, fgBlack);
        rightEdge = static_cast<int16_t>(px - 6);

        const int16_t barW = 36;
        const int16_t barX = static_cast<int16_t>(rightEdge - barW);
        drawProgressBar(canvas_, barX, static_cast<int16_t>(y + (h - 6) / 2), barW, 6, pct, fgBlack);
        rightEdge = static_cast<int16_t>(barX - 8);
    }

    const int16_t titleX = static_cast<int16_t>(x + tagW + 8);
    const int16_t maxTitleW = static_cast<int16_t>(rightEdge - titleX);
    if (maxTitleW > 12) {
        uiFont_.drawTextEllipsis(canvas_, titleX, textY, static_cast<uint16_t>(maxTitleW),
                                 bookTitle, fgBlack);
    }
}

// A mark may be inside the page after reflow or an encoding change.
uint32_t AppController::pageBookmark() const {
    const auto& page = readerEngine_->currentLayout();
    const auto anchor = readerEngine_->readingPosition();
    if (bookmarks_->contains(anchor)) return anchor;
    for (uint8_t i = 0; i < bookmarks_->count(); ++i) {
        const uint32_t mark = bookmarks_->offsetAt(i);
        if (mark >= page.nextOffset) break;
        if (mark >= page.startOffset || readerEngine_->currentPageNumber() == 1) return mark;
    }
    return anchor;
}

StrId AppController::encodingWarning() const {
    const auto& info = readerEngine_->encodingDetection();
    if (readerEngine_->preference() == reader::EncodingPreference::kAuto) {
        if (info.encoding == reader::TextEncoding::kUtf32LE ||
            info.encoding == reader::TextEncoding::kUtf32BE) return StrId::kEncodingUnsupported;
        if (info.suspectedBinary) return StrId::kEncodingBinary;
        if (info.invalidUtf8) return StrId::kEncodingInvalid;
    }
    return readerEngine_->currentLayout().decodeError ? StrId::kEncodingInvalid : StrId::kCount;
}

void AppController::renderReaderFull() {
    const bool portrait = config_->readerPortrait();
    canvas_.setPortrait(portrait);
    canvas_.clear(true);
    const bool autoTurnOn = (autoTurnSeconds_ > 0);
    if (readerEngine_ && readerEngine_->isOpen()) {
        const uint16_t maxWidthPx = readerEngine_->layoutConfig().maxWidthPx;
        const int16_t marginX = static_cast<int16_t>((canvas_.width() - maxWidthPx) / 2);
        readerEngine_->renderBody(canvas_, marginX, 4);
        if (!config_->hideStatusBar()) {
            char statusLeft[56];
            const char* chap = currentChapterTitle();
            const char* title = chap ? chap : (boundBookTitle_ ? boundBookTitle_ : text(StrId::kDefaultBookTitle));
            const bool isBm = bookmarks_ && bookmarks_->contains(pageBookmark());
            if (portrait) {
                if (readerEngine_->isIndexComplete()) {
                    std::snprintf(statusLeft, sizeof(statusLeft), "%u/%u",
                                  static_cast<unsigned>(readerEngine_->currentPageNumber()),
                                  static_cast<unsigned>(readerEngine_->totalPagesKnown()));
                } else {
                    std::snprintf(statusLeft, sizeof(statusLeft), "P%u",
                                  static_cast<unsigned>(readerEngine_->currentPageNumber()));
                }
            } else if (readerEngine_->isIndexComplete()) {
                std::snprintf(statusLeft, sizeof(statusLeft), "%u/%u %s",
                              static_cast<unsigned>(readerEngine_->currentPageNumber()),
                              static_cast<unsigned>(readerEngine_->totalPagesKnown()),
                              title);
            } else {
                std::snprintf(statusLeft, sizeof(statusLeft), "P%u %s",
                              static_cast<unsigned>(readerEngine_->currentPageNumber()),
                              title);
            }
            drawReaderStatusBar(canvas_, uiFont_, statusLeft, readerEngine_->progressPercent(),
                                telemetry_.timeText, telemetry_.batteryPct, isBm, autoTurnOn);
        }
        if (router_.current().page == PageId::kReader && !encodingWarningShown_) {
            const StrId warning = encodingWarning();
            if (warning != StrId::kCount) {
                encodingWarningShown_ = noticeVisible_ = true;
                drawNoticeDialog(canvas_, uiFont_, text(StrId::kEncoding), text(warning),
                                 text(StrId::kEncodingHint), icons::kInfo16);
            }
        }
        return;
    }

    // Fallback sample text when no ReaderEngine is bound
    char headerLine[48];
    std::snprintf(headerLine, sizeof(headerLine), "[%s] %u / %u",
                  kLibraryTitles[activeBookIndex_ % kLibraryCount],
                  static_cast<unsigned>(readerPage_),
                  static_cast<unsigned>(readerTotalPages_));

    const Lang lang = currentLang();
    for (int i = 0; i < 6; ++i) {
        const int16_t y = static_cast<int16_t>(4 + i * layout::kReaderLineStep);
        const char* lineTxt = (i == 0) ? headerLine : sampleFallbackLine(lang, static_cast<uint8_t>(i - 1));
        font_.drawTextEllipsis(canvas_, layout::kReaderMarginX, y,
                               static_cast<uint16_t>(canvas_.width() - layout::kReaderMarginX * 2),
                               lineTxt, true);
    }

    const uint8_t pct = static_cast<uint8_t>(
        (static_cast<uint32_t>(readerPage_) * 100u) / readerTotalPages_);
    drawReaderStatusBar(canvas_, uiFont_, text(StrId::kPreviewChapter), pct,
                        telemetry_.timeText, telemetry_.batteryPct, false, autoTurnOn);
}

void AppController::renderReaderMenuOverlay() {
    const bool isBm = bookmarks_ && readerEngine_ && readerEngine_->isOpen() &&
                      bookmarks_->contains(pageBookmark());

    if (canvas_.isPortrait()) {
        // Portrait bottom compact action drawer (stays 128x296, 3px white breathing room above 2px divider)
        const int16_t drawerH = 134;
        const int16_t dy = static_cast<int16_t>(canvas_.height() - drawerH);
        canvas_.fillRect(0, static_cast<int16_t>(dy - 3), static_cast<int16_t>(canvas_.width()),
                         static_cast<int16_t>(drawerH + 3), false);
        canvas_.drawHLine(0, dy, static_cast<int16_t>(canvas_.width()), true);
        canvas_.drawHLine(0, static_cast<int16_t>(dy + 1), static_cast<int16_t>(canvas_.width()), true);

        const uint8_t* const drawerIcons[kReaderMenuCount] = {
            icons::kList16, icons::kJump16, icons::kType16, icons::kLibrary16,
            isBm ? icons::kBookmarkCheck16 : icons::kBookmark16};
        const StrId drawerLabels[kReaderMenuCount] = {
            StrId::kMenuToc, StrId::kMenuJump, StrId::kMenuType, StrId::kMenuBooks,
            isBm ? StrId::kMenuBookmarked : StrId::kMenuAddBookmark};

        for (uint16_t i = 0; i < kReaderMenuCount; ++i) {
            ListRowOptions opts{};
            opts.leftIcon = drawerIcons[i];
            opts.chevron = (i < 4);
            opts.marginX = 6;
            const int16_t ry = static_cast<int16_t>(dy + 7 + static_cast<int16_t>(i) * 24);
            drawListRow(canvas_, uiFont_, ry, 22, text(drawerLabels[i]), nullptr,
                        i == router_.current().focusIndex, opts);
        }
        return;
    }

    // Landscape bottom 5-tile strip: 3px white margin above 2px divider, 3px gap below, 4px bottom margin
    const int16_t clearY = 74;
    const int16_t barY = 77;
    canvas_.fillRect(0, clearY, gfx::Canvas::kWidth,
                     static_cast<int16_t>(gfx::Canvas::kHeight - clearY), false);
    canvas_.drawHLine(0, barY, gfx::Canvas::kWidth, true);
    canvas_.drawHLine(0, static_cast<int16_t>(barY + 1), gfx::Canvas::kWidth, true);

    const uint8_t* const menuIcons[kReaderMenuCount] = {
        icons::kToc20, icons::kProgress20, icons::kLayout20, icons::kBook20,
        isBm ? icons::kBookmarkCheck20 : icons::kBookmark20};

    const int16_t tileW = 54;
    const int16_t tileH = 42;
    const int16_t gap = 4;
    const int16_t startX = 5;
    for (uint16_t i = 0; i < kReaderMenuCount; ++i) {
        const int16_t x = static_cast<int16_t>(startX + i * (tileW + gap));
        drawModeTile(canvas_, uiFont_, x, static_cast<int16_t>(barY + 5),
                     tileW, tileH, menuIcons[i], 20, text(kReaderMenuLabelIds[i]),
                     i == router_.current().focusIndex);
    }
}

RenderResult AppController::notice(StrId message) {
    noticeVisible_ = true;
    drawNoticeDialog(canvas_, uiFont_, text(StrId::kNoticeTitle),
                     text(message), text(StrId::kDevInfoCloseHint), icons::kInfo16);
    return commit(display_sched::RefreshHint::kRegionPartial);
}

void AppController::renderClockHeader() {
    char titleBuf[48];
    if (telemetry_.lunarText && telemetry_.lunarText[0] != '\0') {
        std::snprintf(titleBuf, sizeof(titleBuf), "%s  %s", telemetry_.dateText, telemetry_.lunarText);
    } else {
        std::snprintf(titleBuf, sizeof(titleBuf), "%s", telemetry_.dateText);
    }
    drawHeaderBar(canvas_, uiFont_, titleBuf, telemetry_.clockSource, telemetry_.batteryPct);
}

void AppController::renderClockTimeRegion() {
    canvas_.fillRect(6, 26, 160, 62, false);
    drawBigClockTime(canvas_, 6, 26, 160, 62, telemetry_.timeText);
}

void AppController::renderClockIndoorValues() {
    canvas_.fillRect(176, 42, 116, 28, false);
    char inTempNum[16];
    extractTempDigits(telemetry_.indoorTemp, inTempNum, sizeof(inTempNum));
    gfx::drawDisplayNumerals(canvas_, 180, 44, inTempNum, gfx::DisplayNumeralSize::kMedium, true);

    if (telemetry_.indoorHumi && telemetry_.indoorHumi[0] != '\0') {
        const uint16_t hw = uiFont_.measureText(telemetry_.indoorHumi);
        uiFont_.drawText(canvas_, static_cast<int16_t>(289 - static_cast<int16_t>(hw)),
                         50, telemetry_.indoorHumi, true);
    }
}

void AppController::renderClockOutdoorSection() {
    canvas_.fillRect(176, 76, 116, 48, false);
    const char* condSrc = (telemetry_.outdoorCond && telemetry_.outdoorCond[0] != '\0')
                              ? telemetry_.outdoorCond
                              : telemetry_.outdoorWeather;
    canvas_.drawBitmap1BppProgmem(178, 78, weatherIcon16ByCode(telemetry_.outdoorCondCode, condSrc), 16, 16, true);
    uiFont_.drawText(canvas_, 196, 80, text(StrId::kClockOutdoor), true);

    const bool hasOut = telemetry_.outdoorWeather && telemetry_.outdoorWeather[0] != '\0' &&
                        std::strcmp(telemetry_.outdoorWeather, "--") != 0;
    if (hasOut) {
        char outTempNum[16];
        const char* tempSrc = (telemetry_.outdoorTemp && telemetry_.outdoorTemp[0] != '\0')
                                  ? telemetry_.outdoorTemp
                                  : telemetry_.outdoorWeather;
        extractTempDigits(tempSrc, outTempNum, sizeof(outTempNum));
        gfx::drawDisplayNumerals(canvas_, 180, 97, outTempNum, gfx::DisplayNumeralSize::kMedium, true);

        char outCond[24];
        if (telemetry_.outdoorCond && telemetry_.outdoorCond[0] != '\0') {
            std::snprintf(outCond, sizeof(outCond), "%s", telemetry_.outdoorCond);
        } else {
            extractConditionText(telemetry_.outdoorWeather, outCond, sizeof(outCond));
        }
        if (outCond[0] != '\0') {
            const uint16_t cw = uiFont_.measureText(outCond);
            const int16_t cx = static_cast<int16_t>(289 - static_cast<int16_t>(cw));
            if (cx > 232) {
                uiFont_.drawTextEllipsis(canvas_, cx, 102, static_cast<uint16_t>(289 - cx), outCond, true);
            }
        }
    } else {
        uiFont_.drawText(canvas_, 180, 100, "--", true);
    }
}

void AppController::renderClockFull() {
    // Divider-based visual hierarchy: no nested boxes, modern 44px bold sans numerals.
    renderClockHeader();

    // Left hero clock zone (x=6..166): 44px bold numerals + dotted rule + UTC & weather switch hint
    renderClockTimeRegion();
    canvas_.drawDottedHLine(10, 94, 152, 2, true);

    char zone[16];
    formatZone(zone, sizeof(zone), config_->utcOffsetMinutes);
    uiFont_.drawText(canvas_, 10, 102, zone, true);

    const char* swHint = text(StrId::kClockToWeatherHint);
    const uint16_t swW = uiFont_.measureText(swHint);
    const int16_t swX = static_cast<int16_t>(162 - static_cast<int16_t>(swW));
    if (swX > 82) {
        uiFont_.drawText(canvas_, swX, 102, swHint, true);
    }

    // Crisp vertical divider separating time from indoor/outdoor telemetry
    canvas_.drawVLine(172, 25, 96, true);

    // Right-top: Indoor sensor (SHT30)
    canvas_.drawBitmap1BppProgmem(178, 25, icons::kThermometer16, 16, 16, true);
    uiFont_.drawText(canvas_, 196, 27, text(StrId::kClockIndoor), true);
    renderClockIndoorValues();

    // Dotted horizontal separator between Indoor and Outdoor
    canvas_.drawDottedHLine(180, 73, 108, 2, true);

    // Right-bottom: Outdoor weather
    renderClockOutdoorSection();
    snapshotTelemetryHashes(PageId::kClock);
}

void AppController::renderWeatherOutdoorSection() {
    canvas_.fillRect(0, 21, gfx::Canvas::kWidth, 73, false);

    const bool hasStructured = telemetry_.outdoorTemp && telemetry_.outdoorTemp[0] != '\0';
    const bool hasDetail = telemetry_.outdoorDetail && telemetry_.outdoorDetail[0] != '\0';
    const bool hasSummary = telemetry_.outdoorWeather && telemetry_.outdoorWeather[0] != '\0' &&
                            std::strcmp(telemetry_.outdoorWeather, "--") != 0;
    const bool hasAnyOutdoor = hasStructured || hasDetail || hasSummary;

    if (!hasAnyOutdoor) {
        canvas_.drawBitmap1BppProgmem(12, 42, icons::kWeather24, 24, 24, true);
        uiFont_.drawTextEllipsis(canvas_, 46, 48, 240, text(StrId::kWeatherNoData), true);
        return;
    }

    // Left current-weather panel (x=6..126): 24px Lucide icon + 20px bold temp + city/condition + extra
    const char* condSrc = (telemetry_.outdoorCond && telemetry_.outdoorCond[0] != '\0')
                              ? telemetry_.outdoorCond
                              : (hasDetail ? telemetry_.outdoorDetail : telemetry_.outdoorWeather);
    canvas_.drawBitmap1BppProgmem(8, 28, weatherIcon24ByCode(telemetry_.outdoorCondCode, condSrc), 24, 24, true);

    char tempNum[16];
    extractTempDigits(hasStructured ? telemetry_.outdoorTemp
                                    : (hasDetail ? telemetry_.outdoorDetail : telemetry_.outdoorWeather),
                      tempNum, sizeof(tempNum));
    gfx::drawDisplayNumerals(canvas_, 38, 30, tempNum, gfx::DisplayNumeralSize::kMedium, true);

    char line1[40]{};
    if (telemetry_.outdoorCity && telemetry_.outdoorCity[0] != '\0' &&
        telemetry_.outdoorCond && telemetry_.outdoorCond[0] != '\0') {
        std::snprintf(line1, sizeof(line1), "%s  %s", telemetry_.outdoorCond, telemetry_.outdoorCity);
    } else if (telemetry_.outdoorCond && telemetry_.outdoorCond[0] != '\0') {
        std::snprintf(line1, sizeof(line1), "%s", telemetry_.outdoorCond);
    } else if (hasDetail) {
        std::snprintf(line1, sizeof(line1), "%s", telemetry_.outdoorDetail);
    } else {
        std::snprintf(line1, sizeof(line1), "%s", telemetry_.outdoorWeather);
    }
    uiFont_.drawTextEllipsis(canvas_, 8, 59, 118, line1, true);

    if (telemetry_.outdoorExtra && telemetry_.outdoorExtra[0] != '\0') {
        uiFont_.drawTextEllipsis(canvas_, 8, 76, 118, telemetry_.outdoorExtra, true);
    }

    // Crisp vertical divider separating current weather from 3-day forecast
    canvas_.drawVLine(132, 25, 65, true);

    // Right 3-day forecast rows (x=138..290)
    bool hasAnyForecast = false;
    for (int i = 0; i < 3; ++i) {
        if ((telemetry_.forecastDays[i].label && telemetry_.forecastDays[i].label[0] != '\0') ||
            (telemetry_.forecastLines[i] && telemetry_.forecastLines[i][0] != '\0')) {
            hasAnyForecast = true;
            break;
        }
    }
    if (!hasAnyForecast) {
        uiFont_.drawTextEllipsis(canvas_, 140, 48, 148, text(StrId::kWeatherNoData), true);
    } else {
        for (int i = 0; i < 3; ++i) {
            const int16_t ry = static_cast<int16_t>(26 + i * 22);
            const auto& d = telemetry_.forecastDays[i];
            const bool hasDay = d.label && d.label[0] != '\0';
            const bool hasLine = telemetry_.forecastLines[i] && telemetry_.forecastLines[i][0] != '\0';
            if (hasDay) {
                uiFont_.drawTextEllipsis(canvas_, 138, static_cast<int16_t>(ry + 2), 34, d.label, true);
                canvas_.drawBitmap1BppProgmem(173, ry, weatherIcon16ByCode(d.condCode, d.cond), 16, 16, true);
                int16_t rightEdge = 289;
                if (d.tempRange && d.tempRange[0] != '\0') {
                    const uint16_t rw = uiFont_.measureText(d.tempRange);
                    const int16_t rx = static_cast<int16_t>(rightEdge - static_cast<int16_t>(rw));
                    uiFont_.drawText(canvas_, rx, static_cast<int16_t>(ry + 2), d.tempRange, true);
                    rightEdge = static_cast<int16_t>(rx - 4);
                }
                if (d.cond && d.cond[0] != '\0' && rightEdge > 196) {
                    uiFont_.drawTextEllipsis(canvas_, 192, static_cast<int16_t>(ry + 2),
                                             static_cast<uint16_t>(rightEdge - 192), d.cond, true);
                }
            } else if (hasLine) {
                canvas_.drawBitmap1BppProgmem(137, ry,
                                              weatherIcon16(telemetry_.forecastLines[i]), 16, 16, true);
                uiFont_.drawTextEllipsis(canvas_, 156, static_cast<int16_t>(ry + 2), 133,
                                         telemetry_.forecastLines[i], true);
            }
            if (i < 2 && (hasDay || hasLine)) {
                canvas_.drawDottedHLine(138, static_cast<int16_t>(ry + 19), 151, 3, true);
            }
        }
    }
}

void AppController::renderWeatherIndoorStrip() {
    canvas_.fillRect(26, 102, 266, 22, false);
    char inBuf[72];
    if (telemetry_.indoorRange && telemetry_.indoorRange[0] != '\0') {
        std::snprintf(inBuf, sizeof(inBuf), "%s %s %s  %s %s",
                      text(StrId::kClockIndoor), telemetry_.indoorTemp, telemetry_.indoorHumi,
                      text(StrId::kWeatherDayPrefix), telemetry_.indoorRange);
    } else {
        std::snprintf(inBuf, sizeof(inBuf), text(StrId::kWeatherIndoorFmt),
                      telemetry_.indoorTemp, telemetry_.indoorHumi);
    }
    uiFont_.drawTextEllipsis(canvas_, 28, 106, 262, inBuf, true);
}

void AppController::renderWeatherFull() {
    drawHeaderBar(canvas_, uiFont_, text(StrId::kWeatherHeader), telemetry_.timeText, telemetry_.batteryPct);
    renderWeatherOutdoorSection();

    // Bottom horizontal divider + indoor telemetry & daily range
    canvas_.drawHLine(layout::kMarginX, 95, static_cast<int16_t>(gfx::Canvas::kWidth - layout::kMarginX * 2), true);
    canvas_.drawBitmap1BppProgmem(8, 104, icons::kThermometer16, 16, 16, true);
    renderWeatherIndoorStrip();
    snapshotTelemetryHashes(PageId::kWeather);
}

void AppController::renderTransferFull() {
    const char* ip = (telemetry_.ipAddress && telemetry_.ipAddress[0] != '\0')
                         ? telemetry_.ipAddress
                         : "";
    const char* pass = (telemetry_.hotspotKey && telemetry_.hotspotKey[0] != '\0')
                           ? telemetry_.hotspotKey
                           : "";
    const char* pin = (telemetry_.webPassword && telemetry_.webPassword[0] != '\0')
                          ? telemetry_.webPassword
                          : "";
    const bool ap = pass[0] != '\0';
    const bool ready = pin[0] != '\0';
    const char* ssid = (telemetry_.wifiSsid && telemetry_.wifiSsid[0] != '\0')
                           ? telemetry_.wifiSsid
                           : (ap ? app_info::kApSsid : text(StrId::kTransferLanLabel));

    const char* badge = "...";
    if (ready) {
        if (ap) {
            badge = text(transferShowWebQr_ ? StrId::kTransferQrWebAp : StrId::kTransferQrWifi);
        } else {
            badge = text(StrId::kTransferQrWebSta);
        }
    }
    drawHeaderBar(canvas_, uiFont_, text(StrId::kTransferHeader), badge);

    if (!ready) {
        canvas_.drawBitmap1BppProgmem(10, 36, icons::kWifi16, 16, 16, true);
        const char* statusMsg = ip[0] ? text(StrId::kTransferConnecting) : text(StrId::kTransferError);
        uiFont_.drawTextEllipsis(canvas_, 30, 38, 254, statusMsg, true);
        if (telemetry_.wifiSsid && telemetry_.wifiSsid[0] != '\0') {
            char ssidLine[56];
            std::snprintf(ssidLine, sizeof(ssidLine), "SSID: %s", telemetry_.wifiSsid);
            uiFont_.drawTextEllipsis(canvas_, 30, 58, 254, ssidLine, true);
        }
        canvas_.drawDottedHLine(8, 98, 280, 2, true);
        uiFont_.drawTextEllipsis(canvas_, 12, 106, 272, text(StrId::kTransferBackHint), true);
        return;
    }

    char qrPayload[112]{};
    const bool showWebQr = !ap || transferShowWebQr_;
    bool hasPayload = false;
    if (showWebQr) {
        if (ip[0] != '\0') {
            std::snprintf(qrPayload, sizeof(qrPayload), "http://%s", ip);
            hasPayload = true;
        }
    } else {
        hasPayload = gfx::QrCode::formatWifiPayload(ssid, pass, qrPayload, sizeof(qrPayload));
    }

    gfx::QrCode qr;
    if (hasPayload) {
        (void)qr.encode(qrPayload);
    }

    // Right 108x108 QR zone (x=188..295, y=20..127) separated by crisp 1px rule at x=186.
    canvas_.drawVLine(186, 24, 98, true);
    drawQrCode(canvas_, 188, 20, 108, 108, qr);
    // Keep QR code black-on-white when Dark Display inverts the panel output.
    if (config_->invertDisplay) {
        canvas_.invertRect(188, 20, 108, 108);
    }

    char pinDisplay[20]{};
    if (std::strlen(pin) == 6u) {
        std::snprintf(pinDisplay, sizeof(pinDisplay), "%.3s %.3s", pin, pin + 3);
    } else {
        std::snprintf(pinDisplay, sizeof(pinDisplay), "%s", pin);
    }

    auto drawPinBadge = [&](int16_t y) {
        constexpr int16_t kTagX = 8;
        constexpr int16_t kTagW = 30;
        constexpr int16_t kBoxH = 16;
        canvas_.fillRect(kTagX, y, kTagW, kBoxH, true);
        const uint16_t tagTextW = uiFont_.measureText("PIN");
        uiFont_.drawText(canvas_,
                         static_cast<int16_t>(kTagX + (kTagW - static_cast<int16_t>(tagTextW)) / 2),
                         static_cast<int16_t>(y + (kBoxH - uiFont_.pixelSize()) / 2),
                         "PIN", false);

        const uint16_t pinW = uiFont_.measureText(pinDisplay);
        int16_t valW = static_cast<int16_t>(pinW + 16);
        if (valW < 74) valW = 74;
        if (valW > 140) valW = 140;
        const int16_t valX = static_cast<int16_t>(kTagX + kTagW);
        canvas_.drawRect(valX, y, valW, kBoxH, true);
        const int16_t textY = static_cast<int16_t>(y + (kBoxH - uiFont_.pixelSize()) / 2);
        uiFont_.drawTextCentered(canvas_, static_cast<int16_t>(valX + 4), textY,
                                 static_cast<uint16_t>(valW - 8), pinDisplay, true);
    };

    char urlLine[40];
    std::snprintf(urlLine, sizeof(urlLine), "http://%s", ip[0] ? ip : "192.168.4.1");

    if (ap) {
        // Left active-group accent bar linking active QR to its credential group.
        if (!transferShowWebQr_) {
            canvas_.fillRect(2, 24, 2, 29, true);
        } else {
            canvas_.fillRect(2, 62, 2, 35, true);
        }
        canvas_.drawBitmap1BppProgmem(8, 22, icons::kWifi16, 16, 16, true);
        uiFont_.drawTextEllipsis(canvas_, 28, 24, 152, ssid, true);

        char passLine[48];
        std::snprintf(passLine, sizeof(passLine), "%s: %s", text(StrId::kTransferPassLabel), pass);
        uiFont_.drawTextEllipsis(canvas_, 8, 41, 172, passLine, true);

        canvas_.drawDottedHLine(8, 57, 172, 2, true);

        canvas_.drawBitmap1BppProgmem(8, 61, icons::kLink16, 16, 16, true);
        uiFont_.drawTextEllipsis(canvas_, 28, 63, 152, urlLine, true);
        drawPinBadge(81);
        uiFont_.drawTextEllipsis(canvas_, 8, 109, 172, text(StrId::kTransferSwitchHint), true);
    } else {
        canvas_.drawBitmap1BppProgmem(8, 24, icons::kWifi16, 16, 16, true);
        uiFont_.drawTextEllipsis(canvas_, 28, 26, 152, ssid, true);

        canvas_.drawBitmap1BppProgmem(8, 43, icons::kLink16, 16, 16, true);
        uiFont_.drawTextEllipsis(canvas_, 28, 45, 152, urlLine, true);

        canvas_.drawDottedHLine(8, 63, 172, 2, true);

        drawPinBadge(72);
        uiFont_.drawTextEllipsis(canvas_, 8, 109, 172, text(StrId::kTransferBackHint), true);
    }
}

}  // namespace ui

#include "app_controller.h"

#include <cstdio>
#include <cstring>
#include "app_info.h"
#include "icons.h"
#include "qr_code.h"
#include "telemetry.h"
#include "widgets.h"
#include "view_helpers.h"

namespace ui {

namespace {

constexpr uint16_t kModeCount = 5;
constexpr uint16_t kModeLastReadIdx = 5;
constexpr uint16_t kModeItemCount = 6;  // 5 mode tiles + bottom "Last Read" bar
const StrId kModeLabelIds[kModeCount] = {
    StrId::kModeRead, StrId::kModeClock, StrId::kModeWeather, StrId::kModeSync, StrId::kModeSetup};
const uint8_t* const kModeIcons[kModeCount] = {
    icons::kFolder24, icons::kClock24, icons::kWeather24, icons::kTransfer24, icons::kSettings24};
const PageId kModeTargets[kModeCount] = {
    PageId::kLibrary, PageId::kClock, PageId::kWeather, PageId::kTransfer, PageId::kSettings};

constexpr uint16_t kReaderMenuCount = 5;
const StrId kReaderMenuLabelIds[kReaderMenuCount] = {
    StrId::kMenuToc, StrId::kMenuJump, StrId::kMenuType, StrId::kMenuBooks, StrId::kMenuMore};
const uint8_t* const kReaderMenuIcons[kReaderMenuCount] = {
    icons::kToc20, icons::kProgress20, icons::kLayout20, icons::kBook20, icons::kMore20};

constexpr int16_t kModeTileW = 54;
constexpr int16_t kModeTileH = 68;
constexpr int16_t kModeTileGap = 4;
constexpr int16_t kModeTileY = 24;
constexpr int16_t kModeTileStartX = 5;
constexpr int16_t kLastReadBarY = 98;
constexpr int16_t kLastReadBarH = 24;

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
    lc.fontIdentity = hal::checksum32(cfg.activeFontPath, std::strlen(cfg.activeFontPath));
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

}  // namespace

AppController::AppController(gfx::Canvas& canvas, const gfx::FontRenderer& bodyFont,
                             display_sched::RefreshScheduler& scheduler,
                             const gfx::FontRenderer* uiFont)
    : canvas_(canvas),
      font_(bodyFont),
      uiFont_(uiFont ? *uiFont : bodyFont),
      scheduler_(scheduler) {}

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
    hasPreviousPosition_ = false;
    if (path != config_->lastBookPath) config_->setLastBook(path, fromSd);
    config_->lastBookOffset = readerEngine_->currentByteOffset();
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
    config_->lastBookOffset = readerEngine_->currentByteOffset();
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

void AppController::bindReader(reader::ReaderEngine* engine, const char* bookTitle) {
    readerEngine_ = engine;
    if (bookTitle) {
        std::snprintf(activeBookName_, sizeof(activeBookName_), "%s", bookTitle);
        boundBookTitle_ = activeBookName_;
    }
    applyConfigToReader();
}

RenderResult AppController::init(PageId startPage) {
    router_.resetTo(startPage, 0);
    choosingDelete_ = noticeVisible_ = false;
    quickSleepNotice_ = false;
    settingsOverlay_ = SettingsOverlay::kNone;
    resetConfirmOkSelected_ = false;
    libraryDeleteConfirm_ = false;
    libraryDeleteOkSelected_ = false;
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

RenderResult AppController::refreshTelemetryPage() {
    const auto page = router_.current().page;
    if (page != PageId::kClock && page != PageId::kWeather && page != PageId::kModeSelect)
        return {hal::RefreshMode::kNone, {}, page, router_.current().focusIndex};
    renderCurrentPageFull();
    return commit(display_sched::RefreshHint::kRegionPartial);
}

RenderResult AppController::renderSleepScreen(SleepReason reason, bool saved) {
    canvas_.setPortrait(false);
    StrId titleId = StrId::kQuickSleepTitle;
    if (reason == SleepReason::kAutoTimeout) {
        titleId = StrId::kSetAutoSleep;
    } else if (reason == SleepReason::kLowBattery) {
        titleId = StrId::kSleepLowBatTitle;
    }
    char subtitleBuf[80]{};
    const char* subtitle = text(saved ? StrId::kQuickSleepMsg : StrId::kSaveFailed);
    if (saved && reason != SleepReason::kLowBattery &&
        router_.current().page == PageId::kReader &&
        readerEngine_ && readerEngine_->isOpen()) {
        const char* title = boundBookTitle_ ? boundBookTitle_ : text(StrId::kDefaultBookTitle);
        const unsigned pct = static_cast<unsigned>(readerEngine_->progressPercent());
        if (telemetry_.sessionTimeText && telemetry_.sessionTimeText[0] != '\0') {
            std::snprintf(subtitleBuf, sizeof(subtitleBuf), "%s %u%% (%s)",
                          title, pct, telemetry_.sessionTimeText);
        } else {
            std::snprintf(subtitleBuf, sizeof(subtitleBuf), "%s %u%%", title, pct);
        }
        subtitle = subtitleBuf;
    }
    drawSleepScreen(canvas_, uiFont_, text(titleId), subtitle,
                    text(StrId::kSleepWakeHint), telemetry_.timeText, telemetry_.batteryPct);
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
    const auto& cur = router_.current();
    const RenderResult unchanged{hal::RefreshMode::kNone, {}, cur.page, cur.focusIndex};
    if (cur.page != PageId::kReader || !delta) return unchanged;
    const auto before = readerPage();
    if (readerEngine_ && readerEngine_->isOpen()) {
        if (!readerEngine_->turnPages(delta)) return unchanged;
    } else {
        int32_t target = readerPage_ + delta;
        readerPage_ = target < 1 ? 1 : (target > readerTotalPages_ ? readerTotalPages_ : target);
    }
    const auto after = readerPage();
    if (before == after) return unchanged;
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
        if (ev != input::InputEvent::kMidHold2s && ev != input::InputEvent::kRightHold2s)
            return forceFullRedraw();
    }

    if (ev == input::InputEvent::kMidHold2s || ev == input::InputEvent::kRightHold2s) {
        choosingDelete_ = libraryDeleteConfirm_ = libraryDeleteOkSelected_ = false;
    }

    // Global V1.4 rule: Middle button held >= 2s immediately enters Mode Select from anywhere.
    if (ev == input::InputEvent::kMidHold2s) {
        flushPendingLayoutIfNeeded();
        if (session_.dirty()) {
            recordReaderProgress(true);
        }
        if (router_.current().page != PageId::kModeSelect || quickSleepNotice_ ||
            settingsOverlay_ != SettingsOverlay::kNone || libraryDeleteConfirm_) {
            router_.resetTo(PageId::kModeSelect, 0);
            quickSleepNotice_ = false;
            settingsOverlay_ = SettingsOverlay::kNone;
            libraryDeleteConfirm_ = false;
            renderCurrentPageFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        return unchanged();
    }

    // Global V1.4 rule: Right button held >= 2s triggers configured shortcut.
    if (ev == input::InputEvent::kRightHold2s) {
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
        // Default 0 = QuickSleep
        quickSleepNotice_ = !quickSleepNotice_;
        if (quickSleepNotice_) {
            const bool wasPortrait = canvas_.isPortrait();
            if (wasPortrait) {
                canvas_.setPortrait(false);
                canvas_.clear(true);
            }
            drawConfirmDialog(canvas_, uiFont_, text(StrId::kQuickSleepTitle),
                              text(StrId::kQuickSleepMsg), text(StrId::kQuickSleepStay),
                              text(StrId::kQuickSleepOk), false);
            return commit(wasPortrait ? display_sched::RefreshHint::kForceFullClean
                                      : display_sched::RefreshHint::kRegionPartial);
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
        case PageId::kJump: return handleJump(ev);
        case PageId::kToc: return handleToc(ev);
        case PageId::kLibrary: return handleLibrary(ev);
        case PageId::kSettings: return handleSettings(ev);
        case PageId::kClock:
        case PageId::kWeather:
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
                    // Web requests reuse the directory buffer. Discard any stale selection.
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
            router_.showReader();
        } else {
            const PageId target = kModeTargets[cur.focusIndex];
            if (target == PageId::kLibrary && library_ && library_->supportsFileManager()) {
                library_->browseRoot();
            }
            if (target == PageId::kTransfer) {
                transferShowWebQr_ = false;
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
        // V1.4: Middle 0.5-2s in Reader returns to Library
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
    } else if (ev == input::InputEvent::kRightLong) {
        // V1.4: Right 0.5-2s opens Reader Menu (landscape-only UI)
        router_.pushOrReplace(PageId::kReaderMenu, 0);
        if (config_->readerPortrait()) {
            canvas_.setPortrait(false);
            canvas_.clear(true);
            renderReaderMenuOverlay();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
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
        if (item == 0 && chapters_) {  // TOC
            if (!chapters_->isComplete() && library_ && library_->activeStream()) {
                // Bound foreground work. The scheduler continues scanning while the TOC is visible.
                chapters_->scanStep(*library_->activeStream(), 8192u);
            }
            if (chapters_->count() > 0 || !chapters_->isComplete()) {
                router_.pop();
                router_.pushOrReplace(PageId::kToc, 0);
                renderCurrentPageFull();
                return commit(display_sched::RefreshHint::kForceFullClean);
            }
        }
        if (item == 1 && readerEngine_ && readerEngine_->isOpen()) {
            router_.pop();
            router_.pushOrReplace(PageId::kJump, 0);
            renderCurrentPageFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        if (item == 2) {  // Type -> open Reader Layout options sub-page
            router_.pop();
            router_.pushOrReplace(PageId::kReaderLayout, 0);
            renderCurrentPageFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        if (item == 3) {  // Books -> File Manager / Library
            if (session_.dirty()) recordReaderProgress(true);
            router_.pop();
            if (library_ && library_->supportsFileManager()) {
                library_->browseRoot();
                router_.push(PageId::kLibrary, 0);
            } else {
                router_.push(PageId::kLibrary, activeBookIndex_);
            }
            renderCurrentPageFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        if (item == 4 && bookmarks_ && readerEngine_ && readerEngine_->isOpen()) {  // Toggle bookmark
            if (session_.active() && !library_->activeBookmarkStore()) return notice(StrId::kSaveFailed);
            if (!readerEngine_->currentFileSize()) return notice(StrId::kOpenFailed);
            if (bookmarks_->count() == reader::BookmarkStore::kMaxBookmarks &&
                !bookmarks_->contains(readerEngine_->currentByteOffset())) return notice(StrId::kBookmarkFull);
            bookmarks_->toggle(readerEngine_->currentByteOffset());
            recordReaderProgress(true);
            if (session_.dirty()) return notice(StrId::kSaveFailed);
        }
        // Close menu and redraw reader cleanly (full waveform removes black tile ghosting)
        router_.pop();
        renderReaderFull();
        return commit(display_sched::RefreshHint::kForceFullClean);
    }
    return unchanged();
}

void AppController::renderCurrentPageFull() {
    canvas_.setPortrait(router_.current().page == PageId::kReader && config_->readerPortrait());
    canvas_.clear(true);
    switch (router_.current().page) {
        case PageId::kModeSelect: renderModeSelectFull(); break;
        case PageId::kReader:       renderReaderFull(); break;
        case PageId::kReaderMenu:
            if (!config_->readerPortrait()) {
                renderReaderFull();
            }
            renderReaderMenuOverlay();
            break;
        case PageId::kReaderLayout: renderReaderLayoutFull(); break;
        case PageId::kLibrary:      renderLibraryFull(); break;
        case PageId::kJump:       renderJump(); break;
        case PageId::kToc:        renderTocFull(); break;
        case PageId::kClock:      renderClockFull(); break;
        case PageId::kWeather:    renderWeatherFull(); break;
        case PageId::kTransfer:   renderTransferFull(); break;
        case PageId::kSettings:   renderSettingsFull(); break;
        default:                  renderModeSelectFull(); break;
    }
}

void AppController::renderModeSelectFull() {
    char rightBuf[16];
    std::snprintf(rightBuf, sizeof(rightBuf), "%s %u%%",
                  telemetry_.timeText, static_cast<unsigned>(telemetry_.batteryPct));
    drawHeaderBar(canvas_, uiFont_, text(StrId::kModeHeader), rightBuf);

    for (uint16_t i = 0; i < kModeCount; ++i) {
        renderModeTileAt(i, i == router_.current().focusIndex);
    }
    renderLastReadBar(router_.current().focusIndex == kModeLastReadIdx);
}

void AppController::renderModeTileAt(uint16_t index, bool selected) {
    if (index >= kModeCount) return;
    drawModeTile(canvas_, uiFont_, modeTileX(index), kModeTileY,
                 kModeTileW, kModeTileH, kModeIcons[index], 24, text(kModeLabelIds[index]), selected);
}

void AppController::renderLastReadBar(bool selected) {
    const int16_t x = layout::kMarginX;
    const int16_t w = static_cast<int16_t>(gfx::Canvas::kWidth - layout::kMarginX * 2);
    canvas_.fillRect(x, kLastReadBarY, w, kLastReadBarH, selected);
    if (!selected) {
        canvas_.drawRect(x, kLastReadBarY, w, kLastReadBarH, true);
    }
    const bool fgBlack = !selected;
    const int16_t textY = static_cast<int16_t>(kLastReadBarY + (kLastReadBarH - uiFont_.pixelSize()) / 2);

    const char* bookTitle = boundBookTitle_;
    if (!bookTitle || bookTitle[0] == '\0') {
        bookTitle = (config_->lastBookPath[0] != '\0') ? baseFileName(config_->lastBookPath)
                                                       : text(StrId::kDefaultBookTitle);
    }
    uint8_t pct = 0;
    if (readerEngine_ && readerEngine_->isOpen()) {
        pct = readerEngine_->progressPercent();
    } else if (readerTotalPages_ > 0) {
        pct = static_cast<uint8_t>((static_cast<uint32_t>(readerPage_) * 100u) / readerTotalPages_);
    }

    char rightBuf[12];
    std::snprintf(rightBuf, sizeof(rightBuf), "%u%%", static_cast<unsigned>(pct));
    const uint16_t rw = uiFont_.measureText(rightBuf);
    uiFont_.drawText(canvas_, static_cast<int16_t>(x + w - 6 - static_cast<int16_t>(rw)),
                     textY, rightBuf, fgBlack);

    char leftBuf[64];
    std::snprintf(leftBuf, sizeof(leftBuf), "%s: %s", text(StrId::kModeLastRead), bookTitle);
    const uint16_t maxLeftW = static_cast<uint16_t>(w - 16 - rw);
    uiFont_.drawTextEllipsis(canvas_, static_cast<int16_t>(x + 6), textY, maxLeftW, leftBuf, fgBlack);
}

void AppController::renderReaderFull() {
    const bool portrait = config_->readerPortrait();
    canvas_.setPortrait(portrait);
    canvas_.clear(true);
    if (readerEngine_ && readerEngine_->isOpen()) {
        const reader::LayoutConfig lc = buildLayoutConfig(*config_);
        const int16_t marginX = static_cast<int16_t>((canvas_.width() - lc.maxWidthPx) / 2);
        readerEngine_->renderBody(canvas_, marginX, 4);
        if (!config_->hideStatusBar()) {
            char statusLeft[48];
            const char* title = boundBookTitle_ ? boundBookTitle_ : text(StrId::kDefaultBookTitle);
            const char* bmMark = (bookmarks_ && bookmarks_->contains(readerEngine_->currentByteOffset())) ? "*" : "";
            if (portrait) {
                if (readerEngine_->isIndexComplete()) {
                    std::snprintf(statusLeft, sizeof(statusLeft), "%s%u/%u",
                                  bmMark,
                                  static_cast<unsigned>(readerEngine_->currentPageNumber()),
                                  static_cast<unsigned>(readerEngine_->totalPagesKnown()));
                } else {
                    std::snprintf(statusLeft, sizeof(statusLeft), "%sP%u",
                                  bmMark,
                                  static_cast<unsigned>(readerEngine_->currentPageNumber()));
                }
            } else if (readerEngine_->isIndexComplete()) {
                std::snprintf(statusLeft, sizeof(statusLeft), "%s%u/%u %s",
                              bmMark,
                              static_cast<unsigned>(readerEngine_->currentPageNumber()),
                              static_cast<unsigned>(readerEngine_->totalPagesKnown()),
                              title);
            } else {
                std::snprintf(statusLeft, sizeof(statusLeft), "%sP%u %s",
                              bmMark,
                              static_cast<unsigned>(readerEngine_->currentPageNumber()),
                              title);
            }
            drawReaderStatusBar(canvas_, uiFont_, statusLeft, readerEngine_->progressPercent(),
                                telemetry_.timeText, telemetry_.batteryPct);
        }
        return;
    }

    // Fallback sample text when no ReaderEngine is bound
    char headerLine[48];
    std::snprintf(headerLine, sizeof(headerLine), "[%s] Page %u / %u",
                  kLibraryTitles[activeBookIndex_ % kLibraryCount],
                  static_cast<unsigned>(readerPage_),
                  static_cast<unsigned>(readerTotalPages_));

    const char* lines[6] = {
        headerLine,
        "Native 296x128 monochrome E-Ink UI.",
        "Plan C: 12px margin, 6 lines, crisp.",
        "MID<0.5s:Prev  RIGHT<0.5s:Next",
        "MID 0.5-2s:Library  RIGHT 0.5-2s:Menu",
        "Hold MID 2s:Mode  Hold RIGHT 2s:Sleep",
    };

    for (int i = 0; i < 6; ++i) {
        const int16_t y = static_cast<int16_t>(4 + i * layout::kReaderLineStep);
        font_.drawTextEllipsis(canvas_, layout::kReaderMarginX, y,
                               gfx::Canvas::kWidth - layout::kReaderMarginX * 2,
                               lines[i], true);
    }

    const uint8_t pct = static_cast<uint8_t>(
        (static_cast<uint32_t>(readerPage_) * 100u) / readerTotalPages_);
    drawReaderStatusBar(canvas_, uiFont_, text(StrId::kPreviewChapter), pct,
                        telemetry_.timeText, telemetry_.batteryPct);
}

void AppController::renderReaderMenuOverlay() {
    // Keep 3px white breathing room below the 4th Plan C body line (y=58..73)
    // while clearing y=74..127 so the 5th line (starts at y=76) never peeks above the divider.
    const int16_t clearY = 74;
    const int16_t barY = 77;
    canvas_.fillRect(0, clearY, gfx::Canvas::kWidth,
                     static_cast<int16_t>(gfx::Canvas::kHeight - clearY), false);
    canvas_.drawHLine(0, barY, gfx::Canvas::kWidth, true);
    canvas_.drawHLine(0, static_cast<int16_t>(barY + 1), gfx::Canvas::kWidth, true);

    const int16_t tileW = 54;
    const int16_t tileH = 42;
    const int16_t gap = 4;
    const int16_t startX = 5;
    for (uint16_t i = 0; i < kReaderMenuCount; ++i) {
        const int16_t x = static_cast<int16_t>(startX + i * (tileW + gap));
        drawModeTile(canvas_, uiFont_, x, static_cast<int16_t>(barY + 5),
                     tileW, tileH, kReaderMenuIcons[i], 20, text(kReaderMenuLabelIds[i]),
                     i == router_.current().focusIndex);
    }
}

RenderResult AppController::notice(StrId message) {
    noticeVisible_ = true;
    canvas_.setPortrait(false);
    canvas_.clear(true);
    uiFont_.drawTextEllipsis(canvas_, 12, 44, 272, text(message), true);
    uiFont_.drawTextEllipsis(canvas_, 12, 84, 272, text(StrId::kDevInfoCloseHint), true);
    return commit(display_sched::RefreshHint::kForceFullClean);
}

void AppController::renderClockFull() {
    char header[40];
    std::snprintf(header, sizeof(header), "%s  %s  %u%%", telemetry_.clockSource,
                  telemetry_.dateText, telemetry_.batteryPct);
    drawHeaderBar(canvas_, uiFont_, text(StrId::kClockHeader), header);
    // Left zone: Large bold HH:MM time; Right zone: Indoor vs Outdoor separated per V1.4
    canvas_.drawRect(layout::kMarginX, 26, 150, 94, true);
    drawBigClockTime(canvas_, layout::kMarginX, 26, 150, 72, telemetry_.timeText);
    char sub[32];
    char zone[16];
    formatZone(zone, sizeof(zone), config_->utcOffsetMinutes);
    if (telemetry_.lunarText && telemetry_.lunarText[0] != '\0') {
        const char* shortZone = (std::strncmp(zone, "UTC", 3) == 0) ? (zone + 3) : zone;
        std::snprintf(sub, sizeof(sub), "%s %s", telemetry_.lunarText, shortZone);
    } else {
        std::snprintf(sub, sizeof(sub), "%s", zone);
    }
    const uint16_t subW = uiFont_.measureText(sub);
    const int16_t subX = (subW < 142u)
                             ? static_cast<int16_t>(layout::kMarginX + (150 - static_cast<int16_t>(subW)) / 2)
                             : static_cast<int16_t>(layout::kMarginX + 4);
    uiFont_.drawTextEllipsis(canvas_, subX, 100, 142, sub, true);

    // Indoor sensor block (SHT30)
    canvas_.drawRect(162, 26, 128, 44, true);
    uiFont_.drawTextEllipsis(canvas_, 168, 30, 116, text(StrId::kClockIndoor), true);
    char inBuf[24];
    std::snprintf(inBuf, sizeof(inBuf), "%s  %s", telemetry_.indoorTemp, telemetry_.indoorHumi);
    uiFont_.drawTextEllipsis(canvas_, 168, 48, 116, inBuf, true);

    // Outdoor weather block
    canvas_.drawRect(162, 76, 128, 44, true);
    uiFont_.drawTextEllipsis(canvas_, 168, 80, 116, text(StrId::kClockOutdoor), true);
    uiFont_.drawTextEllipsis(canvas_, 168, 98, 116, telemetry_.outdoorWeather, true);
}

void AppController::renderWeatherFull() {
    drawHeaderBar(canvas_, uiFont_, text(StrId::kWeatherHeader), telemetry_.timeText);
    const bool hasDetail = telemetry_.outdoorDetail && telemetry_.outdoorDetail[0] != '\0';
    const bool hasSummary = telemetry_.outdoorWeather && telemetry_.outdoorWeather[0] != '\0' &&
                            std::strcmp(telemetry_.outdoorWeather, "--") != 0;
    const char* primary = hasDetail ? telemetry_.outdoorDetail
                                    : (hasSummary ? telemetry_.outdoorWeather : text(StrId::kWeatherNoData));
    uiFont_.drawTextEllipsis(canvas_, 8, 24, 280, primary, true);

    bool anyForecast = false;
    for (int i = 0; i < 3; ++i) {
        if (telemetry_.forecastLines[i] && telemetry_.forecastLines[i][0] != '\0') {
            anyForecast = true;
            uiFont_.drawTextEllipsis(canvas_, 8, static_cast<int16_t>(40 + i * 15), 280,
                                     telemetry_.forecastLines[i], true);
        }
    }

    canvas_.drawHLine(layout::kMarginX, 86, gfx::Canvas::kWidth - layout::kMarginX * 2, true);
    char inBuf[48];
    std::snprintf(inBuf, sizeof(inBuf), text(StrId::kWeatherIndoorFmt),
                  telemetry_.indoorTemp, telemetry_.indoorHumi);
    uiFont_.drawTextEllipsis(canvas_, 8, 91, 280, inBuf, true);

    const char* footer = (telemetry_.indoorRange && telemetry_.indoorRange[0] != '\0')
                             ? telemetry_.indoorRange
                             : (anyForecast ? text(StrId::kHintBack) : text(StrId::kHintBack));
    uiFont_.drawTextEllipsis(canvas_, 8, 108, 280, footer, true);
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
                           : (ap ? app_info::kApSsid : "LAN");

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
        const char* statusMsg = ip[0] ? text(StrId::kTransferConnecting) : text(StrId::kTransferError);
        uiFont_.drawTextEllipsis(canvas_, 12, 38, 272, statusMsg, true);
        if (telemetry_.wifiSsid && telemetry_.wifiSsid[0] != '\0') {
            char ssidLine[56];
            std::snprintf(ssidLine, sizeof(ssidLine), "SSID: %s", telemetry_.wifiSsid);
            uiFont_.drawTextEllipsis(canvas_, 12, 58, 272, ssidLine, true);
        }
        uiFont_.drawTextEllipsis(canvas_, 12, 106, 272, text(StrId::kTransferBackHint), true);
        return;
    }

    // Build QR payload: AP defaults to Wi-Fi join QR (toggleable to Web URL QR); STA shows Web URL QR.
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

    // Right 108x108 QR zone (x=188..295, y=20..127) separated by a crisp 1px rule at x=186.
    canvas_.drawVLine(186, 24, 98, true);
    drawQrCode(canvas_, 188, 20, 108, 108, qr);

    // Format 6-digit PIN as "123 456" for effortless reading; keep other lengths verbatim.
    char pinDisplay[20]{};
    if (std::strlen(pin) == 6u) {
        std::snprintf(pinDisplay, sizeof(pinDisplay), "%.3s %.3s", pin, pin + 3);
    } else {
        std::snprintf(pinDisplay, sizeof(pinDisplay), "%s", pin);
    }

    auto drawPinBadge = [&](int16_t y) {
        constexpr int16_t kTagX = 6;
        constexpr int16_t kTagW = 32;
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
        if (valW > 142) valW = 142;
        const int16_t valX = static_cast<int16_t>(kTagX + kTagW);
        canvas_.drawRect(valX, y, valW, kBoxH, true);
        const uint16_t innerMaxW = static_cast<uint16_t>(valW - 8);
        const int16_t textY = static_cast<int16_t>(y + (kBoxH - uiFont_.pixelSize()) / 2);
        if (pinW <= innerMaxW) {
            uiFont_.drawText(canvas_,
                             static_cast<int16_t>(valX + (valW - static_cast<int16_t>(pinW)) / 2),
                             textY, pinDisplay, true);
        } else {
            uiFont_.drawTextEllipsis(canvas_, static_cast<int16_t>(valX + 4),
                                     textY, innerMaxW, pinDisplay, true);
        }
    };

    char urlLine[40];
    std::snprintf(urlLine, sizeof(urlLine), "http://%s", ip[0] ? ip : "192.168.4.1");

    if (ap) {
        // Left active-group accent bar linking the active QR code to its credential group.
        if (!transferShowWebQr_) {
            canvas_.fillRect(2, 24, 2, 28, true);
        } else {
            canvas_.fillRect(2, 62, 2, 34, true);
        }
        uiFont_.drawText(canvas_, 6, 24, "SSID", true);
        uiFont_.drawTextEllipsis(canvas_, 42, 24, 140, ssid, true);

        uiFont_.drawText(canvas_, 6, 40, text(StrId::kTransferPassLabel), true);
        uiFont_.drawTextEllipsis(canvas_, 42, 40, 140, pass, true);

        canvas_.drawHLine(6, 56, 174, true);

        uiFont_.drawTextEllipsis(canvas_, 6, 61, 176, urlLine, true);
        drawPinBadge(79);
        uiFont_.drawTextEllipsis(canvas_, 6, 110, 176, text(StrId::kTransferSwitchHint), true);
    } else {
        uiFont_.drawText(canvas_, 6, 26, "SSID", true);
        uiFont_.drawTextEllipsis(canvas_, 42, 26, 140, ssid, true);

        uiFont_.drawTextEllipsis(canvas_, 6, 44, 176, urlLine, true);

        canvas_.drawHLine(6, 61, 174, true);

        drawPinBadge(70);
        uiFont_.drawTextEllipsis(canvas_, 6, 110, 176, text(StrId::kTransferBackHint), true);
    }
}

}  // namespace ui

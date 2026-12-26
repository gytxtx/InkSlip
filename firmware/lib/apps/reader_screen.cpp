#include "reader_screen.h"
#include "display_time.h"
#include "book_repository.h"
#include "emergency_font.h"
#include "fhs_paths.h"
#include "i18n_generated.h"
#include "icons.h"
#include "system_bar.h"
#include "text_decoder.h"

#include <cstdio>
#include <cstring>

namespace apps {

// Keep the permanent screen in .bss instead of storing its buffers in the image.
ReaderScreen::ReaderScreen() = default;

namespace {
constexpr int16_t kStatusBarH = 16;
constexpr int16_t kLargeStatusBarH = 20;
constexpr uint16_t kLayoutItemCount = 7u;

int16_t statusBarHeightFor(core::Rect viewport) {
    return viewport.h >= 200 ? kLargeStatusBarH : kStatusBarH;
}

services::i18n::Lang activeLang(const services::Config* cfg) {
    return services::i18n::langFromConfig(cfg ? cfg->locale : 0u);
}

const char* encodingLabel(reader::TextEncoding enc, services::i18n::Lang lang) {
    using services::i18n::StrId;
    using services::i18n::tr;
    switch (enc) {
        case reader::TextEncoding::kUtf16LE: return tr(lang, StrId::kReaderEncodingUtf16Le);
        case reader::TextEncoding::kUtf16BE: return tr(lang, StrId::kReaderEncodingUtf16Be);
        case reader::TextEncoding::kUtf8:
        default: return tr(lang, StrId::kReaderEncodingUtf8);
    }
}

const char* encodingPrefLabel(reader::EncodingPreference pref, services::i18n::Lang lang) {
    using services::i18n::StrId;
    using services::i18n::tr;
    switch (pref) {
        case reader::EncodingPreference::kUtf8: return tr(lang, StrId::kReaderEncodingUtf8);
        case reader::EncodingPreference::kUtf16LE: return tr(lang, StrId::kReaderEncodingUtf16Le);
        case reader::EncodingPreference::kUtf16BE: return tr(lang, StrId::kReaderEncodingUtf16Be);
        case reader::EncodingPreference::kAuto:
        default: return tr(lang, StrId::kReaderEncodingAuto);
    }
}

const char* layoutPresetLabel(uint8_t layoutVal, services::i18n::Lang lang) {
    using services::i18n::StrId;
    using services::i18n::tr;
    switch (static_cast<services::LayoutPreset>(layoutVal)) {
        case services::LayoutPreset::kCompact: return tr(lang, StrId::kSettingsLayoutCmp);
        case services::LayoutPreset::kComfort: return tr(lang, StrId::kSettingsLayoutCmf);
        case services::LayoutPreset::kLarge: return tr(lang, StrId::kSettingsLayoutLrg);
        case services::LayoutPreset::kStandard:
        default: return tr(lang, StrId::kSettingsLayoutStd);
    }
}

void drawSubViewHeader(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect vp,
                       const char* title, const char* rightText) {
    const int16_t h = compositor::SystemBar::heightFor(vp);
    canvas.fillRect(0, 0, vp.w, h, false);
    const int16_t marginX = compositor::SystemBar::marginXFor(vp);
    const int16_t textY = static_cast<int16_t>((h - 2 - 12) / 2);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    int16_t rightEdge = static_cast<int16_t>(vp.w - marginX);
    if (rightText && rightText[0]) {
        const uint16_t rw = font.measureText(rightText);
        const int16_t rx = static_cast<int16_t>(rightEdge - static_cast<int16_t>(rw));
        if (rx > marginX + 24) {
            font.drawText(canvas, rx, textY, rightText, true);
            rightEdge = static_cast<int16_t>(rx - 6);
        }
    }
    if (title && title[0] && rightEdge > marginX + 12) {
        font.drawTextEllipsis(canvas, marginX, textY,
                              static_cast<uint16_t>(rightEdge - marginX), title, true);
    }
    if (vp.w > marginX * 2) {
        canvas.drawHLine(marginX, static_cast<int16_t>(h - 2),
                         static_cast<int16_t>(vp.w - marginX * 2), true);
    }
    font.setTargetPixelSize(prevPx);
}

constexpr int16_t kNoChapter = -1;
constexpr int16_t kScanning = -2;
constexpr int16_t kChapterLimit = -3;

int16_t chapterAt(const reader::ChapterScanner& chapters, uint32_t offset) {
    if (chapters.cursor() <= offset) {
        if (!chapters.isComplete()) return kScanning;
        if (chapters.count() == reader::ChapterScanner::kMaxChapters) return kChapterLimit;
    }
    for (uint16_t i = chapters.count(); i > 0; --i) {
        if (chapters.entry(i - 1).byteOffset <= offset) return static_cast<int16_t>(i - 1);
    }
    return kNoChapter;
}

int16_t summaryHeight(core::Rect vp) { return vp.w < 200 ? 64 : 34; }

// Main UI font chains always end in the embedded Emergency Font. Keep reader pagination and
// body rendering independent from any custom UI font while sharing that Emergency fallback.
const gfx::IFontSource* readerFallbackSource(const gfx::FontRenderer& font) {
    const gfx::IFontSource* fallback = font.fallbackSource();
    return fallback ? fallback : font.primarySource();
}
}  // namespace

unsigned ReaderScreen::progressPercent(const runtime::ReaderWorkspace& ws) const {
    return ws.doc.size() ? static_cast<unsigned>(static_cast<uint64_t>(page_.nextOffset) * 100u /
                                                 ws.doc.size()) : 100u;
}

void ReaderScreen::formatPage(const runtime::ReaderWorkspace& ws, char* out, size_t size) const {
    const auto& index = ws.pageIndex;
    const unsigned long number = currentPage_ + 1u;
    if (!index.isComplete() && index.nextOffset() <= currentOffset_) {
        std::snprintf(out, size, services::i18n::tr(activeLang(cfgRef_), services::i18n::StrId::kReaderIndexingFmt),
                      progressPercent(ws));
    } else if (index.isComplete() && index.indexedPages()) {
        std::snprintf(out, size, "%lu/%lu", number, static_cast<unsigned long>(index.indexedPages()));
    } else {
        std::snprintf(out, size, "P.%lu", number);
    }
}

void ReaderScreen::drawMenuSummary(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                                   core::Rect box) const {
    const auto* ws = workspace();
    if (!ws) return;
    using services::i18n::StrId;
    using services::i18n::tr;
    const auto lang = activeLang(cfgRef_);
    const bool narrow = box.w < 200;
    const int16_t x = compositor::SystemBar::marginXFor(box);
    const int16_t y = box.y + 8;
    const int16_t right = box.right() - x;
    const int16_t timeY = narrow ? y + 45 : y;
    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    int16_t edge = battery_.draw(canvas, font, x + 36, right, timeY);
    const char* time = clockText_[0] ? clockText_ : "--:--";
    const int16_t timeX = narrow ? x : static_cast<int16_t>(edge - font.measureText(time));
    font.drawText(canvas, timeX, timeY, time, true);

    char page[32];
    formatPage(*ws, page, sizeof(page));
    const int16_t pageY = narrow ? y + 30 : y + 16;
    edge = right;
    if (ws->pageIndex.isComplete() || ws->pageIndex.nextOffset() > currentOffset_) {
        char pct[8];
        std::snprintf(pct, sizeof(pct), "%u%%", progressPercent(*ws));
        edge -= font.measureText(pct);
        font.drawText(canvas, edge, pageY, pct, true);
        edge -= 8;
    }
    const int16_t pageX = narrow ? x : static_cast<int16_t>(edge - font.measureText(page));
    font.drawTextEllipsis(canvas, pageX, pageY, edge - pageX, page, true);

    // User text may need glyphs outside the Emergency Font. Use the Reading External Font when
    // available, otherwise the active UI font chain, with Emergency Font as the final fallback.
    const gfx::IFontSource* titlePrimary =
        ws->externalFont.isOpen() ? static_cast<const gfx::IFontSource*>(&ws->externalFont)
                                  : font.primarySource();
    const gfx::IFontSource* titleFallback =
        ws->externalFont.isOpen()
            ? readerFallbackSource(font)
            : (font.fallbackSource() ? font.fallbackSource() : font.primarySource());
    const gfx::FontRenderer textFont(titlePrimary, titleFallback);
    textFont.setTargetPixelSize(12);
    textFont.drawTextEllipsis(canvas, x, y, (narrow ? right : timeX - 8) - x, barTitle(), true);
    const int16_t idx = chapterAt(ws->chapters, currentOffset_);
    const auto* chapter = idx >= 0 ? ws->chapters.entry(idx).title
                                   : tr(lang, idx == kChapterLimit ? StrId::kReaderLimit :
                                              idx == kScanning ? StrId::kReaderScanning : StrId::kReaderNoChapter);
    textFont.drawTextEllipsis(canvas, x, y + 15, (narrow ? right : pageX - 8) - x, chapter, true);
    font.setTargetPixelSize(prevPx);
}

core::Rect ReaderScreen::ReaderMenuOverlay::bounds(core::Rect viewport) const {
    if (viewport.empty()) return {};
    const int16_t dockH = viewport.h > viewport.w ? 16 + kItemCount * 22
                                                 : 13 + (viewport.h >= 200 ? 52 : 42);
    const int16_t h = dockH + summaryHeight(viewport);
    return h < viewport.h ? core::Rect{0, static_cast<int16_t>(viewport.h - h), viewport.w, h}
                          : viewport;
}

void ReaderScreen::ReaderMenuOverlay::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                                             core::Rect viewport, core::Rect /*damage*/) {
    const core::Rect box = bounds(viewport);
    if (box.empty()) return;

    if (!owner_) return;
    const auto lang = activeLang(owner_->cfgRef_);
    const auto* ws = owner_->workspace();
    const bool bookmarked = ws && ws->state.containsBookmark(owner_->currentOffset_);
    using services::i18n::StrId;
    using services::i18n::tr;

    // 3px white moat at top + 2px crisp black divider (ADR-0022).
    canvas.fillRect(box, false);
    int16_t divY = static_cast<int16_t>(box.y + 3);
    canvas.drawHLine(box.x, divY, box.w, true);
    canvas.drawHLine(box.x, static_cast<int16_t>(divY + 1), box.w, true);

    owner_->drawMenuSummary(canvas, font, box);
    divY = static_cast<int16_t>(divY + summaryHeight(viewport));
    const int16_t marginX = compositor::SystemBar::marginXFor(viewport);
    if (box.w > marginX * 2) {
        canvas.drawDottedHLine(static_cast<int16_t>(box.x + marginX), divY,
                               static_cast<int16_t>(box.w - marginX * 2), 2, true);
    }
    const char* labels[kItemCount] = {
        tr(lang, StrId::kReaderTocShort),
        tr(lang, StrId::kReaderJump),
        tr(lang, StrId::kReaderTypeShort),
        tr(lang, StrId::kReaderBooks),
        tr(lang, StrId::kReaderSleep),
        tr(lang, bookmarked ? StrId::kReaderMarked : StrId::kReaderMark),
    };

    const bool portrait = viewport.h > viewport.w;
    if (portrait) {
        const uint8_t* icons16[kItemCount] = {
            gfx::icons::kList16,
            gfx::icons::kJump16,
            gfx::icons::kType16,
            gfx::icons::kLibrary16,
            gfx::icons::kMoon16,
            bookmarked ? gfx::icons::kBookmarkCheck16 : gfx::icons::kBookmark16,
        };
        const uint8_t prevPx = font.pixelSize();
        font.setTargetPixelSize(12);
        const int16_t zoneTop = static_cast<int16_t>(divY + 3);
        const int16_t zoneH = static_cast<int16_t>(box.bottom() - 3 - zoneTop);
        const int16_t startY = static_cast<int16_t>(zoneTop + (zoneH - kItemCount * 22 + 2) / 2);
        for (uint8_t i = 0; i < kItemCount; ++i) {
            const core::Rect rr{static_cast<int16_t>(box.x + marginX),
                                static_cast<int16_t>(startY + i * 22),
                                static_cast<int16_t>(box.w - marginX * 2), 20};
            const bool sel = (i == focus_);
            const bool ink = !sel;
            canvas.fillRect(rr, sel);
            canvas.drawBitmap1BppProgmem(static_cast<int16_t>(rr.x + 4),
                                         static_cast<int16_t>(rr.y + (rr.h - 16) / 2),
                                         icons16[i], 16, 16, ink);
            int16_t rightLimit = static_cast<int16_t>(rr.right() - 4);
            if (i < 4u) {
                canvas.drawBitmap1BppProgmem(static_cast<int16_t>(rightLimit - 16),
                                             static_cast<int16_t>(rr.y + (rr.h - 16) / 2),
                                             gfx::icons::kChevronRight16, 16, 16, ink);
                rightLimit = static_cast<int16_t>(rightLimit - 20);
            }
            const int16_t tx = static_cast<int16_t>(rr.x + 24);
            if (rightLimit > tx) {
                font.drawTextEllipsis(canvas, tx, static_cast<int16_t>(rr.y + (rr.h - 12) / 2),
                                      static_cast<uint16_t>(rightLimit - tx), labels[i], ink);
            }
        }
        font.setTargetPixelSize(prevPx);
        return;
    }

    // Landscape six-tile icon dock with exact-edge pixel distribution.
    const uint8_t* icons20[kItemCount] = {
        gfx::icons::kToc20,
        gfx::icons::kProgress20,
        gfx::icons::kLayout20,
        gfx::icons::kBook20,
        gfx::icons::kMoon16,
        bookmarked ? gfx::icons::kBookmarkCheck20 : gfx::icons::kBookmark20,
    };
    const int16_t gap = viewport.w >= 360 ? 6 : 3;
    const int16_t availW = static_cast<int16_t>(box.w - marginX * 2);
    const int32_t spanW = static_cast<int32_t>(availW) + gap;
    const int16_t tileH = static_cast<int16_t>(box.bottom() - (divY + 6) - 6);
    const int16_t tileY = static_cast<int16_t>(divY + 6);
    for (uint8_t i = 0; i < kItemCount; ++i) {
        const int16_t x0 = static_cast<int16_t>(marginX + (static_cast<int32_t>(i) * spanW) / kItemCount);
        const int16_t x1 = static_cast<int16_t>(marginX + (static_cast<int32_t>(i + 1u) * spanW) / kItemCount - gap);
        const core::Rect trRect{x0, tileY, static_cast<int16_t>(x1 > x0 ? x1 - x0 : 1), tileH};
        uikit::drawModeTile(canvas, font, trRect, icons20[i], i == 4 ? 16u : 20u, labels[i], i == focus_);
    }
}

bool ReaderScreen::ReaderMenuOverlay::onAction(core::Action action, core::DialogResultData& outResult,
                                               bool& outDismissed) {
    outDismissed = false;
    switch (action) {
        case core::Action::kPrev:
            focus_ = static_cast<uint8_t>((focus_ + kItemCount - 1u) % kItemCount);
            return true;
        case core::Action::kNext:
            focus_ = static_cast<uint8_t>((focus_ + 1u) % kItemCount);
            return true;
        case core::Action::kConfirm:
            outDismissed = true;
            outResult = {kDlgMenu, static_cast<int16_t>(focus_), true};
            return true;
        case core::Action::kBack:
        case core::Action::kHome:
            outDismissed = true;
            outResult = {kDlgMenu, -1, false};
            return true;
        default:
            return false;
    }
}

// --- ChapterScanTask ---

core::Status ReaderScreen::ChapterScanTask::step(const core::TaskBudget& budget,
                                                 core::TaskProgress& outProgress) {
    if (cancelled_ || !arena_) return core::Status::Fail(core::ErrorCode::kCancelled);
    runtime::ReaderWorkspace* ws = arena_->resolve(handle_);
    if (!ws || !ws->doc.isOpen() || !ws->doc.stream()) {
        cancelled_ = true;
        return core::Status::Fail(core::ErrorCode::kCancelled);
    }
    const uint32_t sliceBytes = budget.maxUnits && budget.maxUnits < 512u ? budget.maxUnits : 512u;
    const uint32_t before = ws->chapters.cursor();
    const bool done = ws->chapters.scanStep(*ws->doc.stream(), sliceBytes);
    outProgress.done = ws->chapters.cursor();
    outProgress.total = ws->doc.size();
    if (!done && ws->chapters.cursor() == before && ws->chapters.cursor() < ws->doc.size()) {
        return core::Status::Fail(core::ErrorCode::kIoError);
    }
    return core::Status::Ok();
}

bool ReaderScreen::ChapterScanTask::isDone() const {
    if (cancelled_ || !arena_) return true;
    const runtime::ReaderWorkspace* ws = arena_->resolve(handle_);
    return !ws || !ws->doc.isOpen() || ws->chapters.isComplete();
}

runtime::ReaderWorkspace* ReaderScreen::workspace() const {
    return arenaRef_ ? arenaRef_->resolve(wsHandle_) : nullptr;
}

const char* ReaderScreen::barTitle() const {
    if (const auto* ws = workspace()) {
        if (ws->doc.isOpen() && ws->doc.title()[0]) {
            return ws->doc.title();
        }
    }
    return services::i18n::tr(activeLang(cfgRef_), services::i18n::StrId::kLauncherReader);
}

bool ReaderScreen::syncStatusTelemetry(const runtime::AppState& state) {
    const auto next = compositor::BatteryIndicator::from(state.batteryValid, state.batteryPct,
                                                         state.batteryVolts, cfgRef_->batteryDisplay);
    const bool changed = !(next == battery_);
    battery_ = next;
    char time[sizeof(clockText_)]{};
    if (state.timeValid) services::formatTime(*cfgRef_, state.utcSeconds, time);
    if (std::strcmp(time, clockText_) == 0) return changed;
    std::memcpy(clockText_, time, sizeof(time));
    return true;
}

void ReaderScreen::loadExternalFont(runtime::ScreenContext& ctx, runtime::ReaderWorkspace* ws) {
    if (!ws) return;
    ws->externalFont.close();
    ws->fontStream.close();
    ws->fontId = 0u;

    const char* candidates[2] = {
        ctx.config.readingFontPath[0] ? ctx.config.readingFontPath : nullptr,
        vfs::kSystemDefaultFont,
    };
    for (const char* path : candidates) {
        if (!path || !path[0]) continue;
        if (ws->fontStream.open(ctx.vfs, path) && ws->externalFont.open(&ws->fontStream)) {
            ws->fontId = core::fnv1a32(path);
            return;
        }
        ws->fontStream.close();
    }
}

void ReaderScreen::mountWorkspaceAndBook(runtime::ScreenContext& ctx, const char* bookPath,
                                         bool preserveOffset) {
    arenaRef_ = &ctx.arena;
    vfsRef_ = &ctx.vfs;
    cfgRef_ = &ctx.config;
    readingRunRef_ = &ctx.readingRun;
    autoTurnRef_ = &ctx.autoTurn;
    syncStatusTelemetry(ctx.state);
    subView_ = SubView::kBody;

    runtime::ReaderWorkspace* ws = ctx.arena.acquireReader(core::AppId::kReader, &wsHandle_);
    showStatusBar_ = ctx.config.readerStatusBarEnabled;
    portrait_ = (ctx.config.readingOrientation == static_cast<uint8_t>(services::Orientation::kPortrait));
    layoutDirty_ = true;
    notifiedAutoTurnCap_ = false;
    page_ = {};

    loadExternalFont(ctx, ws);

    const auto lang = activeLang(cfgRef_);
    using services::i18n::StrId;
    using services::i18n::tr;

    if (ws && bookPath && bookPath[0]) {
        if (bookPath != bookPath_) std::snprintf(bookPath_, sizeof(bookPath_), "%s", bookPath);
        reader::BookRepository repo(ctx.vfs);
        if (repo.openBook(bookPath_, ws->doc, ws->state)) {
            const auto detection = ws->doc.detection();
            if (!ws->doc.size()) {
                ctx.commands.push(core::Command::toast(tr(lang, StrId::kReaderEmptyBook)));
            } else if (detection.encoding == reader::TextEncoding::kUtf32LE ||
                       detection.encoding == reader::TextEncoding::kUtf32BE) {
                ctx.commands.push(core::Command::toast(tr(lang, StrId::kReaderEncodingUnsupported)));
            } else if (detection.suspectedBinary) {
                ctx.commands.push(core::Command::toast(tr(lang, StrId::kReaderEncodingBinary)));
            } else if (detection.invalidUtf8) {
                ctx.commands.push(core::Command::toast(tr(lang, StrId::kReaderEncodingInvalid)));
            }
            if (!preserveOffset || !identity_.matchesContent(ws->doc.identity())) {
                currentOffset_ = ws->state.hasResume() ? ws->state.resumeOffset() : ws->doc.bomBytes();
                progressDirty_ = false;
                unsavedTurns_ = 0u;
            }
            identity_ = ws->doc.identity();
            if (currentOffset_ >= ws->doc.size()) currentOffset_ = ws->doc.bomBytes();
            ws->chapters.reset(ws->doc.encoding());
            chapterTask_.bind(arenaRef_, wsHandle_);
            (void)ctx.tasks.schedule(&chapterTask_, ctx.screenGeneration);
            ctx.readingRun.onEnterReader(ctx.state.nowMs);
            lastChapter_ = chapterAt(ws->chapters, currentOffset_);
        }
    }
}

void ReaderScreen::releaseWorkspace(runtime::ScreenContext& ctx) {
    ctx.readingRun.onLeaveReader(ctx.state.nowMs);
    (void)ctx.autoTurn.poll(ctx.state.nowMs, false, false);
    freezeAfterDismiss_ = false;
    jumpPage_ = 0;
    ctx.tasks.cancelTask(&chapterTask_);
    (void)ctx.arena.release(wsHandle_);
    arenaRef_ = nullptr;
    vfsRef_ = nullptr;
}

void ReaderScreen::onEnter(runtime::ScreenContext& ctx) {
    const char* bookPath = ctx.state.pendingBookPath[0] ? ctx.state.pendingBookPath
                                                        : ctx.config.lastBookPath;
    bookPath_[0] = '\0';
    currentOffset_ = 0u;
    currentPage_ = 0u;
    progressDirty_ = false;
    unsavedTurns_ = 0u;
    mountWorkspaceAndBook(ctx, bookPath, false);
}

void ReaderScreen::onSuspend(runtime::ScreenContext& ctx) {
    subView_ = SubView::kBody;
    const auto lang = activeLang(&ctx.config);
    if (!persistProgress(ctx)) {
        ctx.commands.push(core::Command::toast(services::i18n::tr(lang, services::i18n::StrId::kErrorSaveFailed)));
    }
    releaseWorkspace(ctx);
}

void ReaderScreen::onResume(runtime::ScreenContext& ctx) {
    const char* path = bookPath_[0] ? bookPath_
                                    : (ctx.state.pendingBookPath[0] ? ctx.state.pendingBookPath
                                                                    : ctx.config.lastBookPath);
    mountWorkspaceAndBook(ctx, path, progressDirty_ || currentOffset_ > 0u);
}

void ReaderScreen::onExit(runtime::ScreenContext& ctx) {
    subView_ = SubView::kBody;
    (void)persistProgress(ctx);
    releaseWorkspace(ctx);
    bookPath_[0] = '\0';
    progressDirty_ = false;
    unsavedTurns_ = 0u;
}

bool ReaderScreen::persistBeforeModeChange(runtime::ScreenContext& ctx) {
    return persistProgress(ctx);
}

bool ReaderScreen::persistProgress(runtime::ScreenContext& ctx) {
    runtime::ReaderWorkspace* ws = workspace();
    if (!progressDirty_ || !ws || !ws->doc.isOpen()) return true;
    ws->state.setResume(currentOffset_);
    reader::BookRepository repo(ctx.vfs);
    const bool saved = repo.saveBookState(ws->doc.vfsPath(), ws->state, ws->doc.identity());
    (void)ws->pageIndex.persist();
    if (saved) {
        ctx.config.lastBookOffset = currentOffset_;
        unsavedTurns_ = 0u;
        progressDirty_ = false;
        return true;
    }
    progressDirty_ = true;
    return false;
}

bool ReaderScreen::advanceToNextPage(runtime::ScreenContext& ctx, bool showEofToast) {
    runtime::ReaderWorkspace* ws = workspace();
    if (!ws || !ws->doc.isOpen()) return false;
    const auto lang = activeLang(&ctx.config);
    using services::i18n::StrId;
    using services::i18n::tr;

    if (!page_.reachedEof && page_.nextOffset > currentOffset_ && page_.nextOffset < ws->doc.size()) {
        currentOffset_ = page_.nextOffset;
        ++currentPage_;
        progressDirty_ = true;
        layoutDirty_ = true;
        ctx.readingRun.onPageTurn(ctx.state.nowMs, 1u);
        if (++unsavedTurns_ >= 5u && !persistProgress(ctx)) {
            unsavedTurns_ = 0u;
            ctx.commands.push(core::Command::toast(tr(lang, StrId::kErrorSaveFailed)));
        }
        ctx.compositor.invalidateFull(false);
        return true;
    }
    if (showEofToast) {
        ctx.commands.push(core::Command::toast(tr(lang, StrId::kReaderEndOfBook)));
    }
    return false;
}

void ReaderScreen::applyEncodingPreference(runtime::ScreenContext& ctx, runtime::ReaderWorkspace& ws,
                                           reader::EncodingPreference pref) {
    const auto lang = activeLang(&ctx.config);
    using services::i18n::StrId;
    using services::i18n::tr;

    ws.state.setPreference(pref);
    ws.doc.setEncodingPreference(pref);
    if (ws.doc.stream()) {
        currentOffset_ = reader::alignOffsetToCharBoundary(*ws.doc.stream(), ws.doc.encoding(),
                                                           currentOffset_, ws.doc.bomBytes());
        ws.state.alignAllOffsets(*ws.doc.stream(), ws.doc.encoding(), ws.doc.bomBytes());
    }
    ctx.tasks.cancelTask(&chapterTask_);
    ws.chapters.reset(ws.doc.encoding());
    chapterTask_.bind(arenaRef_, wsHandle_);
    (void)ctx.tasks.schedule(&chapterTask_, ctx.screenGeneration);

    progressDirty_ = true;
    layoutDirty_ = true;
    (void)persistProgress(ctx);
    ctx.compositor.invalidateFull(false);
    ctx.commands.push(core::Command::toast(tr(lang, StrId::kReaderEncodingApplied)));
}

void ReaderScreen::syncSubList(core::Rect viewport) {
    const int16_t top = compositor::SystemBar::heightFor(viewport);
    const int16_t rowH = viewport.h >= 200 ? 22 : 20;
    const core::Rect area{0, top, viewport.w, static_cast<int16_t>(viewport.h - top)};
    uint16_t count = 0u;
    if (subView_ == SubView::kToc) {
        if (const auto* ws = workspace()) {
            count = static_cast<uint16_t>(ws->chapters.count());
        }
    } else if (subView_ == SubView::kLayout) {
        count = kLayoutItemCount;
    }
    subList_.configure(area, count, rowH);
}

void ReaderScreen::enterSubView(SubView view, runtime::ScreenContext& ctx) {
    subView_ = view;
    syncSubList(ctx.compositor.viewport());
    const auto* ws = workspace();
    const auto idx = view == SubView::kToc && ws ? chapterAt(ws->chapters, currentOffset_) : kNoChapter;
    subList_.setSelected(idx >= 0 ? static_cast<uint16_t>(idx) : 0u);
    ctx.compositor.invalidateFull(false);
}

void ReaderScreen::handleSubViewAction(core::Action action, runtime::ScreenContext& ctx) {
    runtime::ReaderWorkspace* ws = workspace();
    if (!ws) return;
    const auto lang = activeLang(&ctx.config);
    using services::i18n::StrId;
    using services::i18n::tr;

    switch (action) {
        case core::Action::kPrev: {
            const auto d = subList_.moveFocus(-1);
            if (d.changed) {
                const core::Rect vp = ctx.compositor.viewport();
                const core::Rect hdr{0, 0, vp.w, compositor::SystemBar::heightFor(vp)};
                ctx.compositor.invalidate(d.damage.unite(hdr));
            }
            break;
        }
        case core::Action::kNext: {
            const auto d = subList_.moveFocus(1);
            if (d.changed) {
                const core::Rect vp = ctx.compositor.viewport();
                const core::Rect hdr{0, 0, vp.w, compositor::SystemBar::heightFor(vp)};
                ctx.compositor.invalidate(d.damage.unite(hdr));
            }
            break;
        }
        case core::Action::kBack:
            subView_ = SubView::kBody;
            ctx.compositor.invalidateFull(false);
            break;
        case core::Action::kConfirm: {
            const uint16_t sel = subList_.selected();
            if (subView_ == SubView::kToc) {
                if (sel < ws->chapters.count()) {
                    currentOffset_ = ws->chapters.entry(sel).byteOffset;
                    progressDirty_ = true;
                    layoutDirty_ = true;
                    ctx.readingRun.onPageTurn(ctx.state.nowMs, 1u);
                }
                subView_ = SubView::kBody;
                ctx.compositor.invalidateFull(false);
            } else if (subView_ == SubView::kLayout) {
                // Flat in-place cycling/toggling: zero 3rd-level nested dialogs (ADR-0022).
                switch (sel) {
                    case 0: {  // Font Size
                        size_t idx = 0u;
                        for (size_t i = 0; i < services::kReaderFontSizeCount; ++i) {
                            if (services::kReaderFontSizes[i] == ctx.config.readingFontSizePx) {
                                idx = i;
                                break;
                            }
                        }
                        idx = (idx + 1u) % services::kReaderFontSizeCount;
                        ctx.config.readingFontSizePx = services::kReaderFontSizes[idx];
                        layoutDirty_ = true;
                        ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                        ctx.compositor.invalidate(subList_.rowRect(sel));
                        break;
                    }
                    case 1: {  // Layout Preset
                        ctx.config.readingLayout = static_cast<uint8_t>((ctx.config.readingLayout + 1u) % 4u);
                        layoutDirty_ = true;
                        ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                        ctx.compositor.invalidate(subList_.rowRect(sel));
                        break;
                    }
                    case 2: {  // Orientation
                        portrait_ = !portrait_;
                        ctx.config.readingOrientation = portrait_
                                                     ? static_cast<uint8_t>(services::Orientation::kPortrait)
                                                     : static_cast<uint8_t>(services::Orientation::kLandscape);
                        layoutDirty_ = true;
                        ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                        ctx.compositor.invalidateFull(false);
                        break;
                    }
                    case 3: {  // ReaderStatusBar toggle (bound to config.readerStatusBarEnabled)
                        ctx.config.readerStatusBarEnabled = !ctx.config.readerStatusBarEnabled;
                        showStatusBar_ = ctx.config.readerStatusBarEnabled;
                        layoutDirty_ = true;
                        ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                        ctx.compositor.invalidate(subList_.rowRect(sel));
                        break;
                    }
                    case 4: {  // A custom interval cycles directly to Off.
                        size_t idx = services::AutoTurnController::kPresetCount - 1u;
                        const uint16_t curSec = ctx.autoTurn.intervalSeconds();
                        for (size_t i = 0; i < services::AutoTurnController::kPresetCount; ++i) {
                            if (services::AutoTurnController::kPresets[i] == curSec) {
                                idx = i;
                                break;
                            }
                        }
                        idx = (idx + 1u) % services::AutoTurnController::kPresetCount;
                        const uint16_t nextSec = services::AutoTurnController::kPresets[idx];
                        ctx.config.autoTurnIntervalSeconds = static_cast<uint8_t>(nextSec);
                        if (!ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig))) {
                            ctx.compositor.showToast(tr(lang, StrId::kErrorSaveFailed), ctx.state.nowMs);
                        }
                        notifiedAutoTurnCap_ = false;
                        ctx.compositor.invalidate(subList_.rowRect(sel));
                        break;
                    }
                    case 5: {  // Encoding Preference cycle
                        const uint8_t nextPref =
                            static_cast<uint8_t>((static_cast<uint8_t>(ws->state.preference()) + 1u) % 4u);
                        applyEncodingPreference(ctx, *ws, static_cast<reader::EncodingPreference>(nextPref));
                        break;
                    }
                    case 6: {  // Book Info
                        char dur[20]{};
                        ctx.readingRun.formatDurationWith(dur, sizeof(dur),
                                                          services::i18n::durationMinutesFmt(lang),
                                                          services::i18n::durationHoursMinutesFmt(lang));
                        char body[116]{};
                        std::snprintf(body, sizeof(body), "%s: %s\n%s: %s  P:%lu",
                                      tr(lang, StrId::kReaderEncoding),
                                      encodingLabel(ws->doc.encoding(), lang),
                                      tr(lang, StrId::kReaderReadingTimeLabel), dur,
                                      static_cast<unsigned long>(ctx.readingRun.pagesTurned()));
                        auto* box = ctx.overlaySlot.emplace<uikit::MessageBox>(
                            kDlgBookInfo, tr(lang, StrId::kReaderBookInfo), body,
                            tr(lang, StrId::kCommonOk), gfx::icons::kInfo16);
                        ctx.compositor.setOverlay(box);
                        break;
                    }
                }
            }
            break;
        }
        default:
            break;
    }
}

void ReaderScreen::renderSubView(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                                 core::Rect viewport, core::Rect damage) {
    if (viewport != lastViewport_) {
        lastViewport_ = viewport;
        syncSubList(viewport);
    }
    const auto lang = activeLang(cfgRef_);
    using services::i18n::StrId;
    using services::i18n::tr;
    const runtime::ReaderWorkspace* ws = workspace();

    if (subView_ == SubView::kToc) {
        char countTag[16]{};
        const auto activeChap = ws ? chapterAt(ws->chapters, currentOffset_) : kNoChapter;
        if (ws && ws->chapters.count() > 0u) {
            const bool limited = ws->chapters.count() == reader::ChapterScanner::kMaxChapters &&
                                 ws->chapters.cursor() < ws->doc.size();
            std::snprintf(countTag, sizeof(countTag), "%u/%u%s",
                          static_cast<unsigned>(subList_.selected() + 1u),
                          static_cast<unsigned>(ws->chapters.count()), limited ? "+" : "");
        }
        drawSubViewHeader(canvas, font, viewport, tr(lang, StrId::kReaderChaptersTitle), countTag);
        if (ws && ws->chapters.count() > 0u) {
            char pctBuf[8]{};
            subList_.render(canvas, font, damage, [&](uint16_t idx) -> uikit::ListItemView {
                const auto& ch = ws->chapters.entry(idx);
                pctBuf[0] = '\0';
                if (ws->doc.size() > 0u) {
                    const unsigned pct = static_cast<unsigned>(
                        (static_cast<uint64_t>(ch.byteOffset) * 100u) / ws->doc.size());
                    std::snprintf(pctBuf, sizeof(pctBuf), "%u%%", pct);
                }
                const bool isCurrent = activeChap >= 0 && idx == activeChap;
                return {ch.title, pctBuf[0] ? pctBuf : nullptr, nullptr, isCurrent, false};
            });
        }
        return;
    }

    if (subView_ == SubView::kLayout) {
        char countTag[16]{};
        std::snprintf(countTag, sizeof(countTag), "%u/%u",
                      static_cast<unsigned>(subList_.selected() + 1u),
                      static_cast<unsigned>(kLayoutItemCount));
        drawSubViewHeader(canvas, font, viewport, tr(lang, StrId::kReaderType), countTag);
        char valBuf[24]{};
        subList_.render(canvas, font, damage, [&](uint16_t idx) -> uikit::ListItemView {
            valBuf[0] = '\0';
            switch (idx) {
                case 0:
                    std::snprintf(valBuf, sizeof(valBuf), "%upx",
                                  static_cast<unsigned>(cfgRef_ ? cfgRef_->readingFontSizePx : 12u));
                    return {tr(lang, StrId::kSettingsFontSize), valBuf, gfx::icons::kType16, false, false};
                case 1:
                    return {tr(lang, StrId::kSettingsLayout),
                            layoutPresetLabel(cfgRef_ ? cfgRef_->readingLayout : 0u, lang),
                            gfx::icons::kList16, false, false};
                case 2:
                    return {tr(lang, StrId::kSettingsOrientation),
                            tr(lang, portrait_ ? StrId::kSettingsOrientPort : StrId::kSettingsOrientLand),
                            gfx::icons::kRotateCcw16, false, false};
                case 3:
                    return {tr(lang, StrId::kSettingsSystemBar),
                            tr(lang, showStatusBar_ ? StrId::kCommonOn : StrId::kCommonOff),
                            gfx::icons::kInfo16, showStatusBar_, false};
                case 4: {
                    const uint16_t sec = autoTurnRef_ ? autoTurnRef_->intervalSeconds() : 0u;
                    if (sec == 0u) {
                        std::snprintf(valBuf, sizeof(valBuf), "%s", tr(lang, StrId::kCommonOff));
                    } else {
                        std::snprintf(valBuf, sizeof(valBuf), tr(lang, StrId::kCommonSecondsFmt),
                                      static_cast<unsigned>(sec));
                    }
                    return {tr(lang, StrId::kSettingsAutoTurn), valBuf, gfx::icons::kClock16, sec > 0u, false};
                }
                case 5:
                    return {tr(lang, StrId::kReaderEncoding),
                            encodingPrefLabel(ws ? ws->state.preference() : reader::EncodingPreference::kAuto, lang),
                            gfx::icons::kFile16, false, false};
                case 6:
                default:
                    return {tr(lang, StrId::kReaderBookInfo), nullptr, gfx::icons::kInfo16, false, true};
            }
        });
    }
}

reader::LayoutConfig ReaderScreen::buildLayoutConfig(core::Rect viewport, const services::Config& cfg,
                                                     uint32_t fontId) const {
    reader::LayoutConfig lc{};
    int16_t padX = 8;
    int16_t lineGap = 3;
    switch (static_cast<services::LayoutPreset>(cfg.readingLayout)) {
        case services::LayoutPreset::kCompact:
            padX = 4;
            lineGap = 1;
            break;
        case services::LayoutPreset::kComfort:
            padX = 12;
            lineGap = 5;
            break;
        case services::LayoutPreset::kLarge:
            padX = 10;
            lineGap = 6;
            break;
        case services::LayoutPreset::kStandard:
        default:
            padX = 8;
            lineGap = 3;
            break;
    }

    const int16_t top = 4;
    const int16_t sbH = statusBarHeightFor(viewport);
    const int16_t bottomReserve = showStatusBar_ ? static_cast<int16_t>(sbH + 2) : 4;
    const int16_t availW = static_cast<int16_t>(viewport.w - 2 * padX);
    const int16_t availH = static_cast<int16_t>(viewport.h - top - bottomReserve);
    lc.fontPixelSize = cfg.readingFontSizePx;
    lc.lineStepPx = static_cast<uint8_t>(cfg.readingFontSizePx + lineGap);
    lc.maxWidthPx = availW > 32 ? static_cast<uint16_t>(availW) : 32u;
    const int16_t lines = availH / lc.lineStepPx;
    lc.maxLines = lines < 1 ? 1u : (lines > reader::PageLayout::kMaxLinesCap
                                        ? reader::PageLayout::kMaxLinesCap
                                        : static_cast<uint8_t>(lines));
    lc.viewportW = static_cast<uint16_t>(viewport.w > 0 ? viewport.w : 0);
    lc.viewportH = static_cast<uint16_t>(viewport.h > 0 ? viewport.h : 0);
    lc.marginX = static_cast<uint8_t>(padX > 0 ? padX : 0);
    lc.marginTop = static_cast<uint8_t>(top);
    lc.marginBottom = static_cast<uint8_t>(bottomReserve);
    lc.portrait = portrait_;
    lc.kinsokuEnabled = cfg.kinsokuEnabled;
    lc.keepAsciiWords = cfg.asciiWordWrapEnabled;
    lc.fontIdentity = fontId;
    return lc;
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
void ReaderScreen::openPageIndexForLayout(runtime::ReaderWorkspace& ws, uint32_t idxHash) {
    if (vfsRef_) {
        reader::BookRepository repo(*vfsRef_);
        if (repo.openPageIndex(ws.doc.vfsPath(), ws.pageIndex, ws.doc.identity(),
                               idxHash, ws.doc.bomBytes())) {
            return;
        }
    }
    ws.pageIndex.open(nullptr, nullptr, ws.doc.identity(), idxHash, ws.doc.bomBytes());
}

void ReaderScreen::reflowCurrentPage(const gfx::FontRenderer& font, core::Rect viewport) {
    runtime::ReaderWorkspace* ws = workspace();
    if (!ws || !ws->doc.isOpen() || !cfgRef_) return;
    const gfx::IFontSource* fallback = readerFallbackSource(font);
    const gfx::FontRenderer activeFont(
        ws->externalFont.isOpen() ? static_cast<const gfx::IFontSource*>(&ws->externalFont)
                                  : fallback,
        fallback);
    activeFont.setTargetPixelSize(cfgRef_->readingFontSizePx);

    const reader::LayoutConfig lc = buildLayoutConfig(viewport, *cfgRef_, ws->fontId);
    reader::TextPaginator paginator(activeFont, lc);
    paginator.setEncoding(ws->doc.encoding());

    const uint32_t idxHash = paginator.indexHash();
    if (ws->pageIndex.fileSize() != ws->doc.size() ||
        ws->pageIndex.layoutHash() != idxHash ||
        lastViewport_ != viewport) {
        openPageIndexForLayout(*ws, idxHash);
    }
    if (ws->pageIndex.beforeWindow(currentOffset_)) ws->pageIndex.rewind(ws->doc.bomBytes());
    if (ws->doc.stream()) {
        currentOffset_ = reader::alignOffsetToCharBoundary(*ws->doc.stream(), ws->doc.encoding(),
                                                           currentOffset_, ws->doc.bomBytes());
    }
    reader::StreamWindow window(*ws->doc.stream());
    paginator.layoutInto(window, currentOffset_, page_);
    ws->pageIndex.appendPage(page_);
    if (!page_.readError && ws->pageIndex.indexedPages() &&
        (ws->pageIndex.nextOffset() > currentOffset_ || ws->pageIndex.isComplete())) {
        currentPage_ = ws->pageIndex.locatePageByOffset(*ws->doc.stream(), paginator, currentOffset_);
    }
    lastViewport_ = viewport;
    layoutDirty_ = false;
}

void ReaderScreen::advancePageJump(runtime::ScreenContext& ctx, runtime::ReaderWorkspace& ws, bool started) {
    using services::i18n::StrId;
    using services::i18n::tr;
    const auto lang = activeLang(&ctx.config);
    auto& index = ws.pageIndex;
    uint32_t offset = 0;
    char msg[48];
    if (index.getPageOffset(jumpPage_ - 1u, offset)) {
        currentOffset_ = offset;
        currentPage_ = jumpPage_ - 1u;
        progressDirty_ = layoutDirty_ = true;
        ctx.readingRun.onPageTurn(ctx.state.nowMs, 1u);
        ctx.compositor.invalidateFull(false);
        std::snprintf(msg, sizeof(msg), tr(lang, StrId::kReaderJumpPageDoneFmt),
                      static_cast<unsigned>(jumpPage_));
        jumpPage_ = 0;
        ctx.compositor.showToast(msg, ctx.state.nowMs);
        return;
    }
    if (started && jumpPage_ <= index.indexedPages()) {
        index.rewind(ws.doc.bomBytes());
        ctx.compositor.invalidateFull(false);
    }
    if (index.isComplete()) {
        jumpPage_ = 0;
        if (index.beforeWindow(currentOffset_)) index.rewind(ws.doc.bomBytes());
        ctx.compositor.showToast(tr(lang, StrId::kReaderJumpPastEnd), ctx.state.nowMs);
    } else if (started || ctx.state.nowMs - jumpHintMs_ >= 2000u) {
        jumpHintMs_ = ctx.state.nowMs;
        std::snprintf(msg, sizeof(msg), tr(lang, StrId::kReaderJumpWaitFmt),
                      static_cast<unsigned>(index.indexedPages()), static_cast<unsigned>(jumpPage_));
        ctx.compositor.showToast(msg, ctx.state.nowMs, 3000u);
    }
}

void ReaderScreen::onEvent(const core::Event& ev, runtime::ScreenContext& ctx) {
    cfgRef_ = &ctx.config;
    readingRunRef_ = &ctx.readingRun;
    autoTurnRef_ = &ctx.autoTurn;
    const bool statusChanged = syncStatusTelemetry(ctx.state);
    runtime::ReaderWorkspace* ws = workspace();
    if (!ws) return;

    const auto lang = activeLang(&ctx.config);
    using services::i18n::StrId;
    using services::i18n::tr;

    const auto vp = ctx.compositor.viewport();
    auto invalidateStatus = [&]() {
        if (subView_ != SubView::kBody) return;
        if (ctx.compositor.activeOverlay() == &menuOverlay_) {
            ctx.compositor.invalidate(menuOverlay_.bounds(vp));
        } else if (showStatusBar_) {
            const int16_t h = statusBarHeightFor(vp);
            ctx.compositor.invalidate({0, static_cast<int16_t>(vp.h - h), vp.w, h});
        }
    };
    const int16_t chapter = chapterAt(ws->chapters, currentOffset_);
    const bool chapterChanged = chapter != lastChapter_;
    if (statusChanged || chapterChanged) invalidateStatus();
    lastChapter_ = chapter;
    auto sleepNow = [&]() {
        if (!ctx.commands.push(core::Command::sleep(core::SleepReason::kManual))) {
            ctx.compositor.showToast(tr(lang, StrId::kErrorStandbyFailed), ctx.state.nowMs);
        }
    };

    if (jumpPage_ && ev.type == core::EventType::kAction) {
        jumpPage_ = 0;
        if (ws->pageIndex.beforeWindow(currentOffset_)) ws->pageIndex.rewind(ws->doc.bomBytes());
        ctx.compositor.dismissToast();
        invalidateStatus();
        return;
    }
    if (freezeAfterDismiss_) {
        if (ev.type == core::EventType::kTick) {
            if (!ctx.compositor.lastFlushStatus().ok()) {
                ctx.compositor.showToast(tr(lang, StrId::kErrorStandbyFailed), ctx.state.nowMs);
            } else if (ctx.compositor.hasDamage()) {
                return;
            } else {
                sleepNow(); // The platform waits for panel completion before freezing the frame.
            }
            freezeAfterDismiss_ = false;
            return;
        }
        freezeAfterDismiss_ = false;
    }

    if (ev.type == core::EventType::kTick) {
        if (ws->doc.isOpen()) {
            if (subView_ == SubView::kToc && (chapterChanged || subList_.count() != ws->chapters.count())) {
                syncSubList(vp);
                ctx.compositor.invalidateFull(false);
            }
            ctx.readingRun.tick(ev.timestampMs);
            const bool inReaderBody = !jumpPage_ && (subView_ == SubView::kBody) && !layoutDirty_ && !page_.readError &&
                                      ctx.compositor.activeOverlay() == nullptr;
            const bool atEof = page_.reachedEof || page_.nextOffset >= ws->doc.size();
            const bool wasCap = ctx.autoTurn.stoppedByCap();
            const bool wasEof = ctx.autoTurn.stoppedByEof();
            if (ctx.autoTurn.poll(ev.timestampMs, inReaderBody, atEof)) {
                (void)advanceToNextPage(ctx, false);
            } else if (!wasCap && ctx.autoTurn.stoppedByCap() && !notifiedAutoTurnCap_) {
                notifiedAutoTurnCap_ = true;
                ctx.commands.push(core::Command::toast(tr(lang, StrId::kReaderAutoTurnCapReached)));
                invalidateStatus();
            } else if (!wasEof && ctx.autoTurn.stoppedByEof()) {
                ctx.commands.push(core::Command::toast(tr(lang, StrId::kReaderAutoTurnStopped)));
                invalidateStatus();
            }
        }

        if (layoutDirty_ || !ws->doc.isOpen() || page_.readError || ws->pageIndex.isComplete() ||
            (!jumpPage_ && ws->pageIndex.nextOffset() > currentOffset_)) return;
        gfx::EmergencyFont fallback;
        gfx::FontRenderer font(ws->externalFont.isOpen()
                                   ? static_cast<const gfx::IFontSource*>(&ws->externalFont)
                                   : &fallback,
                               &fallback);
        font.setTargetPixelSize(ctx.config.readingFontSizePx);
        reader::TextPaginator paginator(font, buildLayoutConfig(lastViewport_, ctx.config, ws->fontId));
        paginator.setEncoding(ws->doc.encoding());
        if (!ws->pageIndex.stepIndex(*ws->doc.stream(), paginator, 1u)) {
            if (jumpPage_) {
                jumpPage_ = 0;
                if (ws->pageIndex.beforeWindow(currentOffset_)) ws->pageIndex.rewind(ws->doc.bomBytes());
                ctx.compositor.showToast(tr(lang, StrId::kErrorReadError), ctx.state.nowMs);
                invalidateStatus();
                return;
            }
            page_.readError = true;
            if (subView_ == SubView::kBody) ctx.compositor.invalidateFull(false);
        } else if (jumpPage_) {
            advancePageJump(ctx, *ws, false);
            if (!jumpPage_) invalidateStatus();
        } else if (ws->pageIndex.nextOffset() > currentOffset_ || ws->pageIndex.isComplete()) {
            currentPage_ = ws->pageIndex.locatePageByOffset(*ws->doc.stream(), paginator, currentOffset_);
            invalidateStatus();
        }
        return;
    }

    if (ev.type == core::EventType::kDialogResult) {
        if (!ev.data.dialog.accepted) return;
        const int16_t val = ev.data.dialog.value;

        if (ev.data.dialog.requestId == kDlgMenu) {
            switch (val) {
                case 0: {  // TOC (full scrollable list)
                    if (ws->chapters.count() == 0u) {
                        if (ws->doc.isOpen() && !ws->chapters.isComplete()) {
                            const unsigned pct = ws->doc.size() > 0u
                                                     ? static_cast<unsigned>(
                                                           (static_cast<uint64_t>(ws->chapters.cursor()) * 100u) /
                                                           ws->doc.size())
                                                     : 0u;
                            char msg[48];
                            std::snprintf(msg, sizeof(msg), tr(lang, StrId::kReaderScanningChaptersFmt), pct);
                            ctx.commands.push(core::Command::toast(msg));
                        } else {
                            ctx.commands.push(core::Command::toast(tr(lang, StrId::kReaderNoChapters)));
                        }
                    } else {
                        enterSubView(SubView::kToc, ctx);
                    }
                    break;
                }
                case 1: {  // Jump (Percent / Page / Bookmarks)
                    const char* items[5] = {
                        tr(lang, StrId::kReaderJumpPercent),
                        tr(lang, StrId::kReaderJumpPage),
                        tr(lang, StrId::kReaderBookmarksTitle),
                        tr(lang, StrId::kReaderPrevChapter),
                        tr(lang, StrId::kReaderNextChapter),
                    };
                    const uint8_t* icons[5] = {
                        gfx::icons::kJump16,
                        gfx::icons::kList16,
                        gfx::icons::kBookmark16,
                        gfx::icons::kList16,
                        gfx::icons::kList16,
                    };
                    auto* sheet = ctx.overlaySlot.emplace<uikit::ActionSheet>(
                        kDlgJumpMenu, tr(lang, StrId::kReaderJump), items, 5u, 0u,
                        gfx::icons::kJump16, icons, nullptr);
                    ctx.compositor.setOverlay(sheet);
                    break;
                }
                case 2:  // Layout (flat single-level panel)
                    enterSubView(SubView::kLayout, ctx);
                    break;
                case 3:  // Books (FilesScreen)
                    ctx.commands.push(core::Command::pushApp(core::AppId::kFiles));
                    break;
                case 4:
                    if (ctx.config.standbyMode == static_cast<uint8_t>(services::StandbyMode::kFreezePage)) {
                        ctx.compositor.dismissToast();
                        freezeAfterDismiss_ = true;
                    } else {
                        sleepNow();
                    }
                    break;
                case 5: {  // Bookmark toggle (1-step)
                    if (ws->state.bookmarkCount() >= reader::BookState::kMaxBookmarks &&
                        !ws->state.containsBookmark(currentOffset_)) {
                        ctx.commands.push(core::Command::toast(tr(lang, StrId::kReaderBookmarkFull)));
                        break;
                    }
                    const bool added = ws->state.toggleBookmark(currentOffset_);
                    progressDirty_ = true;
                    if (persistProgress(ctx)) {
                        ctx.commands.push(core::Command::toast(
                            tr(lang, added ? StrId::kReaderBookmarked : StrId::kReaderBookmarkRemoved)));
                    } else {
                        ctx.commands.push(core::Command::toast(tr(lang, StrId::kErrorSaveFailed)));
                    }
                    if (showStatusBar_) {
                        const core::Rect vp = ctx.compositor.viewport();
                        const int16_t sbH = statusBarHeightFor(vp);
                        ctx.compositor.invalidate({0, static_cast<int16_t>(vp.h - sbH), vp.w, sbH});
                    }
                    break;
                }
            }
        } else if (ev.data.dialog.requestId == kDlgJumpMenu) {
            if (val == 0) {
                const int16_t curPct = ws->doc.size() > 0u
                                           ? static_cast<int16_t>(
                                                 (static_cast<uint64_t>(currentOffset_) * 100u) /
                                                 ws->doc.size())
                                           : 0;
                const int16_t snapped = static_cast<int16_t>(((curPct + 2) / 5) * 5);
                auto* dlg = ctx.overlaySlot.emplace<uikit::StepperDialog>(
                    kDlgJumpPercent, tr(lang, StrId::kReaderJumpPercent), snapped, 0, 100, 5, "%");
                ctx.compositor.setOverlay(dlg);
            } else if (val == 1) {
                const uint32_t maxP = ws->pageIndex.isComplete() ? ws->pageIndex.indexedPages() : 32000u;
                const int16_t cappedMax = maxP > 32000u ? 32000 : static_cast<int16_t>(maxP);
                const int16_t curP = (currentPage_ + 1u) > static_cast<uint32_t>(cappedMax)
                                         ? cappedMax
                                         : static_cast<int16_t>(currentPage_ + 1u);
                auto* dlg = ctx.overlaySlot.emplace<uikit::StepperDialog>(
                    kDlgJumpPage, tr(lang, StrId::kReaderJumpPage), curP, 1, cappedMax, 1, "",
                    uikit::StepperFormat::kPageNumber);
                ctx.compositor.setOverlay(dlg);
            } else if (val == 3 || val == 4) {
                const auto& chapters = ws->chapters;
                const int16_t current = chapterAt(chapters, currentOffset_);
                const int16_t target = current + (val == 3 ? -1 : 1);
                if (target >= 0 && target < chapters.count()) {
                    currentOffset_ = chapters.entry(target).byteOffset;
                    progressDirty_ = layoutDirty_ = true;
                    ctx.readingRun.onPageTurn(ctx.state.nowMs, 1u);
                    ctx.compositor.invalidateFull(false);
                } else {
                    const bool limited = chapters.count() == reader::ChapterScanner::kMaxChapters &&
                                         chapters.cursor() < ws->doc.size();
                    auto reason = StrId::kReaderNoAdjacent;
                    if (current == kScanning || (val == 4 && !chapters.isComplete())) {
                        reason = StrId::kReaderScanning;
                    } else if (limited && (val == 4 || current == kChapterLimit)) {
                        reason = StrId::kReaderLimit;
                    }
                    ctx.compositor.showToast(tr(lang, reason), ctx.state.nowMs);
                }
            } else if (val == 2) {
                const uint8_t cnt = ws->state.bookmarkCount();
                if (cnt == 0u) {
                    ctx.commands.push(core::Command::toast(tr(lang, StrId::kReaderNoBookmarks)));
                } else {
                    const uint8_t n = cnt > uikit::OptionPicker::kMaxOptions
                                          ? uikit::OptionPicker::kMaxOptions
                                          : cnt;
                    char bmLabels[uikit::OptionPicker::kMaxOptions][20]{};
                    const char* ptrs[uikit::OptionPicker::kMaxOptions]{};
                    for (uint8_t i = 0; i < n; ++i) {
                        const uint32_t off = ws->state.bookmarkAt(i);
                        const unsigned pct = ws->doc.size() > 0u
                                                 ? static_cast<unsigned>(
                                                       (static_cast<uint64_t>(off) * 100u) / ws->doc.size())
                                                 : 0u;
                        std::snprintf(bmLabels[i], sizeof(bmLabels[i]), "#%u  %u%%",
                                      static_cast<unsigned>(i + 1u), pct);
                        ptrs[i] = bmLabels[i];
                    }
                    auto* picker = ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgBookmarks, tr(lang, StrId::kReaderBookmarksTitle), ptrs, n, 0u);
                    ctx.compositor.setOverlay(picker);
                }
            }
        } else if (ev.data.dialog.requestId == kDlgJumpPercent) {
            const uint32_t pct = val < 0 ? 0u : (val > 100 ? 100u : static_cast<uint32_t>(val));
            uint32_t targetOff = ws->doc.bomBytes();
            if (ws->doc.size() > ws->doc.bomBytes()) {
                if (pct == 0u) {
                    targetOff = ws->doc.bomBytes();
                } else if (pct >= 100u) {
                    uint32_t lastPageOff = 0u;
                    if (ws->pageIndex.isComplete() && ws->pageIndex.indexedPages() > 0u &&
                        ws->pageIndex.getPageOffset(ws->pageIndex.indexedPages() - 1u, lastPageOff)) {
                        targetOff = lastPageOff;
                    } else {
                        targetOff = ws->doc.size() > 64u ? (ws->doc.size() - 64u) : ws->doc.bomBytes();
                    }
                } else {
                    targetOff = static_cast<uint32_t>(
                        (static_cast<uint64_t>(ws->doc.size()) * pct) / 100u);
                    if (targetOff < ws->doc.bomBytes()) targetOff = ws->doc.bomBytes();
                    if (targetOff >= ws->doc.size()) targetOff = ws->doc.size() - 1u;
                }
                if (ws->doc.stream()) {
                    targetOff = reader::alignOffsetToCharBoundary(*ws->doc.stream(), ws->doc.encoding(),
                                                                  targetOff, ws->doc.bomBytes());
                }
            }
            currentOffset_ = targetOff;
            progressDirty_ = true;
            layoutDirty_ = true;
            ctx.readingRun.onPageTurn(ctx.state.nowMs, 1u);
            ctx.compositor.invalidateFull(false);
            char msg[40];
            std::snprintf(msg, sizeof(msg), tr(lang, StrId::kReaderJumpPercentDoneFmt),
                          static_cast<unsigned>(pct));
            ctx.commands.push(core::Command::toast(msg));
        } else if (ev.data.dialog.requestId == kDlgJumpPage) {
            if (val > 0 && !page_.readError) {
                jumpPage_ = static_cast<uint16_t>(val);
                advancePageJump(ctx, *ws, true);
            }
        } else if (ev.data.dialog.requestId == kDlgBookmarks) {
            if (val >= 0 && static_cast<uint8_t>(val) < ws->state.bookmarkCount()) {
                uint32_t off = ws->state.bookmarkAt(static_cast<uint8_t>(val));
                if (ws->doc.stream()) {
                    off = reader::alignOffsetToCharBoundary(*ws->doc.stream(), ws->doc.encoding(),
                                                            off, ws->doc.bomBytes());
                }
                currentOffset_ = off;
                progressDirty_ = true;
                layoutDirty_ = true;
                ctx.readingRun.onPageTurn(ctx.state.nowMs, 1u);
                ctx.compositor.invalidateFull(false);
            }
        }
        return;
    }

    if (ev.type != core::EventType::kAction) return;
    if (!ws->doc.isOpen()) {
        if (ev.data.action == core::Action::kConfirm) {
            ctx.commands.push(core::Command::pushApp(core::AppId::kFiles));
        } else if (ev.data.action == core::Action::kBack) {
            ctx.commands.push(core::Command::simple(core::CommandType::kPopScreen));
        }
        return;
    }

    if (subView_ != SubView::kBody) {
        handleSubViewAction(ev.data.action, ctx);
        return;
    }

    switch (ev.data.action) {
        case core::Action::kNext:
        case core::Action::kPageNext:
            notifiedAutoTurnCap_ = false;
            (void)advanceToNextPage(ctx, true);
            break;
        case core::Action::kPrev:
        case core::Action::kPagePrev:
            notifiedAutoTurnCap_ = false;
            if (!ws->pageIndex.isComplete() && ws->pageIndex.nextOffset() <= currentOffset_) {
                ctx.commands.push(core::Command::toast(tr(lang, StrId::kReaderIndexingPrev)));
            } else if (currentPage_ > 0u) {
                uint32_t prevOff = 0u;
                if (ws->pageIndex.getPageOffset(currentPage_ - 1u, prevOff)) {
                    currentOffset_ = prevOff;
                    --currentPage_;
                    progressDirty_ = true;
                    layoutDirty_ = true;
                    ctx.readingRun.onPageTurn(ctx.state.nowMs, 1u);
                    if (++unsavedTurns_ >= 5u && !persistProgress(ctx)) {
                        unsavedTurns_ = 0u;
                        ctx.commands.push(core::Command::toast(tr(lang, StrId::kErrorSaveFailed)));
                    }
                    ctx.compositor.invalidateFull(false);
                } else {
                    ws->pageIndex.rewind(ws->doc.bomBytes());
                    invalidateStatus();
                    ctx.commands.push(core::Command::toast(tr(lang, StrId::kReaderRebuildingPrev)));
                }
            } else {
                ctx.commands.push(core::Command::toast(tr(lang, StrId::kReaderFirstPage)));
            }
            break;
        case core::Action::kConfirm: {
            menuOverlay_.configure(*this);
            ctx.compositor.setOverlay(&menuOverlay_);
            break;
        }
        case core::Action::kBack:
            ctx.commands.push(core::Command::simple(core::CommandType::kPopScreen));
            break;
        default:
            break;
    }
}

void ReaderScreen::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                          core::Rect viewport, core::Rect damage) {
    const auto lang = activeLang(cfgRef_);
    using services::i18n::StrId;
    using services::i18n::tr;

    runtime::ReaderWorkspace* ws = workspace();
    if (!ws || !ws->doc.isOpen()) {
        const core::Rect body = {8, static_cast<int16_t>(viewport.h / 2 - 29),
                                 static_cast<int16_t>(viewport.w - 16), 58};
        if (body.intersects(damage)) {
            const uint8_t prevPx = font.pixelSize();
            font.setTargetPixelSize(12);
            canvas.drawBitmap1BppProgmem(static_cast<int16_t>(viewport.w / 2 - 12),
                                         body.y, gfx::icons::kBookOpen24, 24, 24, true);
            font.drawTextCentered(canvas, body.x, static_cast<int16_t>(body.y + 30),
                                  static_cast<uint16_t>(body.w),
                                  tr(lang, StrId::kReaderNoBookOpen), true);
            font.drawTextCentered(canvas, body.x, static_cast<int16_t>(body.y + 46),
                                  static_cast<uint16_t>(body.w),
                                  tr(lang, StrId::kReaderNoBookHint), true);
            font.setTargetPixelSize(prevPx);
        }
        return;
    }

    if (subView_ != SubView::kBody) {
        renderSubView(canvas, font, viewport, damage);
        return;
    }

    if (layoutDirty_ || lastViewport_ != viewport) {
        reflowCurrentPage(font, viewport);
    }

    if (page_.readError) {
        const core::Rect body = {8, static_cast<int16_t>(viewport.h / 2 - 14),
                                 static_cast<int16_t>(viewport.w - 16), 28};
        if (body.intersects(damage)) {
            const uint8_t prevPx = font.pixelSize();
            font.setTargetPixelSize(12);
            font.drawTextCentered(canvas, body.x, body.y, static_cast<uint16_t>(body.w),
                                  tr(lang, StrId::kErrorReadError), true);
            font.drawTextCentered(canvas, body.x, static_cast<int16_t>(body.y + 16),
                                  static_cast<uint16_t>(body.w),
                                  tr(lang, StrId::kErrorReadErrorHint), true);
            font.setTargetPixelSize(prevPx);
        }
        return;
    }

    drawPage(*ws, canvas, font, viewport, damage);
}

void ReaderScreen::drawReaderStatusBar(runtime::ReaderWorkspace& ws, gfx::Canvas& canvas,
                                       const gfx::FontRenderer& font, core::Rect viewport) {
    const int16_t sbH = statusBarHeightFor(viewport);
    const int16_t marginX = compositor::SystemBar::marginXFor(viewport);
    const int16_t barY = static_cast<int16_t>(viewport.h - sbH);
    canvas.fillRect(0, barY, viewport.w, sbH, false);
    if (viewport.w > marginX * 2) {
        canvas.drawHLine(marginX, barY, static_cast<int16_t>(viewport.w - marginX * 2), true);
    }

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    const int16_t textY = static_cast<int16_t>(barY + 1 + (sbH - 1 - 12) / 2);
    const unsigned pct = progressPercent(ws);

    // Left cluster: micro-icons (bookmark 12x12, auto-turn 12x12) + page/chapter
    int16_t leftX = marginX;
    if (ws.state.containsBookmark(currentOffset_)) {
        canvas.drawBitmap1BppProgmem(leftX, textY, gfx::icons::kBookmark12, 12, 12, true);
        leftX = static_cast<int16_t>(leftX + 14);
    }
    if (autoTurnRef_ && autoTurnRef_->intervalSeconds() > 0u && !autoTurnRef_->stoppedByEof() &&
        !autoTurnRef_->stoppedByCap()) {
        canvas.drawBitmap1BppProgmem(leftX, textY, gfx::icons::kPlay12, 12, 12, true);
        leftX = static_cast<int16_t>(leftX + 14);
    }

    // Right cluster: [bar] [pct%] [HH:MM] [battery]
    int16_t rightEdge = static_cast<int16_t>(viewport.w - marginX);
    const bool wide = (viewport.w >= 200);
    rightEdge = battery_.draw(canvas, font, leftX + 20, rightEdge, textY);
    if (clockText_[0]) {
        const uint16_t cw = font.measureText(clockText_);
        const int16_t cx = static_cast<int16_t>(rightEdge - static_cast<int16_t>(cw));
        if (cx > leftX + 24) {
            font.drawText(canvas, cx, textY, clockText_, true);
            rightEdge = static_cast<int16_t>(cx - 5);
        }
    }
    char pctBuf[8];
    std::snprintf(pctBuf, sizeof(pctBuf), "%u%%", pct);
    const uint16_t pw = font.measureText(pctBuf);
    const int16_t px = static_cast<int16_t>(rightEdge - static_cast<int16_t>(pw));
    if (px > leftX + 16) {
        font.drawText(canvas, px, textY, pctBuf, true);
        rightEdge = static_cast<int16_t>(px - 5);
    }
    if (wide) {
        const int16_t barW = viewport.w >= 360 ? 56 : 30;
        const int16_t bx = static_cast<int16_t>(rightEdge - barW);
        if (bx > leftX + 48) {
            uikit::drawProgressBar(canvas, {bx, static_cast<int16_t>(barY + 1 + (sbH - 1 - 5) / 2), barW, 5},
                                   pct, 100u, true);
            rightEdge = static_cast<int16_t>(bx - 6);
        }
    }

    // Left text: page number (+ chapter or title on landscape)
    char page[32];
    formatPage(ws, page, sizeof(page));
    if (rightEdge > leftX + 8) {
        leftX += font.drawTextEllipsis(canvas, leftX, textY, rightEdge - leftX, page, true) + 5;
        if (wide && rightEdge > leftX + 12) {
            const int16_t idx = chapterAt(ws.chapters, currentOffset_);
            font.drawTextEllipsis(canvas, leftX, textY, rightEdge - leftX,
                                  idx >= 0 ? ws.chapters.entry(idx).title : ws.doc.title(), true);
        }
    }
    font.setTargetPixelSize(prevPx);
}

void ReaderScreen::drawPage(runtime::ReaderWorkspace& workspace, gfx::Canvas& canvas,
                            const gfx::FontRenderer& font, core::Rect viewport, core::Rect damage) {
    auto* ws = &workspace;
    const gfx::IFontSource* fallback = readerFallbackSource(font);
    const gfx::FontRenderer activeFont(
        ws->externalFont.isOpen() ? static_cast<const gfx::IFontSource*>(&ws->externalFont)
                                  : fallback,
        fallback);
    const uint8_t targetPx = cfgRef_ ? cfgRef_->readingFontSizePx : 12u;
    activeFont.setTargetPixelSize(targetPx);

    const reader::LayoutConfig lc = buildLayoutConfig(viewport, *cfgRef_, ws->fontId);
    const int16_t padX = static_cast<int16_t>((viewport.w - static_cast<int16_t>(lc.maxWidthPx)) / 2);
    const int16_t topY = 4;

    reader::StreamWindow win(*ws->doc.stream());
    auto& lineUtf8 = ws->lineUtf8;
    for (uint8_t i = 0; i < page_.lineCount; ++i) {
        const int16_t ly = static_cast<int16_t>(topY + i * lc.lineStepPx);
        const core::Rect lineRect{padX, ly, static_cast<int16_t>(lc.maxWidthPx),
                                  static_cast<int16_t>(lc.lineStepPx)};
        if (!lineRect.intersects(damage)) continue;

        const auto& span = page_.lines[i];
        reader::TextDecoder dec(win, ws->doc.encoding(), span.startOffset);
        size_t outLen = 0;
        reader::DecodedChar ch{};
        while (dec.offset() < span.startOffset + span.byteLen && dec.next(ch)) {
            if (outLen + 4u > sizeof(lineUtf8)) break;
            outLen += reader::encodeUtf8(ch.codepoint, lineUtf8 + outLen);
        }
        lineUtf8[outLen] = '\0';
        if (outLen > 0u) {
            if (!span.hardBreak && lc.maxWidthPx > span.pixelWidth) {
                activeFont.drawTextJustified(canvas, padX, ly, lc.maxWidthPx, lineUtf8, outLen, true);
            } else {
                activeFont.drawText(canvas, padX, ly, lineUtf8, outLen, true);
            }
        }
    }

    if (showStatusBar_) {
        const int16_t sbH = statusBarHeightFor(viewport);
        const core::Rect footer{0, static_cast<int16_t>(viewport.h - sbH), viewport.w, sbH};
        if (footer.intersects(damage)) {
            drawReaderStatusBar(*ws, canvas, font, viewport);
        }
    }
}

}  // namespace apps

#include "reader_screen.h"
#include "book_repository.h"
#include "emergency_font.h"
#include "fhs_paths.h"
#include "i18n_generated.h"
#include "system_bar.h"
#include "text_decoder.h"

#include <cstdio>
#include <cstring>

namespace apps {

// Keep the permanent screen in .bss instead of storing its buffers in the image.
ReaderScreen::ReaderScreen() = default;

namespace {
constexpr int16_t kFooterH = 14;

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
}  // namespace

core::Status ReaderScreen::ChapterScanTask::step(const core::TaskBudget& budget,
                                                 core::TaskProgress& outProgress) {
    if (cancelled_ || !arena_) return core::Status::Fail(core::ErrorCode::kCancelled);
    runtime::ReaderWorkspace* ws = arena_->resolve(handle_);
    if (!ws || !ws->doc.isOpen() || !ws->doc.stream()) {
        cancelled_ = true;
        return core::Status::Fail(core::ErrorCode::kCancelled);
    }
    // Keep one scan bounded even when readAt must reopen the file on each window.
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

void ReaderScreen::loadExternalFont(runtime::ScreenContext& ctx, runtime::ReaderWorkspace* ws) {
    if (!ws) return;
    ws->externalFont.close();
    ws->fontStream.close();
    ws->fontId = 0u;

    const char* candidates[2] = {
        ctx.config.activeFontPath[0] ? ctx.config.activeFontPath : nullptr,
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
    runtime::ReaderWorkspace* ws = ctx.arena.acquireReader(core::AppId::kReader, &wsHandle_);
    showSystemBar_ = ctx.config.showSystemBar;
    portrait_ = (ctx.config.orientation == static_cast<uint8_t>(services::Orientation::kPortrait));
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
            lastFooterMinute_ = ctx.readingRun.activeMinutes();
        }
    }
}

void ReaderScreen::releaseWorkspace(runtime::ScreenContext& ctx) {
    ctx.readingRun.onLeaveReader(ctx.state.nowMs);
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
    const auto lang = activeLang(&ctx.config);
    if (!persistProgress(ctx)) {
        // Keep in-memory progressDirty_ & currentOffset_ so onResume() can recover it.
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
        ctx.compositor.invalidate(ctx.compositor.contentRect());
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

reader::LayoutConfig ReaderScreen::buildLayoutConfig(core::Rect viewport, const services::Config& cfg,
                                                     uint32_t fontId) const {
    reader::LayoutConfig lc{};
    int16_t padX = 8;
    int16_t lineGap = 3;
    switch (static_cast<services::LayoutPreset>(cfg.layout)) {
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

    const int16_t top = showSystemBar_ ? compositor::SystemBar::kHeight + 2 : 4;
    const int16_t availW = static_cast<int16_t>(viewport.w - 2 * padX);
    const int16_t availH = static_cast<int16_t>(viewport.h - top - kFooterH - 2);
    lc.fontPixelSize = cfg.fontPixelSize;
    lc.lineStepPx = static_cast<uint8_t>(cfg.fontPixelSize + lineGap);
    lc.maxWidthPx = availW > 32 ? static_cast<uint16_t>(availW) : 32u;
    const int16_t lines = availH / lc.lineStepPx;
    lc.maxLines = lines < 1 ? 1u : (lines > reader::PageLayout::kMaxLinesCap
                                        ? reader::PageLayout::kMaxLinesCap
                                        : static_cast<uint8_t>(lines));
    lc.viewportW = static_cast<uint16_t>(viewport.w > 0 ? viewport.w : 0);
    lc.viewportH = static_cast<uint16_t>(viewport.h > 0 ? viewport.h : 0);
    lc.marginX = static_cast<uint8_t>(padX > 0 ? padX : 0);
    lc.marginTop = static_cast<uint8_t>(top > 0 ? top : 0);
    lc.marginBottom = static_cast<uint8_t>(kFooterH + 2);
    lc.portrait = portrait_;
    lc.kinsokuEnabled = cfg.enableKinsoku;
    lc.keepAsciiWords = cfg.wrapAsciiWords;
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
    const gfx::FontRenderer activeFont(
        ws->externalFont.isOpen() ? static_cast<const gfx::IFontSource*>(&ws->externalFont)
                                  : font.primarySource(),
        font.primarySource());
    activeFont.setTargetPixelSize(cfgRef_->fontPixelSize);

    const reader::LayoutConfig lc = buildLayoutConfig(viewport, *cfgRef_, ws->fontId);
    reader::TextPaginator paginator(activeFont, lc);
    paginator.setEncoding(ws->doc.encoding());

    const uint32_t idxHash = paginator.indexHash();
    if (ws->pageIndex.fileSize() != ws->doc.size() ||
        ws->pageIndex.layoutHash() != idxHash ||
        lastViewport_ != viewport) {
        openPageIndexForLayout(*ws, idxHash);
    }
    if (ws->doc.stream()) {
        currentOffset_ = reader::alignOffsetToCharBoundary(*ws->doc.stream(), ws->doc.encoding(),
                                                           currentOffset_, ws->doc.bomBytes());
    }
    // Never scan from byte zero to a deep bookmark in render(). A sequential turn
    // reuses the layout just computed. On a jump, catch up one page per tick.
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

void ReaderScreen::onEvent(const core::Event& ev, runtime::ScreenContext& ctx) {
    cfgRef_ = &ctx.config;
    readingRunRef_ = &ctx.readingRun;
    autoTurnRef_ = &ctx.autoTurn;
    runtime::ReaderWorkspace* ws = workspace();
    if (!ws) return;

    const auto lang = activeLang(&ctx.config);
    using services::i18n::StrId;
    using services::i18n::tr;

    if (ev.type == core::EventType::kTick) {
        if (ws->doc.isOpen()) {
            ctx.readingRun.tick(ev.timestampMs);
            const uint32_t mins = ctx.readingRun.activeMinutes();
            if (mins != lastFooterMinute_ && ctx.compositor.activeOverlay() == nullptr) {
                lastFooterMinute_ = mins;
                const core::Rect vp = ctx.compositor.viewport();
                ctx.compositor.invalidate({0, static_cast<int16_t>(vp.h - kFooterH), vp.w, kFooterH});
            }

            const bool inReaderBody = !layoutDirty_ && !page_.readError &&
                                      ctx.compositor.activeOverlay() == nullptr;
            const bool atEof = page_.reachedEof || page_.nextOffset >= ws->doc.size();
            const bool wasCap = ctx.autoTurn.stoppedByCap();
            if (ctx.autoTurn.poll(ev.timestampMs, inReaderBody, atEof)) {
                (void)advanceToNextPage(ctx, false);
            } else if (!wasCap && ctx.autoTurn.stoppedByCap() && !notifiedAutoTurnCap_) {
                notifiedAutoTurnCap_ = true;
                ctx.commands.push(core::Command::toast(tr(lang, StrId::kReaderAutoTurnCapReached)));
            }
        }

        if (layoutDirty_ || !ws->doc.isOpen() || page_.readError || ws->pageIndex.isComplete() ||
            ws->pageIndex.nextOffset() > currentOffset_) return;
        // Rebuild only one earlier page per tick. The current text stays usable.
        gfx::EmergencyFont fallback;
        gfx::FontRenderer font(ws->externalFont.isOpen()
                                  ? static_cast<const gfx::IFontSource*>(&ws->externalFont)
                                  : &fallback, &fallback);
        font.setTargetPixelSize(ctx.config.fontPixelSize);
        reader::TextPaginator paginator(font, buildLayoutConfig(lastViewport_, ctx.config, ws->fontId));
        paginator.setEncoding(ws->doc.encoding());
        if (!ws->pageIndex.stepIndex(*ws->doc.stream(), paginator, 1u)) {
            page_.readError = true;
            ctx.compositor.invalidate(ctx.compositor.contentRect());
        } else if (ws->pageIndex.nextOffset() > currentOffset_ || ws->pageIndex.isComplete()) {
            currentPage_ = ws->pageIndex.locatePageByOffset(*ws->doc.stream(), paginator, currentOffset_);
            ctx.compositor.invalidate(ctx.compositor.contentRect());
        }
        return;
    }

    if (ev.type == core::EventType::kDialogResult) {
        if (!ev.data.dialog.accepted) return;
        const int16_t val = ev.data.dialog.value;

        if (ev.data.dialog.requestId == kDlgMenu) {
            switch (val) {
                case 0: {  // TOC / Chapters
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
                        const char* titles[uikit::OptionPicker::kMaxOptions]{};
                        const uint8_t n = ws->chapters.count() > uikit::OptionPicker::kMaxOptions
                                              ? uikit::OptionPicker::kMaxOptions
                                              : static_cast<uint8_t>(ws->chapters.count());
                        for (uint8_t i = 0; i < n; ++i) titles[i] = ws->chapters.entry(i).title;
                        auto* picker = ctx.overlaySlot.emplace<uikit::OptionPicker>(
                            kDlgChapters, tr(lang, StrId::kReaderChaptersTitle), titles, n, 0u);
                        ctx.compositor.setOverlay(picker);
                    }
                    break;
                }
                case 1: {  // Jump submenu (Percent / Page / Bookmarks)
                    const char* items[] = {
                        tr(lang, StrId::kReaderJumpPercent),
                        tr(lang, StrId::kReaderJumpPage),
                        tr(lang, StrId::kReaderBookmarksTitle),
                    };
                    auto* sheet = ctx.overlaySlot.emplace<uikit::ActionSheet>(
                        kDlgJumpMenu, tr(lang, StrId::kReaderJump), items, 3u, 0u);
                    ctx.compositor.setOverlay(sheet);
                    break;
                }
                case 2: {  // Bookmark toggle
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
                    break;
                }
                case 3: {  // Type & Reading submenu (Font / Orientation / Auto Turn / Encoding / Book Info)
                    const char* items[] = {
                        tr(lang, StrId::kSettingsFontSize),
                        tr(lang, StrId::kSettingsOrientation),
                        tr(lang, StrId::kSettingsAutoTurn),
                        tr(lang, StrId::kReaderEncoding),
                        tr(lang, StrId::kReaderBookInfo),
                    };
                    auto* sheet = ctx.overlaySlot.emplace<uikit::ActionSheet>(
                        kDlgTypeMenu, tr(lang, StrId::kReaderType), items, 5u, 0u);
                    ctx.compositor.setOverlay(sheet);
                    break;
                }
                case 4:  // Files
                    ctx.commands.push(core::Command::pushApp(core::AppId::kFiles));
                    break;
                case 5:  // Sleep
                    ctx.commands.push(core::Command::sleep(core::SleepReason::kManual));
                    break;
            }
        } else if (ev.data.dialog.requestId == kDlgJumpMenu) {
            if (val == 0) {  // Jump by percentage (0..100%, step 5%)
                const int16_t curPct = ws->doc.size() > 0u
                                           ? static_cast<int16_t>(
                                                 (static_cast<uint64_t>(currentOffset_) * 100u) /
                                                 ws->doc.size())
                                           : 0;
                const int16_t snapped = static_cast<int16_t>(((curPct + 2) / 5) * 5);
                auto* dlg = ctx.overlaySlot.emplace<uikit::StepperDialog>(
                    kDlgJumpPercent, tr(lang, StrId::kReaderJumpPercent), snapped, 0, 100, 5, "%");
                ctx.compositor.setOverlay(dlg);
            } else if (val == 1) {  // Jump by indexed page number
                const uint32_t maxP = ws->pageIndex.indexedPages() > (currentPage_ + 1u)
                                          ? ws->pageIndex.indexedPages()
                                          : (currentPage_ + 1u);
                const int16_t cappedMax = maxP > 32000u ? 32000 : static_cast<int16_t>(maxP);
                const int16_t curP = (currentPage_ + 1u) > static_cast<uint32_t>(cappedMax)
                                         ? cappedMax
                                         : static_cast<int16_t>(currentPage_ + 1u);
                const int16_t step = cappedMax > 300 ? 10 : (cappedMax > 50 ? 5 : 1);
                auto* dlg = ctx.overlaySlot.emplace<uikit::StepperDialog>(
                    kDlgJumpPage, tr(lang, StrId::kReaderJumpPage), curP, 1, cappedMax, step, "");
                ctx.compositor.setOverlay(dlg);
            } else if (val == 2) {  // Jump to Bookmark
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
            const uint32_t targetPage = val > 1 ? static_cast<uint32_t>(val - 1) : 0u;
            uint32_t targetOff = ws->doc.bomBytes();
            if (ws->pageIndex.getPageOffset(targetPage, targetOff)) {
                currentOffset_ = targetOff;
                currentPage_ = targetPage;
                progressDirty_ = true;
                layoutDirty_ = true;
                ctx.readingRun.onPageTurn(ctx.state.nowMs, 1u);
                ctx.compositor.invalidateFull(false);
                char msg[40];
                std::snprintf(msg, sizeof(msg), tr(lang, StrId::kReaderJumpPageDoneFmt),
                              static_cast<unsigned>(targetPage + 1u));
                ctx.commands.push(core::Command::toast(msg));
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
        } else if (ev.data.dialog.requestId == kDlgTypeMenu) {
            switch (val) {
                case 0: {  // Font Size
                    const char* sizes[] = {"12px", "14px", "16px", "18px", "20px", "24px"};
                    uint8_t cur = 0;
                    for (uint8_t i = 0; i < services::kReaderFontSizeCount; ++i) {
                        if (services::kReaderFontSizes[i] == ctx.config.fontPixelSize) cur = i;
                    }
                    auto* picker = ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgFontSize, tr(lang, StrId::kSettingsFontSize), sizes, 6u, cur);
                    ctx.compositor.setOverlay(picker);
                    break;
                }
                case 1:  // Orientation toggle
                    portrait_ = !portrait_;
                    ctx.config.orientation = portrait_
                                                 ? static_cast<uint8_t>(services::Orientation::kPortrait)
                                                 : static_cast<uint8_t>(services::Orientation::kLandscape);
                    layoutDirty_ = true;
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                    break;
                case 2: {  // Auto Turn
                    char optBuf[services::AutoTurnController::kPresetCount][16]{};
                    const char* opts[services::AutoTurnController::kPresetCount]{};
                    uint8_t cur = 0u;
                    const uint16_t curSec = ctx.autoTurn.intervalSeconds();
                    for (size_t i = 0; i < services::AutoTurnController::kPresetCount; ++i) {
                        const uint16_t sec = services::AutoTurnController::kPresets[i];
                        if (sec == 0u) {
                            std::snprintf(optBuf[i], sizeof(optBuf[i]), "%s", tr(lang, StrId::kCommonOff));
                        } else {
                            std::snprintf(optBuf[i], sizeof(optBuf[i]), tr(lang, StrId::kCommonSecondsFmt),
                                          static_cast<unsigned>(sec));
                        }
                        opts[i] = optBuf[i];
                        if (sec == curSec) cur = static_cast<uint8_t>(i);
                    }
                    auto* picker = ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgAutoTurn, tr(lang, StrId::kSettingsAutoTurn), opts,
                        static_cast<uint8_t>(services::AutoTurnController::kPresetCount), cur);
                    ctx.compositor.setOverlay(picker);
                    break;
                }
                case 3: {  // Manual Encoding Switch
                    const char* encOpts[4] = {
                        tr(lang, StrId::kReaderEncodingAuto),
                        tr(lang, StrId::kReaderEncodingUtf8),
                        tr(lang, StrId::kReaderEncodingUtf16Le),
                        tr(lang, StrId::kReaderEncodingUtf16Be),
                    };
                    const uint8_t cur = static_cast<uint8_t>(ws->state.preference());
                    auto* picker = ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgEncoding, tr(lang, StrId::kReaderEncoding), encOpts, 4u, cur < 4u ? cur : 0u);
                    ctx.compositor.setOverlay(picker);
                    break;
                }
                case 4: {  // Book Info + ReadingRun summary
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
                        kDlgBookInfo, tr(lang, StrId::kReaderBookInfo), body, tr(lang, StrId::kCommonOk));
                    ctx.compositor.setOverlay(box);
                    break;
                }
            }
        } else if (ev.data.dialog.requestId == kDlgFontSize) {
            if (val >= 0 && static_cast<size_t>(val) < services::kReaderFontSizeCount) {
                ctx.config.fontPixelSize = services::kReaderFontSizes[val];
                layoutDirty_ = true;
                ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
            }
        } else if (ev.data.dialog.requestId == kDlgAutoTurn) {
            if (val >= 0 && static_cast<size_t>(val) < services::AutoTurnController::kPresetCount) {
                const uint16_t sec = services::AutoTurnController::kPresets[val];
                ctx.autoTurn.setIntervalSeconds(sec, ctx.state.nowMs);
                notifiedAutoTurnCap_ = false;
                if (sec == 0u) {
                    ctx.commands.push(core::Command::toast(tr(lang, StrId::kReaderAutoTurnStopped)));
                } else {
                    char msg[32];
                    std::snprintf(msg, sizeof(msg), "%s: %us", tr(lang, StrId::kSettingsAutoTurn),
                                  static_cast<unsigned>(sec));
                    ctx.commands.push(core::Command::toast(msg));
                }
                ctx.compositor.invalidate(ctx.compositor.contentRect());
            }
        } else if (ev.data.dialog.requestId == kDlgEncoding) {
            if (val >= 0 && val <= 3) {
                applyEncodingPreference(ctx, *ws, static_cast<reader::EncodingPreference>(val));
            }
        } else if (ev.data.dialog.requestId == kDlgChapters) {
            if (val >= 0 && static_cast<uint16_t>(val) < ws->chapters.count()) {
                currentOffset_ = ws->chapters.entry(static_cast<uint16_t>(val)).byteOffset;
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
                    ctx.compositor.invalidate(ctx.compositor.contentRect());
                } else {
                    openPageIndexForLayout(*ws, ws->pageIndex.layoutHash());
                    ctx.commands.push(core::Command::toast(tr(lang, StrId::kReaderRebuildingPrev)));
                }
            } else {
                ctx.commands.push(core::Command::toast(tr(lang, StrId::kReaderFirstPage)));
            }
            break;
        case core::Action::kConfirm: {
            const bool isBm = ws->state.containsBookmark(currentOffset_);
            const char* items[] = {
                tr(lang, StrId::kReaderToc),
                tr(lang, StrId::kReaderJump),
                tr(lang, isBm ? StrId::kReaderBookmarked : StrId::kReaderBookmarkAdd),
                tr(lang, StrId::kReaderType),
                tr(lang, StrId::kReaderBooks),
                tr(lang, StrId::kReaderSleep),
            };
            auto* sheet = ctx.overlaySlot.emplace<uikit::ActionSheet>(
                kDlgMenu, tr(lang, StrId::kLauncherReader), items, 6u, 0u);
            ctx.compositor.setOverlay(sheet);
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
        const core::Rect body = {8, static_cast<int16_t>(viewport.h / 2 - 18),
                                 static_cast<int16_t>(viewport.w - 16), 36};
        if (body.intersects(damage)) {
            const uint8_t prevPx = font.pixelSize();
            font.setTargetPixelSize(12);
            font.drawTextCentered(canvas, body.x, body.y, static_cast<uint16_t>(body.w),
                                  tr(lang, StrId::kReaderNoBookOpen), true);
            font.drawTextCentered(canvas, body.x, static_cast<int16_t>(body.y + 16),
                                  static_cast<uint16_t>(body.w),
                                  tr(lang, StrId::kReaderNoBookHint), true);
            font.setTargetPixelSize(prevPx);
        }
        return;
    }

    if (layoutDirty_ || lastViewport_ != viewport) {
        reflowCurrentPage(font, viewport);
    }

    if (page_.readError) {
        const core::Rect body = {8, static_cast<int16_t>(viewport.h / 2 - 18),
                                 static_cast<int16_t>(viewport.w - 16), 36};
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

void ReaderScreen::drawPage(runtime::ReaderWorkspace& workspace, gfx::Canvas& canvas,
                            const gfx::FontRenderer& font, core::Rect viewport, core::Rect damage) {
    auto* ws = &workspace;
    const auto lang = activeLang(cfgRef_);
    using services::i18n::StrId;
    using services::i18n::tr;

    const gfx::FontRenderer activeFont(
        ws->externalFont.isOpen() ? static_cast<const gfx::IFontSource*>(&ws->externalFont)
                                  : font.primarySource(),
        font.primarySource());
    const uint8_t targetPx = cfgRef_ ? cfgRef_->fontPixelSize : 12u;
    activeFont.setTargetPixelSize(targetPx);

    const reader::LayoutConfig lc = buildLayoutConfig(viewport, *cfgRef_, ws->fontId);
    const int16_t padX = static_cast<int16_t>((viewport.w - static_cast<int16_t>(lc.maxWidthPx)) / 2);
    const int16_t topY = showSystemBar_ ? compositor::SystemBar::kHeight + 2 : 4;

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

    // Bottom progress footer
    const core::Rect footer{0, static_cast<int16_t>(viewport.h - kFooterH), viewport.w, kFooterH};
    if (footer.intersects(damage)) {
        canvas.drawHLine(0, footer.y, viewport.w, true);
        const unsigned pct = ws->doc.size() > 0u
                                 ? static_cast<unsigned>((static_cast<uint64_t>(page_.nextOffset) * 100u) /
                                                         ws->doc.size())
                                 : 100u;
        char foot[80];
        if (!ws->pageIndex.isComplete() && ws->pageIndex.nextOffset() <= currentOffset_) {
            std::snprintf(foot, sizeof(foot), tr(lang, StrId::kReaderIndexingFmt), pct);
        } else {
            char dur[16]{};
            if (readingRunRef_ && readingRunRef_->activeMinutes() > 0u) {
                readingRunRef_->formatDurationWith(dur, sizeof(dur),
                                                   services::i18n::durationMinutesFmt(lang),
                                                   services::i18n::durationHoursMinutesFmt(lang));
            }
            const bool autoOn = autoTurnRef_ && autoTurnRef_->intervalSeconds() > 0u;
            const char* autoTag = autoOn ? "  [A]" : "";
            const char* noFontTag = !ws->externalFont.isOpen() ? "  [No ExtFont]" : "";
            if (dur[0]) {
                std::snprintf(foot, sizeof(foot), "P.%lu  %u%%  %s%s%s",
                              static_cast<unsigned long>(currentPage_ + 1u), pct, dur, autoTag, noFontTag);
            } else {
                std::snprintf(foot, sizeof(foot), "P.%lu  %u%%%s%s",
                              static_cast<unsigned long>(currentPage_ + 1u), pct, autoTag, noFontTag);
            }
        }
        const uint8_t prevPx = font.pixelSize();
        font.setTargetPixelSize(12);
        font.drawTextCentered(canvas, 4, static_cast<int16_t>(footer.y + 1),
                              static_cast<uint16_t>(viewport.w - 8), foot, true);
        font.setTargetPixelSize(prevPx);
    }
}

}  // namespace apps

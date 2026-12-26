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

#include "reader_screen_internal.h"

namespace apps {

using namespace reader_detail;

// Keep the permanent screen in .bss instead of storing its buffers in the image.
ReaderScreen::ReaderScreen() = default;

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
                        reason = StrId::kReaderChapterScanBusy;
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


}  // namespace apps

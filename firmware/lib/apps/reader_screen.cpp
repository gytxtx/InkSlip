#include "reader_screen.h"
#include "book_repository.h"
#include "emergency_font.h"
#include "fhs_paths.h"
#include "system_bar.h"
#include "text_decoder.h"

#include <cstdio>
#include <cstring>

namespace apps {

// Keep the permanent screen in .bss instead of storing its buffers in the image.
ReaderScreen::ReaderScreen() = default;

namespace {
constexpr int16_t kFooterH = 14;
}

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
    return "Reader";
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
    runtime::ReaderWorkspace* ws = ctx.arena.acquireReader(core::AppId::kReader, &wsHandle_);
    cfgRef_ = &ctx.config;
    showSystemBar_ = ctx.config.showSystemBar;
    portrait_ = (ctx.config.orientation == static_cast<uint8_t>(services::Orientation::kPortrait));
    layoutDirty_ = true;
    page_ = {};

    loadExternalFont(ctx, ws);

    if (ws && bookPath && bookPath[0]) {
        if (bookPath != bookPath_) std::snprintf(bookPath_, sizeof(bookPath_), "%s", bookPath);
        reader::BookRepository repo(ctx.vfs);
        if (repo.openBook(bookPath_, ws->doc, ws->state)) {
            const auto detection = ws->doc.detection();
            if (!ws->doc.size()) {
                ctx.commands.push(core::Command::toast("Empty book"));
            } else if (detection.invalidUtf8 || detection.suspectedBinary ||
                       detection.encoding == reader::TextEncoding::kUtf32LE ||
                       detection.encoding == reader::TextEncoding::kUtf32BE) {
                ctx.commands.push(core::Command::toast("Check encoding - use UTF-8 or UTF-16"));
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
        }
    }
}

void ReaderScreen::releaseWorkspace(runtime::ScreenContext& ctx) {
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
    if (!persistProgress(ctx)) {
        // Keep in-memory progressDirty_ & currentOffset_ so onResume() can recover it.
        ctx.commands.push(core::Command::toast("Progress save failed"));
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
    runtime::ReaderWorkspace* ws = workspace();
    if (!ws) return;

    if (ev.type == core::EventType::kTick) {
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
        if (ev.data.dialog.requestId == kDlgMenu) {
            switch (ev.data.dialog.value) {
                case 0: {  // Display available results without a synchronous scan.
                    if (ws->chapters.count() == 0u) {
                        if (ws->doc.isOpen() && !ws->chapters.isComplete()) {
                            const uint32_t pct = ws->doc.size() > 0u
                                                     ? static_cast<uint32_t>(
                                                           (static_cast<uint64_t>(ws->chapters.cursor()) * 100u) /
                                                           ws->doc.size())
                                                     : 0u;
                            char msg[40];
                            std::snprintf(msg, sizeof(msg), "Scanning chapters %lu%%",
                                          static_cast<unsigned long>(pct));
                            ctx.commands.push(core::Command::toast(msg));
                        } else {
                            ctx.commands.push(core::Command::toast("No chapters found"));
                        }
                    } else {
                        const char* titles[uikit::OptionPicker::kMaxOptions]{};
                        const uint8_t n = ws->chapters.count() > uikit::OptionPicker::kMaxOptions
                                              ? uikit::OptionPicker::kMaxOptions
                                              : static_cast<uint8_t>(ws->chapters.count());
                        for (uint8_t i = 0; i < n; ++i) titles[i] = ws->chapters.entry(i).title;
                        auto* picker = ctx.overlaySlot.emplace<uikit::OptionPicker>(
                            kDlgChapters, "Chapters", titles, n, 0u);
                        ctx.compositor.setOverlay(picker);
                    }
                    break;
                }
                case 1: {  // Bookmark toggle
                    if (ws->state.bookmarkCount() >= reader::BookState::kMaxBookmarks &&
                        !ws->state.containsBookmark(currentOffset_)) {
                        ctx.commands.push(core::Command::toast("Bookmark limit reached"));
                        break;
                    }
                    const bool added = ws->state.toggleBookmark(currentOffset_);
                    progressDirty_ = true;
                    if (persistProgress(ctx)) {
                        ctx.commands.push(core::Command::toast(added ? "Bookmarked" : "Bookmark removed"));
                    } else {
                        ctx.commands.push(core::Command::toast("Bookmark save failed"));
                    }
                    break;
                }
                case 2: {  // Font Size
                    const char* sizes[] = {"12px", "14px", "16px", "18px", "20px", "24px"};
                    uint8_t cur = 0;
                    for (uint8_t i = 0; i < services::kReaderFontSizeCount; ++i) {
                        if (services::kReaderFontSizes[i] == ctx.config.fontPixelSize) cur = i;
                    }
                    auto* picker = ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgFontSize, "Font Size", sizes, 6u, cur);
                    ctx.compositor.setOverlay(picker);
                    break;
                }
                case 3:  // Orientation toggle
                    portrait_ = !portrait_;
                    ctx.config.orientation = portrait_
                                                 ? static_cast<uint8_t>(services::Orientation::kPortrait)
                                                 : static_cast<uint8_t>(services::Orientation::kLandscape);
                    layoutDirty_ = true;
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                    break;
                case 4:  // Files
                    ctx.commands.push(core::Command::pushApp(core::AppId::kFiles));
                    break;
                case 5:  // Sleep
                    ctx.commands.push(core::Command::sleep(core::SleepReason::kManual));
                    break;
            }
        } else if (ev.data.dialog.requestId == kDlgFontSize) {
            const int16_t idx = ev.data.dialog.value;
            if (idx >= 0 && static_cast<size_t>(idx) < services::kReaderFontSizeCount) {
                ctx.config.fontPixelSize = services::kReaderFontSizes[idx];
                layoutDirty_ = true;
                ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
            }
        } else if (ev.data.dialog.requestId == kDlgChapters) {
            const int16_t idx = ev.data.dialog.value;
            if (idx >= 0 && static_cast<uint16_t>(idx) < ws->chapters.count()) {
                currentOffset_ = ws->chapters.entry(static_cast<uint16_t>(idx)).byteOffset;
                progressDirty_ = true;
                layoutDirty_ = true;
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
            if (!page_.reachedEof && page_.nextOffset > currentOffset_ && page_.nextOffset < ws->doc.size()) {
                currentOffset_ = page_.nextOffset;
                ++currentPage_;
                progressDirty_ = true;
                layoutDirty_ = true;
                if (++unsavedTurns_ >= 5u && !persistProgress(ctx)) {
                    unsavedTurns_ = 0;
                    ctx.commands.push(core::Command::toast("Progress save failed"));
                }
                ctx.compositor.invalidate(ctx.compositor.contentRect());
            } else {
                ctx.commands.push(core::Command::toast("End of book"));
            }
            break;
        case core::Action::kPrev:
        case core::Action::kPagePrev:
            if (!ws->pageIndex.isComplete() && ws->pageIndex.nextOffset() <= currentOffset_) {
                ctx.commands.push(core::Command::toast("Indexing previous pages"));
            } else if (currentPage_ > 0u) {
                uint32_t prevOff = 0u;
                if (ws->pageIndex.getPageOffset(currentPage_ - 1u, prevOff)) {
                    currentOffset_ = prevOff;
                    --currentPage_;
                    progressDirty_ = true;
                    layoutDirty_ = true;
                    if (++unsavedTurns_ >= 5u && !persistProgress(ctx)) {
                        unsavedTurns_ = 0;
                        ctx.commands.push(core::Command::toast("Progress save failed"));
                    }
                    ctx.compositor.invalidate(ctx.compositor.contentRect());
                } else {
                    openPageIndexForLayout(*ws, ws->pageIndex.layoutHash());
                    ctx.commands.push(core::Command::toast("Rebuilding previous pages"));
                }
            } else {
                ctx.commands.push(core::Command::toast("First page"));
            }
            break;
        case core::Action::kConfirm: {
            const char* items[] = {"Chapters", "Bookmark", "Font Size", "Rotate", "Files", "Sleep"};
            auto* sheet = ctx.overlaySlot.emplace<uikit::ActionSheet>(kDlgMenu, "Reader", items, 6u, 0u);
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
    runtime::ReaderWorkspace* ws = workspace();
    if (!ws || !ws->doc.isOpen()) {
        const core::Rect body = {8, static_cast<int16_t>(viewport.h / 2 - 18),
                                 static_cast<int16_t>(viewport.w - 16), 36};
        if (body.intersects(damage)) {
            const uint8_t prevPx = font.pixelSize();
            font.setTargetPixelSize(12);
            font.drawTextCentered(canvas, body.x, body.y, static_cast<uint16_t>(body.w),
                                  "No book open", true);
            font.drawTextCentered(canvas, body.x, static_cast<int16_t>(body.y + 16),
                                  static_cast<uint16_t>(body.w),
                                  "Long press to browse /books", true);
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
                                  "Read error - storage unavailable", true);
            font.drawTextCentered(canvas, body.x, static_cast<int16_t>(body.y + 16),
                                  static_cast<uint16_t>(body.w),
                                  "Press Back or Home to recover", true);
            font.setTargetPixelSize(prevPx);
        }
        return;
    }

    drawPage(*ws, canvas, font, viewport, damage);
}

void ReaderScreen::drawPage(runtime::ReaderWorkspace& workspace, gfx::Canvas& canvas,
                            const gfx::FontRenderer& font, core::Rect viewport, core::Rect damage) {
    auto* ws = &workspace;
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
        const uint32_t pct = ws->doc.size() > 0u
                                 ? static_cast<uint32_t>((static_cast<uint64_t>(page_.nextOffset) * 100u) /
                                                         ws->doc.size())
                                 : 100u;
        char foot[64];
        if (!ws->pageIndex.isComplete() && ws->pageIndex.nextOffset() <= currentOffset_) {
            std::snprintf(foot, sizeof(foot), "Indexing  %lu%%", static_cast<unsigned long>(pct));
        } else if (!ws->externalFont.isOpen()) {
            std::snprintf(foot, sizeof(foot), "P.%lu  %lu%%  [No ExtFont]",
                          static_cast<unsigned long>(currentPage_ + 1u),
                          static_cast<unsigned long>(pct));
        } else {
            std::snprintf(foot, sizeof(foot), "P.%lu  %lu%%",
                          static_cast<unsigned long>(currentPage_ + 1u),
                          static_cast<unsigned long>(pct));
        }
        const uint8_t prevPx = font.pixelSize();
        font.setTargetPixelSize(12);
        font.drawTextCentered(canvas, 4, static_cast<int16_t>(footer.y + 1),
                              static_cast<uint16_t>(viewport.w - 8), foot, true);
        font.setTargetPixelSize(prevPx);
    }
}

}  // namespace apps

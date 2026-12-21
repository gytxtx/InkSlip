#include "reader_screen.h"
#include "book_repository.h"
#include "fhs_paths.h"
#include "system_bar.h"
#include "text_decoder.h"

#include <cstdio>
#include <cstring>

namespace apps {

namespace {
constexpr int16_t kFooterH = 14;
}

const char* ReaderScreen::barTitle() const {
    if (ws_ && ws_->doc.isOpen() && ws_->doc.title()[0]) {
        return ws_->doc.title();
    }
    return "Reader";
}

void ReaderScreen::loadExternalFont(runtime::ScreenContext& ctx) {
    if (!ws_) return;
    ws_->externalFont.close();
    ws_->fontStream.close();
    ws_->activeFontPath[0] = '\0';

    const char* candidates[2] = {
        ctx.config.activeFontPath[0] ? ctx.config.activeFontPath : nullptr,
        vfs::kSystemDefaultFont,
    };
    for (const char* path : candidates) {
        if (!path || !path[0]) continue;
        if (ws_->fontStream.open(ctx.vfs, path) && ws_->externalFont.open(&ws_->fontStream)) {
            std::snprintf(ws_->activeFontPath, sizeof(ws_->activeFontPath), "%s", path);
            return;
        }
        ws_->fontStream.close();
    }
}

void ReaderScreen::onEnter(runtime::ScreenContext& ctx) {
    ws_ = ctx.arena.acquireReader();
    cfgRef_ = &ctx.config;
    showSystemBar_ = ctx.config.showSystemBar;
    portrait_ = (ctx.config.orientation == static_cast<uint8_t>(services::Orientation::kPortrait));
    layoutDirty_ = true;
    unsavedTurns_ = 0u;
    page_ = {};

    loadExternalFont(ctx);

    const char* bookPath = ctx.state.pendingBookPath[0] ? ctx.state.pendingBookPath
                                                        : ctx.config.lastBookPath;
    if (ws_ && bookPath && bookPath[0]) {
        reader::BookRepository repo(ctx.vfs);
        if (repo.openBook(bookPath, ws_->doc, ws_->state)) {
            currentOffset_ = ws_->state.hasResume() ? ws_->state.resumeOffset() : ws_->doc.bomBytes();
            if (currentOffset_ >= ws_->doc.size()) currentOffset_ = ws_->doc.bomBytes();
            ws_->chapters.reset(ws_->doc.encoding());
        }
    }
}

void ReaderScreen::onExit(runtime::ScreenContext& ctx) {
    persistProgress(ctx);
    ws_ = nullptr;
    ctx.arena.release();
}

void ReaderScreen::persistProgress(runtime::ScreenContext& ctx) {
    if (!ws_ || !ws_->doc.isOpen()) return;
    ws_->state.setResume(currentOffset_);
    reader::BookRepository repo(ctx.vfs);
    (void)repo.saveBookState(ws_->doc.vfsPath(), ws_->state, ws_->doc.size());
    (void)ws_->pageIndex.persist();
    ctx.config.lastBookOffset = currentOffset_;
    unsavedTurns_ = 0u;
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
    lc.kinsokuEnabled = cfg.enableKinsoku;
    lc.keepAsciiWords = cfg.wrapAsciiWords;
    lc.fontIdentity = fontId;
    return lc;
}

void ReaderScreen::reflowCurrentPage(const gfx::FontRenderer& font, core::Rect viewport) {
    if (!ws_ || !ws_->doc.isOpen() || !cfgRef_) return;
    const gfx::FontRenderer activeFont(
        ws_->externalFont.isOpen() ? static_cast<const gfx::IFontSource*>(&ws_->externalFont)
                                   : font.primarySource(),
        font.primarySource());
    activeFont.setTargetPixelSize(cfgRef_->fontPixelSize);

    const uint32_t fontId = ws_->activeFontPath[0] ? core::fnv1a32(ws_->activeFontPath) : 0u;
    const reader::LayoutConfig lc = buildLayoutConfig(viewport, *cfgRef_, fontId);
    reader::TextPaginator paginator(activeFont, lc);
    paginator.setEncoding(ws_->doc.encoding());

    if (ws_->pageIndex.fileSize() != ws_->doc.size() || lastViewport_ != viewport) {
        ws_->pageIndex.open(nullptr, nullptr, ws_->doc.size(), paginator.indexHash(), ws_->doc.bomBytes());
    }
    currentPage_ = ws_->pageIndex.locatePageByOffset(*ws_->doc.stream(), paginator, currentOffset_);
    uint32_t alignedOff = currentOffset_;
    if (ws_->pageIndex.getPageOffset(currentPage_, alignedOff)) {
        currentOffset_ = alignedOff;
    }
    page_ = paginator.layoutPage(*ws_->doc.stream(), currentOffset_);
    lastViewport_ = viewport;
    layoutDirty_ = false;
}

void ReaderScreen::onEvent(const core::Event& ev, runtime::ScreenContext& ctx) {
    if (!ws_) return;

    if (ev.type == core::EventType::kTick) {
        // Cooperative background chapter scanning while reading.
        if (ws_->doc.isOpen() && !ws_->chapters.isComplete()) {
            ws_->chapters.scanStep(*ws_->doc.stream(), 4096u);
        }
        return;
    }

    if (ev.type == core::EventType::kDialogResult) {
        if (!ev.data.dialog.accepted) return;
        if (ev.data.dialog.requestId == kDlgMenu) {
            switch (ev.data.dialog.value) {
                case 0: {  // Chapters
                    if (ws_->doc.isOpen() && !ws_->chapters.isComplete()) {
                        ws_->chapters.scanAll(*ws_->doc.stream(), ws_->doc.encoding());
                    }
                    if (ws_->chapters.count() == 0u) {
                        ctx.commands.push(core::Command::toast("No chapters found"));
                    } else {
                        const char* titles[uikit::OptionPicker::kMaxOptions]{};
                        const uint8_t n = ws_->chapters.count() > uikit::OptionPicker::kMaxOptions
                                              ? uikit::OptionPicker::kMaxOptions
                                              : static_cast<uint8_t>(ws_->chapters.count());
                        for (uint8_t i = 0; i < n; ++i) titles[i] = ws_->chapters.entry(i).title;
                        auto* picker = ctx.overlaySlot.emplace<uikit::OptionPicker>(
                            kDlgChapters, "Chapters", titles, n, 0u);
                        ctx.compositor.setOverlay(picker);
                    }
                    break;
                }
                case 1: {  // Bookmark toggle
                    const bool added = ws_->state.toggleBookmark(currentOffset_);
                    persistProgress(ctx);
                    ctx.commands.push(core::Command::toast(added ? "Bookmarked" : "Bookmark removed"));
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
            if (idx >= 0 && static_cast<uint16_t>(idx) < ws_->chapters.count()) {
                currentOffset_ = ws_->chapters.entry(static_cast<uint16_t>(idx)).byteOffset;
                layoutDirty_ = true;
                ctx.compositor.invalidateFull(false);
            }
        }
        return;
    }

    if (ev.type != core::EventType::kAction) return;
    if (!ws_->doc.isOpen()) {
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
            if (!page_.reachedEof && page_.nextOffset > currentOffset_ && page_.nextOffset < ws_->doc.size()) {
                currentOffset_ = page_.nextOffset;
                ++currentPage_;
                layoutDirty_ = true;
                if (++unsavedTurns_ >= 5u) persistProgress(ctx);
                ctx.compositor.invalidate(ctx.compositor.contentRect());
            } else {
                ctx.commands.push(core::Command::toast("End of book"));
            }
            break;
        case core::Action::kPrev:
        case core::Action::kPagePrev:
            if (currentPage_ > 0u) {
                uint32_t prevOff = 0u;
                if (ws_->pageIndex.getPageOffset(currentPage_ - 1u, prevOff)) {
                    currentOffset_ = prevOff;
                    --currentPage_;
                    layoutDirty_ = true;
                    if (++unsavedTurns_ >= 5u) persistProgress(ctx);
                    ctx.compositor.invalidate(ctx.compositor.contentRect());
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
    if (!ws_ || !ws_->doc.isOpen()) {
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

    const gfx::FontRenderer activeFont(
        ws_->externalFont.isOpen() ? static_cast<const gfx::IFontSource*>(&ws_->externalFont)
                                   : font.primarySource(),
        font.primarySource());
    const uint8_t targetPx = cfgRef_ ? cfgRef_->fontPixelSize : 12u;
    activeFont.setTargetPixelSize(targetPx);

    const uint32_t fontId = ws_->activeFontPath[0] ? core::fnv1a32(ws_->activeFontPath) : 0u;
    const reader::LayoutConfig lc = buildLayoutConfig(viewport, *cfgRef_, fontId);
    const int16_t padX = static_cast<int16_t>((viewport.w - static_cast<int16_t>(lc.maxWidthPx)) / 2);
    const int16_t topY = showSystemBar_ ? compositor::SystemBar::kHeight + 2 : 4;

    reader::StreamWindow win(*ws_->doc.stream());
    char lineUtf8[192];
    for (uint8_t i = 0; i < page_.lineCount; ++i) {
        const int16_t ly = static_cast<int16_t>(topY + i * lc.lineStepPx);
        const core::Rect lineRect{padX, ly, static_cast<int16_t>(lc.maxWidthPx),
                                  static_cast<int16_t>(lc.lineStepPx)};
        if (!lineRect.intersects(damage)) continue;

        const auto& span = page_.lines[i];
        reader::TextDecoder dec(win, ws_->doc.encoding(), span.startOffset);
        size_t outLen = 0;
        reader::DecodedChar ch{};
        while (dec.offset() < span.startOffset + span.byteLen && dec.next(ch)) {
            if (outLen + 4u >= sizeof(lineUtf8)) break;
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
        const uint32_t pct = ws_->doc.size() > 0u
                                 ? static_cast<uint32_t>((static_cast<uint64_t>(page_.nextOffset) * 100u) /
                                                         ws_->doc.size())
                                 : 100u;
        char foot[64];
        if (!ws_->externalFont.isOpen()) {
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

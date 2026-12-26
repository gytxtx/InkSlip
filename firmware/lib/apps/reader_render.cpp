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

void ReaderScreen::syncSubList(core::Rect viewport) {
    const int16_t top = compositor::SystemBar::heightFor(viewport);
    const int16_t rowH = uikit::ListView::defaultRowHeightFor(viewport);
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
        uikit::drawHeaderBar(canvas, font, viewport, tr(lang, StrId::kReaderChaptersTitle), countTag);
        if (ws && ws->chapters.count() > 0u) {
            const gfx::IFontSource* fallback = readerFallbackSource(font);
            const gfx::FontRenderer tocFont(
                ws->externalFont.isOpen() ? static_cast<const gfx::IFontSource*>(&ws->externalFont)
                                          : fallback,
                fallback);
            char pctBuf[8]{};
            subList_.render(canvas, tocFont, damage, [&](uint16_t idx) -> uikit::ListItemView {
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
        uikit::drawHeaderBar(canvas, font, viewport, tr(lang, StrId::kReaderType), countTag);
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


void ReaderScreen::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                          core::Rect viewport, core::Rect damage) {
    const auto lang = activeLang(cfgRef_);
    using services::i18n::StrId;
    using services::i18n::tr;

    runtime::ReaderWorkspace* ws = workspace();
    if (!ws || !ws->doc.isOpen()) {
        if (viewport.intersects(damage)) {
            uikit::drawEmptyState(canvas, font, viewport, gfx::icons::kBookOpen24,
                                  tr(lang, StrId::kReaderNoBookOpen),
                                  tr(lang, StrId::kReaderNoBookHint));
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
        if (viewport.intersects(damage)) {
            uikit::drawEmptyState(canvas, font, viewport, nullptr,
                                  tr(lang, StrId::kErrorReadError),
                                  tr(lang, StrId::kErrorReadErrorHint));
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
            const gfx::IFontSource* fallback = readerFallbackSource(font);
            const gfx::FontRenderer titleFont(
                ws.externalFont.isOpen() ? static_cast<const gfx::IFontSource*>(&ws.externalFont)
                                         : fallback,
                fallback);
            titleFont.setTargetPixelSize(12);
            titleFont.drawTextEllipsis(canvas, leftX, textY, rightEdge - leftX,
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
    if (!cfgRef_) return;
    const uint8_t targetPx = cfgRef_->readingFontSizePx;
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
            if (outLen + 5u > sizeof(lineUtf8)) break;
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

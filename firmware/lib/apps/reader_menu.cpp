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
    const int16_t titleW = static_cast<int16_t>((narrow ? right : timeX - 8) - x);
    if (titleW > 0) {
        textFont.drawTextEllipsis(canvas, x, y, static_cast<uint16_t>(titleW), barTitle(), true);
    }
    const int16_t idx = chapterAt(ws->chapters, currentOffset_);
    const auto* chapter = idx >= 0 ? ws->chapters.entry(idx).title
                                   : tr(lang, idx == kChapterLimit ? StrId::kReaderLimit :
                                              idx == kScanning ? StrId::kReaderScanning : StrId::kReaderNoChapter);
    const int16_t chapW = static_cast<int16_t>((narrow ? right : pageX - 8) - x);
    if (chapW > 0) {
        textFont.drawTextEllipsis(canvas, x, y + 15, static_cast<uint16_t>(chapW), chapter, true);
    }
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


}  // namespace apps

#include "app_controller.h"

#include <cstdio>
#include <cstring>
#include "display_numerals.h"
#include "icons.h"
#include "telemetry.h"
#include "view_helpers.h"
#include "widgets.h"

namespace ui {

namespace {

bool findAdjacentChapters(const reader::ChapterScanner* chapters, uint32_t curOffset,
                          bool& hasPrev, uint32_t& prevOff,
                          bool& hasNext, uint32_t& nextOff) {
    hasPrev = false;
    hasNext = false;
    if (!chapters || chapters->count() == 0) return false;
    const uint16_t n = chapters->count();
    for (uint16_t i = 0; i < n; ++i) {
        const uint32_t off = chapters->entry(i).byteOffset;
        if (off < curOffset) {
            hasPrev = true;
            prevOff = off;
        } else if (off > curOffset && !hasNext) {
            hasNext = true;
            nextOff = off;
            break;
        }
    }
    return hasPrev || hasNext;
}

int32_t findCurrentChapterIndex(const reader::ChapterScanner* chapters, uint32_t curOffset) {
    if (!chapters || chapters->count() == 0) return -1;
    int32_t best = -1;
    const uint16_t n = chapters->count();
    for (uint16_t i = 0; i < n; ++i) {
        if (chapters->entry(i).byteOffset <= curOffset) {
            best = static_cast<int32_t>(i);
        } else {
            break;
        }
    }
    return best;
}

}  // namespace

RenderResult AppController::handleJump(input::InputEvent ev) {
    auto& cur = router_.current();

    // Stage 2: Interactive visual ±5% progress scrubber
    if (jumpScrubbing_) {
        if (ev == input::InputEvent::kMidShort) {
            jumpDraftPct_ = (jumpDraftPct_ >= 5u) ? static_cast<uint8_t>(jumpDraftPct_ - 5u) : 100u;
            renderJumpScrubber(true);
            return commit(display_sched::RefreshHint::kRegionPartial);
        }
        if (ev == input::InputEvent::kRightShort) {
            jumpDraftPct_ = (jumpDraftPct_ <= 95u) ? static_cast<uint8_t>(jumpDraftPct_ + 5u) : 0u;
            renderJumpScrubber(true);
            return commit(display_sched::RefreshHint::kRegionPartial);
        }
        if (ev == input::InputEvent::kRightLong) {
            jumpScrubbing_ = false;
            const uint32_t targetOff = readerEngine_
                                           ? static_cast<uint32_t>(
                                                 (static_cast<uint64_t>(readerEngine_->currentFileSize()) *
                                                  jumpDraftPct_) /
                                                 100u)
                                           : 0u;
            return jumpTo(targetOff);
        }
        if (ev == input::InputEvent::kMidLong) {
            jumpScrubbing_ = false;
            renderJump();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        return unchanged();
    }

    // Stage 1: Quick jump menu (Progress Slider, Prev/Next Chapter, Previous Pos, Bookmarks)
    const uint16_t count = jumpCount();
    if ((ev == input::InputEvent::kMidShort || ev == input::InputEvent::kRightShort) && count > 0) {
        cur.focusIndex = (ev == input::InputEvent::kRightShort)
                             ? static_cast<uint16_t>((cur.focusIndex + 1u) % count)
                             : static_cast<uint16_t>((cur.focusIndex + count - 1u) % count);
        renderJump();
        return commit(display_sched::RefreshHint::kRegionPartial);
    }
    if (ev == input::InputEvent::kRightLong && count > 0) {
        const uint16_t item = cur.focusIndex % count;
        if (item == 0u) {
            // Enter interactive visual progress scrubber snapped to 5% step
            const uint8_t curPct = (readerEngine_ && readerEngine_->isOpen())
                                       ? readerEngine_->progressPercent()
                                       : 0u;
            uint16_t snapped = static_cast<uint16_t>(((curPct + 2u) / 5u) * 5u);
            if (snapped > 100u) snapped = 100u;
            jumpDraftPct_ = static_cast<uint8_t>(snapped);
            jumpScrubbing_ = true;
            renderJumpScrubber();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        return jumpTo(jumpTarget(item));
    }
    if (ev == input::InputEvent::kMidLong) {
        router_.pop();
        return forceFullRedraw();
    }
    return unchanged();
}

RenderResult AppController::handleToc(input::InputEvent ev) {
    auto& cur = router_.current();
    const uint16_t total = chapters_ ? chapters_->count() : 0;
    const uint16_t pageRows = canvas_.isPortrait() ? kListPageRowsPortrait : kListPageRows;
    if ((ev == input::InputEvent::kMidShort || ev == input::InputEvent::kRightShort) && total > 0) {
        const uint16_t prev = cur.focusIndex;
        cur.focusIndex = (ev == input::InputEvent::kRightShort)
                             ? static_cast<uint16_t>((cur.focusIndex + 1u) % total)
                             : static_cast<uint16_t>((cur.focusIndex + total - 1u) % total);
        const uint16_t prevPage = prev / pageRows;
        const uint16_t nextPage = cur.focusIndex / pageRows;
        if (prevPage != nextPage || total != lastRenderedTocCount_) {
            renderTocFull();
            return commit(display_sched::RefreshHint::kRegionPartial);
        }
        renderTocRowAt(prev % pageRows, prev, false);
        renderTocRowAt(cur.focusIndex % pageRows, cur.focusIndex, true);
        return commit(display_sched::RefreshHint::kRegionPartial);
    }
    if (ev == input::InputEvent::kRightLong && total > 0 && readerEngine_) {
        return jumpTo(chapters_->entry(cur.focusIndex % total).byteOffset);
    }
    if (ev == input::InputEvent::kMidLong) {
        if (router_.pop()) {
            renderCurrentPageFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
    }
    return unchanged();
}

RenderResult AppController::jumpTo(uint32_t offset) {
    const auto from = readerEngine_->currentByteOffset();
    if (!readerEngine_->jumpToByteOffset(offset)) return notice(StrId::kOpenFailed);
    previousPosition_ = from;
    hasPreviousPosition_ = true;
    recordReaderProgress(true);
    router_.pop();
    return forceFullRedraw();
}

uint16_t AppController::jumpCount() const {
    bool hasPrev = false, hasNext = false;
    uint32_t p = 0, n = 0;
    if (readerEngine_) {
        findAdjacentChapters(chapters_, readerEngine_->currentByteOffset(), hasPrev, p, hasNext, n);
    }
    // Item 0 = Interactive Progress Slider, followed by PrevCh, NextCh, PreviousPos, Bookmarks
    return static_cast<uint16_t>(1u + (hasPrev ? 1u : 0u) + (hasNext ? 1u : 0u) +
                                 (hasPreviousPosition_ ? 1u : 0u) +
                                 (bookmarks_ ? bookmarks_->count() : 0u));
}

uint32_t AppController::jumpTarget(uint16_t item) const {
    if (item == 0u) return readerEngine_ ? readerEngine_->currentByteOffset() : 0u;
    uint16_t idx = 1u;
    bool hasPrev = false, hasNext = false;
    uint32_t prevOff = 0, nextOff = 0;
    if (readerEngine_) {
        findAdjacentChapters(chapters_, readerEngine_->currentByteOffset(), hasPrev, prevOff, hasNext, nextOff);
    }
    if (hasPrev) {
        if (item == idx) return prevOff;
        ++idx;
    }
    if (hasNext) {
        if (item == idx) return nextOff;
        ++idx;
    }
    if (hasPreviousPosition_) {
        if (item == idx) return previousPosition_;
        ++idx;
    }
    const uint16_t bmCount = bookmarks_ ? bookmarks_->count() : 0u;
    if (item < idx + bmCount) {
        return bookmarks_->offsetAt(static_cast<uint8_t>(item - idx));
    }
    return 0u;
}

void AppController::renderJumpScrubber(bool partialOnly) {
    canvas_.setPortrait(isPortraitPage(PageId::kJump));
    const int16_t cw = static_cast<int16_t>(canvas_.width());

    char pctBuf[8];
    std::snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(jumpDraftPct_));

    if (!partialOnly) {
        canvas_.clear(true);
        drawHeaderBar(canvas_, uiFont_, text(StrId::kMenuJump), pctBuf);
    } else {
        // Update only the right header percentage badge in place.
        const int16_t badgeW = 48;
        const int16_t badgeX = static_cast<int16_t>(cw - layout::kMarginX - badgeW);
        canvas_.fillRect(badgeX, 0, badgeW, static_cast<int16_t>(layout::kHeaderHeight - 1), false);
        const uint16_t rw = uiFont_.measureText(pctBuf);
        const int16_t textY = static_cast<int16_t>((layout::kHeaderHeight - 1 - uiFont_.pixelSize()) / 2);
        uiFont_.drawText(canvas_, static_cast<int16_t>(cw - layout::kMarginX - static_cast<int16_t>(rw)),
                         textY < 0 ? 0 : textY, pctBuf, true);
    }

    const uint32_t totalPages = readerTotalPages();
    uint32_t estPage = (totalPages > 0)
                           ? static_cast<uint32_t>((static_cast<uint64_t>(totalPages) * jumpDraftPct_ + 50u) / 100u)
                           : 1u;
    if (estPage < 1u) estPage = 1u;
    if (totalPages > 0 && estPage > totalPages) estPage = totalPages;

    char pageBuf[24];
    if (readerEngine_ && readerEngine_->isIndexComplete()) {
        std::snprintf(pageBuf, sizeof(pageBuf), "P.%u / %u",
                      static_cast<unsigned>(estPage), static_cast<unsigned>(totalPages));
    } else {
        std::snprintf(pageBuf, sizeof(pageBuf), "%s %u%%",
                      text(StrId::kPosition), static_cast<unsigned>(jumpDraftPct_));
    }

    const uint16_t numW = gfx::measureDisplayNumerals(pctBuf, gfx::DisplayNumeralSize::kMedium);

    if (canvas_.isPortrait()) {
        if (partialOnly) {
            canvas_.fillRect(4, 72, static_cast<int16_t>(cw - 8), 92, false);
        }
        const int16_t numX = static_cast<int16_t>((cw - static_cast<int16_t>(numW)) / 2);
        gfx::drawDisplayNumerals(canvas_, numX, 74, pctBuf, gfx::DisplayNumeralSize::kMedium, true);

        const uint16_t pw = uiFont_.measureText(pageBuf);
        uiFont_.drawText(canvas_, static_cast<int16_t>((cw - static_cast<int16_t>(pw)) / 2),
                         110, pageBuf, true);

        const int16_t bx = 12;
        const int16_t bw = static_cast<int16_t>(cw - 24);
        const int16_t by = 148;
        const int16_t bh = 14;
        drawProgressBar(canvas_, bx, by, bw, bh, jumpDraftPct_, true);
        if (!partialOnly) {
            for (int p = 0; p <= 100; p += 25) {
                const int16_t tx = static_cast<int16_t>(bx + (p * (bw - 1)) / 100);
                canvas_.drawVLine(tx, static_cast<int16_t>(by + bh + 2), 4, true);
            }

            canvas_.drawDottedHLine(8, 250, static_cast<int16_t>(cw - 16), 2, true);
            const char* hint = text(StrId::kJumpHintPort);
            const uint16_t hw = uiFont_.measureText(hint);
            const int16_t hx = (hw + 8 <= static_cast<uint16_t>(cw))
                                   ? static_cast<int16_t>((cw - static_cast<int16_t>(hw)) / 2)
                                   : 6;
            uiFont_.drawTextEllipsis(canvas_, hx, 260, static_cast<uint16_t>(cw - 12), hint, true);
        }
        return;
    }

    // Landscape 296x128 visual progress scrubber
    if (partialOnly) {
        canvas_.fillRect(16, 28, static_cast<int16_t>(cw - 32), 64, false);
    }
    const int16_t numX = static_cast<int16_t>((cw - static_cast<int16_t>(numW)) / 2);
    gfx::drawDisplayNumerals(canvas_, numX, 30, pctBuf, gfx::DisplayNumeralSize::kMedium, true);

    const uint16_t pw = uiFont_.measureText(pageBuf);
    uiFont_.drawText(canvas_, static_cast<int16_t>((cw - static_cast<int16_t>(pw)) / 2),
                     58, pageBuf, true);

    const int16_t bx = 18;
    const int16_t bw = static_cast<int16_t>(cw - 36);
    const int16_t by = 78;
    const int16_t bh = 12;
    drawProgressBar(canvas_, bx, by, bw, bh, jumpDraftPct_, true);
    if (!partialOnly) {
        for (int p = 0; p <= 100; p += 25) {
            const int16_t tx = static_cast<int16_t>(bx + (p * (bw - 1)) / 100);
            canvas_.drawVLine(tx, static_cast<int16_t>(by + bh + 1), 3, true);
        }

        canvas_.drawDottedHLine(10, 102, static_cast<int16_t>(cw - 20), 2, true);
        const char* hint = text(StrId::kJumpHintLand);
        const uint16_t hw = uiFont_.measureText(hint);
        const int16_t hx = (hw + 12 <= static_cast<uint16_t>(cw))
                               ? static_cast<int16_t>((cw - static_cast<int16_t>(hw)) / 2)
                               : 8;
        uiFont_.drawTextEllipsis(canvas_, hx, 108, static_cast<uint16_t>(cw - 16), hint, true);
    }
}

void AppController::renderJump() {
    if (jumpScrubbing_) {
        renderJumpScrubber();
        return;
    }
    canvas_.setPortrait(isPortraitPage(PageId::kJump));
    canvas_.clear(true);

    const bool portrait = canvas_.isPortrait();
    const uint16_t pageRows = portrait ? 9u : kListPageRows;
    const uint16_t total = jumpCount();
    const uint16_t focus = total ? static_cast<uint16_t>(router_.current().focusIndex % total) : 0u;
    const uint16_t curPage = focus / pageRows;
    const uint16_t totalPages = (total == 0) ? 1u : static_cast<uint16_t>((total + pageRows - 1u) / pageRows);

    char pageBuf[16];
    std::snprintf(pageBuf, sizeof(pageBuf), "%u/%u",
                  static_cast<unsigned>(curPage + 1u), static_cast<unsigned>(totalPages));
    drawHeaderBar(canvas_, uiFont_, text(StrId::kMenuJump), pageBuf);

    const uint8_t curPct = (readerEngine_ && readerEngine_->isOpen())
                               ? readerEngine_->progressPercent()
                               : 0u;
    int16_t topY = kListTopY;
    if (portrait) {
        drawProgressBar(canvas_, 6, 26, static_cast<int16_t>(canvas_.width() - 12), 8, curPct, true);
        canvas_.drawHLine(6, 40, static_cast<int16_t>(canvas_.width() - 12), true);
        topY = 46;
    }

    const uint32_t size = readerEngine_ ? readerEngine_->currentFileSize() : 0u;
    bool hasPrev = false, hasNext = false;
    uint32_t prevOff = 0, nextOff = 0;
    if (readerEngine_) {
        findAdjacentChapters(chapters_, readerEngine_->currentByteOffset(), hasPrev, prevOff, hasNext, nextOff);
    }

    const uint16_t prevChIdx = hasPrev ? 1u : 0xFFFFu;
    const uint16_t nextChIdx = hasNext ? static_cast<uint16_t>(1u + (hasPrev ? 1u : 0u)) : 0xFFFFu;
    const uint16_t prevPosIdx = hasPreviousPosition_
                                    ? static_cast<uint16_t>(1u + (hasPrev ? 1u : 0u) + (hasNext ? 1u : 0u))
                                    : 0xFFFFu;
    const uint16_t bmStart = static_cast<uint16_t>(1u + (hasPrev ? 1u : 0u) + (hasNext ? 1u : 0u) +
                                                   (hasPreviousPosition_ ? 1u : 0u));

    const uint16_t start = static_cast<uint16_t>(curPage * pageRows);
    const bool hasScroll = total > pageRows;

    for (uint16_t row = 0; row < pageRows; ++row) {
        const uint16_t i = static_cast<uint16_t>(start + row);
        if (i >= total) break;

        char label[32]{};
        char value[16]{};
        ListRowOptions opts{};
        opts.hasScrollbar = hasScroll;

        if (i == 0u) {
            std::snprintf(label, sizeof(label), "%s", text(StrId::kJumpSlider));
            std::snprintf(value, sizeof(value), "%u%%", static_cast<unsigned>(curPct));
            opts.leftIcon = icons::kJump16;
            opts.badge = true;
        } else if (i == prevChIdx) {
            std::snprintf(label, sizeof(label), "%s", text(StrId::kPrevChapter));
            const unsigned pct = size ? static_cast<unsigned>((static_cast<uint64_t>(prevOff) * 100u) / size) : 0u;
            std::snprintf(value, sizeof(value), "%u%%", pct);
            opts.leftIcon = icons::kList16;
        } else if (i == nextChIdx) {
            std::snprintf(label, sizeof(label), "%s", text(StrId::kNextChapter));
            const unsigned pct = size ? static_cast<unsigned>((static_cast<uint64_t>(nextOff) * 100u) / size) : 0u;
            std::snprintf(value, sizeof(value), "%u%%", pct);
            opts.leftIcon = icons::kList16;
        } else if (i == prevPosIdx) {
            std::snprintf(label, sizeof(label), "%s", text(StrId::kPreviousPosition));
            const unsigned pct = size ? static_cast<unsigned>((static_cast<uint64_t>(previousPosition_) * 100u) / size) : 0u;
            std::snprintf(value, sizeof(value), "%u%%", pct);
            opts.leftIcon = icons::kRotateCcw16;
        } else {
            const uint16_t bmIdx = static_cast<uint16_t>(i - bmStart);
            std::snprintf(label, sizeof(label), "%s %u", text(StrId::kBookmark), static_cast<unsigned>(bmIdx + 1u));
            const uint32_t off = (bookmarks_ && bmIdx < bookmarks_->count())
                                     ? bookmarks_->offsetAt(static_cast<uint8_t>(bmIdx))
                                     : 0u;
            const unsigned pct = size ? static_cast<unsigned>((static_cast<uint64_t>(off) * 100u) / size) : 0u;
            std::snprintf(value, sizeof(value), "%u%%", pct);
            opts.leftIcon = icons::kBookmark16;
        }

        drawListRow(canvas_, uiFont_, static_cast<int16_t>(topY + row * kListRowStep),
                    kListRowH, label, value, focus == i, opts);
    }

    drawScrollbar(canvas_, topY, static_cast<int16_t>(pageRows * kListRowStep - 2),
                  total, pageRows, curPage);
}

void AppController::renderTocFull() {
    canvas_.setPortrait(isPortraitPage(PageId::kToc));
    canvas_.clear(true);
    const uint16_t pageRows = canvas_.isPortrait() ? kListPageRowsPortrait : kListPageRows;
    const uint16_t total = chapters_ ? chapters_->count() : 0;
    lastRenderedTocCount_ = total;
    const uint16_t focus = (total > 0) ? (router_.current().focusIndex % total) : 0;
    const uint16_t curPage = focus / pageRows;
    const uint16_t totalPages = (total == 0) ? 1 : static_cast<uint16_t>((total + pageRows - 1) / pageRows);

    char pageBuf[16];
    const bool scanning = chapters_ && !chapters_->isComplete();
    std::snprintf(pageBuf, sizeof(pageBuf), "%u/%u%s",
                  static_cast<unsigned>(curPage + 1),
                  static_cast<unsigned>(totalPages),
                  scanning ? "+" : "");
    drawHeaderBar(canvas_, uiFont_, text(StrId::kTocHeader), pageBuf);

    if (total == 0) {
        uiFont_.drawTextEllipsis(canvas_, 10, 48, static_cast<uint16_t>(canvas_.width() - 20),
                                 text(StrId::kTocEmpty), true);
        return;
    }

    const uint16_t startIdx = static_cast<uint16_t>(curPage * pageRows);
    for (uint16_t row = 0; row < pageRows; ++row) {
        const uint16_t idx = static_cast<uint16_t>(startIdx + row);
        if (idx < total) {
            renderTocRowAt(row, idx, idx == focus);
        } else {
            canvas_.fillRect(layout::kMarginX, static_cast<int16_t>(kListTopY + row * kListRowStep),
                             static_cast<int16_t>(canvas_.width() - layout::kMarginX * 2), kListRowH, false);
        }
    }
    drawScrollbar(canvas_, kListTopY, static_cast<int16_t>(pageRows * kListRowStep - 2),
                  total, pageRows, curPage);
}

void AppController::renderTocRowAt(uint16_t visibleRow, uint16_t itemIndex, bool selected) {
    if (!chapters_ || itemIndex >= chapters_->count()) return;
    const uint16_t pageRows = canvas_.isPortrait() ? kListPageRowsPortrait : kListPageRows;
    const int16_t y = static_cast<int16_t>(kListTopY + visibleRow * kListRowStep);
    const int32_t activeChap = (readerEngine_ && readerEngine_->isOpen())
                                   ? findCurrentChapterIndex(chapters_, readerEngine_->currentByteOffset())
                                   : -1;
    ListRowOptions opts{};
    opts.hasScrollbar = chapters_->count() > pageRows;
    const char* marker = (static_cast<int32_t>(itemIndex) == activeChap) ? "*" : nullptr;
    drawListRow(canvas_, uiFont_, y, kListRowH, chapters_->entry(itemIndex).title, marker, selected, opts);
}

}  // namespace ui

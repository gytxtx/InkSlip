#include "app_controller.h"

#include <cstdio>
#include <cstring>
#include "telemetry.h"
#include "widgets.h"
#include "view_helpers.h"

namespace ui {

RenderResult AppController::handleJump(input::InputEvent ev) {
    auto& cur = router_.current();
    const auto count = jumpCount();
    if (ev == input::InputEvent::kMidShort || ev == input::InputEvent::kRightShort) {
        cur.focusIndex = (cur.focusIndex + (ev == input::InputEvent::kMidShort ? count - 1 : 1)) % count;
        renderJump();
        return commit(display_sched::RefreshHint::kRegionPartial);
    }
    if (ev == input::InputEvent::kRightLong) return jumpTo(jumpTarget(cur.focusIndex));
    if (ev == input::InputEvent::kMidLong) {
        router_.pop();
        return forceFullRedraw();
    }
    return unchanged();
}

RenderResult AppController::handleToc(input::InputEvent ev) {
    auto& cur = router_.current();
    const uint16_t total = chapters_ ? chapters_->count() : 0;
    if ((ev == input::InputEvent::kMidShort || ev == input::InputEvent::kRightShort) && total > 0) {
        const uint16_t prev = cur.focusIndex;
        cur.focusIndex = (ev == input::InputEvent::kRightShort)
                             ? static_cast<uint16_t>((cur.focusIndex + 1u) % total)
                             : static_cast<uint16_t>((cur.focusIndex + total - 1u) % total);
        const uint16_t prevPage = prev / kListPageRows;
        const uint16_t nextPage = cur.focusIndex / kListPageRows;
        if (prevPage != nextPage || total != lastRenderedTocCount_) {
            renderTocFull();
            return commit(display_sched::RefreshHint::kRegionPartial);
        }
        renderTocRowAt(prev % kListPageRows, prev, false);
        renderTocRowAt(cur.focusIndex % kListPageRows, cur.focusIndex, true);
        return commit(display_sched::RefreshHint::kRegionPartial);
    }
    if (ev == input::InputEvent::kRightLong && total > 0 && readerEngine_) {
        return jumpTo(chapters_->entry(cur.focusIndex).byteOffset);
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

}  // namespace

uint16_t AppController::jumpCount() const {
    bool hasPrev = false, hasNext = false;
    uint32_t p = 0, n = 0;
    if (readerEngine_) {
        findAdjacentChapters(chapters_, readerEngine_->currentByteOffset(), hasPrev, p, hasNext, n);
    }
    return static_cast<uint16_t>(21 + (hasPrev ? 1 : 0) + (hasNext ? 1 : 0) +
                                 (bookmarks_ ? bookmarks_->count() : 0) +
                                 (hasPreviousPosition_ ? 1 : 0));
}

uint32_t AppController::jumpTarget(uint16_t item) const {
    if (item < 21) return static_cast<uint64_t>(readerEngine_->currentFileSize()) * item / 20;
    uint16_t idx = 21;
    bool hasPrev = false, hasNext = false;
    uint32_t prevOff = 0, nextOff = 0;
    findAdjacentChapters(chapters_, readerEngine_->currentByteOffset(), hasPrev, prevOff, hasNext, nextOff);
    if (hasPrev) {
        if (item == idx) return prevOff;
        ++idx;
    }
    if (hasNext) {
        if (item == idx) return nextOff;
        ++idx;
    }
    const uint16_t bmCount = bookmarks_ ? bookmarks_->count() : 0;
    if (item < idx + bmCount) return bookmarks_->offsetAt(static_cast<uint8_t>(item - idx));
    idx = static_cast<uint16_t>(idx + bmCount);
    if (hasPreviousPosition_ && item == idx) return previousPosition_;
    return 0;
}

void AppController::renderJump() {
    canvas_.clear(true);
    const uint16_t total = jumpCount();
    const unsigned focus = total ? (router_.current().focusIndex % total) : 0u;
    const unsigned start = focus / kListPageRows * kListPageRows;
    char label[32], value[16];
    std::snprintf(value, sizeof(value), "%u/%u", start / kListPageRows + 1,
                  (total + kListPageRows - 1u) / kListPageRows);
    drawHeaderBar(canvas_, uiFont_, text(StrId::kMenuJump), value);
    const uint32_t size = readerEngine_->currentFileSize();
    bool hasPrev = false, hasNext = false;
    uint32_t prevOff = 0, nextOff = 0;
    findAdjacentChapters(chapters_, readerEngine_->currentByteOffset(), hasPrev, prevOff, hasNext, nextOff);
    const uint16_t bmStart = static_cast<uint16_t>(21 + (hasPrev ? 1 : 0) + (hasNext ? 1 : 0));
    const uint16_t bmCount = bookmarks_ ? bookmarks_->count() : 0;
    for (unsigned i = start; i < start + kListPageRows && i < total; ++i) {
        if (i < 21) {
            std::snprintf(label, sizeof(label), "%s", text(StrId::kPosition));
        } else if (hasPrev && i == 21) {
            std::snprintf(label, sizeof(label), "%s", text(StrId::kPrevChapter));
        } else if (hasNext && i == static_cast<unsigned>(21 + (hasPrev ? 1 : 0))) {
            std::snprintf(label, sizeof(label), "%s", text(StrId::kNextChapter));
        } else if (i < static_cast<unsigned>(bmStart + bmCount)) {
            std::snprintf(label, sizeof(label), "%s %u", text(StrId::kBookmark),
                          static_cast<unsigned>(i - bmStart + 1));
        } else {
            std::snprintf(label, sizeof(label), "%s", text(StrId::kPreviousPosition));
        }
        const unsigned pct = size ? static_cast<uint64_t>(jumpTarget(static_cast<uint16_t>(i))) * 100 / size : 0;
        std::snprintf(value, sizeof(value), "%u%%", i < 21 ? i * 5 : pct);
        drawListRow(canvas_, uiFont_, kListTopY + (i - start) * kListRowH,
                    kListRowH, label, value, focus == i);
    }
}

void AppController::renderTocFull() {
    canvas_.clear(true);
    const uint16_t total = chapters_ ? chapters_->count() : 0;
    lastRenderedTocCount_ = total;
    const uint16_t focus = (total > 0) ? (router_.current().focusIndex % total) : 0;
    const uint16_t curPage = focus / kListPageRows;
    const uint16_t totalPages = (total == 0) ? 1 : static_cast<uint16_t>((total + kListPageRows - 1) / kListPageRows);

    char pageBuf[16];
    const bool scanning = chapters_ && !chapters_->isComplete();
    std::snprintf(pageBuf, sizeof(pageBuf), "%u/%u%s",
                  static_cast<unsigned>(curPage + 1),
                  static_cast<unsigned>(totalPages),
                  scanning ? "+" : "");
    drawHeaderBar(canvas_, uiFont_, text(StrId::kTocHeader), pageBuf);

    if (total == 0) {
        uiFont_.drawText(canvas_, 12, 48, text(StrId::kTocEmpty), true);
        return;
    }

    const uint16_t startIdx = curPage * kListPageRows;
    for (uint16_t row = 0; row < kListPageRows; ++row) {
        const uint16_t idx = startIdx + row;
        if (idx < total) {
            renderTocRowAt(row, idx, idx == focus);
        } else {
            canvas_.fillRect(layout::kMarginX, static_cast<int16_t>(kListTopY + row * kListRowH),
                             gfx::Canvas::kWidth - layout::kMarginX * 2, kListRowH, false);
        }
    }
}

void AppController::renderTocRowAt(uint16_t visibleRow, uint16_t itemIndex, bool selected) {
    if (!chapters_ || itemIndex >= chapters_->count()) return;
    const int16_t y = static_cast<int16_t>(kListTopY + visibleRow * kListRowH);
    const uint8_t savedFontPx = font_.targetPixelSize();
    font_.setTargetPixelSize(0);
    drawListRow(canvas_, font_, y, kListRowH, chapters_->entry(itemIndex).title, nullptr, selected);
    font_.setTargetPixelSize(savedFontPx);
}

}  // namespace ui

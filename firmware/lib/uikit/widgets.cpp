#include "widgets.h"
#include "icons.h"
#include "qr_code.h"
#include "system_bar.h"
#include "utf8.h"

#include <cstring>

namespace uikit {

void ListView::configure(core::Rect area, uint16_t itemCount, int16_t rowHeight) {
    area_ = area;
    count_ = itemCount;
    rowHeight_ = rowHeight > 12 ? rowHeight : 12;
    const int16_t vis = area_.h / rowHeight_;
    visibleRows_ = vis > 0 ? static_cast<uint16_t>(vis) : 1u;
    if (count_ == 0u) {
        selected_ = 0;
        scrollTop_ = 0;
    } else {
        if (selected_ >= count_) selected_ = static_cast<uint16_t>(count_ - 1u);
        const uint16_t maxScroll = count_ > visibleRows_
                                       ? static_cast<uint16_t>(count_ - visibleRows_)
                                       : 0u;
        if (scrollTop_ > maxScroll) scrollTop_ = maxScroll;
        if (selected_ < scrollTop_) scrollTop_ = selected_;
        if (selected_ >= scrollTop_ + visibleRows_) {
            scrollTop_ = static_cast<uint16_t>(selected_ - visibleRows_ + 1u);
        }
    }
}

core::Rect ListView::rowRect(uint16_t itemIndex) const {
    if (itemIndex < scrollTop_ || itemIndex >= scrollTop_ + visibleRows_) return {};
    const uint16_t row = static_cast<uint16_t>(itemIndex - scrollTop_);
    return {area_.x, static_cast<int16_t>(area_.y + row * rowHeight_), rowWidth(), rowHeight_};
}

int16_t ListView::rowWidth() const {
    // Reserve a 3px scrollbar + 4px inner gap + right margin so the thumb's right edge aligns
    // with SystemBar icons, list right values, and dividers on the same vertical margin line.
    const int16_t reserve = showScrollbar() ? static_cast<int16_t>(7 + marginX()) : 0;
    return static_cast<int16_t>(area_.w > reserve ? area_.w - reserve : area_.w);
}

int16_t ListView::marginX() const {
    return compositor::SystemBar::marginXFor(area_);
}

FocusDelta ListView::setSelected(uint16_t index) {
    FocusDelta res{};
    if (count_ == 0u) return res;
    if (index >= count_) index = static_cast<uint16_t>(count_ - 1u);
    if (index == selected_) return res;

    const uint16_t oldSel = selected_;
    const uint16_t oldTop = scrollTop_;
    selected_ = index;

    if (selected_ < scrollTop_) {
        scrollTop_ = selected_;
    } else if (selected_ >= scrollTop_ + visibleRows_) {
        scrollTop_ = static_cast<uint16_t>(selected_ - visibleRows_ + 1u);
    }

    res.changed = true;
    res.scrolled = (scrollTop_ != oldTop);
    if (res.scrolled) {
        res.damage = area_;
    } else {
        // Focus-only move: damage ONLY the old row and the new row (ADR-0008).
        res.damage = rowRect(oldSel).unite(rowRect(selected_));
    }
    return res;
}

FocusDelta ListView::moveFocus(int16_t delta, bool wrap) {
    if (count_ == 0u || delta == 0) return {};
    int32_t next = static_cast<int32_t>(selected_) + delta;
    if (wrap) {
        const int32_t c = static_cast<int32_t>(count_);
        next = ((next % c) + c) % c;
    } else {
        if (next < 0) next = 0;
        if (next >= count_) next = count_ - 1;
    }
    return setSelected(static_cast<uint16_t>(next));
}

void ListView::drawRow(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect rr,
                       const ListItemView& item, bool focused, bool drawDivider) const {
    canvas.fillRect(rr, focused);
    const bool ink = !focused;
    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);

    const int16_t padX = marginX();
    int16_t x = static_cast<int16_t>(rr.x + padX);
    const int16_t textY = static_cast<int16_t>(rr.y + (rr.h - 12) / 2);

    if (item.icon16Pgm) {
        const int16_t iconY = static_cast<int16_t>(rr.y + (rr.h - 16) / 2);
        canvas.drawBitmap1BppProgmem(x, iconY, item.icon16Pgm, 16, 16, ink);
        x = static_cast<int16_t>(x + 20);
    }

    // When the scrollbar is visible, rr is already narrowed so its right edge sits 4px left of
    // the track; align right values, chevron, and divider flush with that row edge (one vertical line).
    int16_t rightLimit = showScrollbar() ? static_cast<int16_t>(rr.right())
                                         : static_cast<int16_t>(rr.right() - padX);
    if (item.chevron) {
        const int16_t cy = static_cast<int16_t>(rr.y + (rr.h - 16) / 2);
        canvas.drawBitmap1BppProgmem(static_cast<int16_t>(rightLimit - 16), cy,
                                     gfx::icons::kChevronRight16, 16, 16, ink);
        rightLimit = static_cast<int16_t>(rightLimit - 20);
    }

    if (item.secondary && item.secondary[0]) {
        const uint16_t sw = font.measureText(item.secondary);
        if (item.badge) {
            const int16_t bw = static_cast<int16_t>(sw + 8);
            const int16_t bh = 14;
            const int16_t bx = static_cast<int16_t>(rightLimit - bw);
            const int16_t by = static_cast<int16_t>(rr.y + (rr.h - bh) / 2);
            if (bx > x + 16) {
                canvas.fillRect(bx, by, bw, bh, !focused);
                font.drawText(canvas, static_cast<int16_t>(bx + 4),
                              static_cast<int16_t>(by + (bh - 12) / 2), item.secondary, focused);
                rightLimit = static_cast<int16_t>(bx - 5);
            }
        } else {
            const int16_t sx = static_cast<int16_t>(rightLimit - static_cast<int16_t>(sw));
            if (sx > x + 16) {
                font.drawText(canvas, sx, textY, item.secondary, ink);
                rightLimit = static_cast<int16_t>(sx - 6);
            }
        }
    }

    if (item.primary && item.primary[0] && rightLimit > x) {
        const uint16_t maxW = static_cast<uint16_t>(rightLimit - x);
        if (item.preserveExtension) {
            font.drawTextEllipsisKeepExt(canvas, x, textY, maxW, item.primary, ink);
        } else {
            font.drawTextEllipsis(canvas, x, textY, maxW, item.primary, ink);
        }
    }

    const int16_t divRight = showScrollbar() ? static_cast<int16_t>(rr.right())
                                             : static_cast<int16_t>(rr.right() - padX);
    if (drawDivider && divRight > rr.x + padX) {
        canvas.drawDottedHLine(static_cast<int16_t>(rr.x + padX),
                               static_cast<int16_t>(rr.bottom() - 1),
                               static_cast<int16_t>(divRight - (rr.x + padX)), 3, true);
    }
    font.setTargetPixelSize(prevPx);
}

void ListView::drawScrollbar(gfx::Canvas& canvas, core::Rect track) const {
    uikit::drawScrollbar(canvas, track, count_, visibleRows_, scrollTop_, 10);
}

void drawScrollbar(gfx::Canvas& canvas, core::Rect track, uint16_t total, uint16_t visible,
                   uint16_t scrollTop, int16_t minThumbH) {
    if (track.empty() || total <= visible || track.h < 10) return;
    canvas.fillRect(track, false);
    const int16_t lineX = static_cast<int16_t>(track.x + track.w / 2);
    canvas.drawDottedVLine(lineX, track.y, track.h, 2, true);

    const int16_t thumbH = static_cast<int16_t>(
        (static_cast<uint32_t>(track.h) * visible) / total);
    const int16_t clampedH = thumbH < minThumbH ? minThumbH : (thumbH > track.h ? track.h : thumbH);
    const uint16_t maxScroll = static_cast<uint16_t>(total - visible);
    const int16_t travel = static_cast<int16_t>(track.h - clampedH);
    const int16_t thumbY = static_cast<int16_t>(
        track.y + (maxScroll > 0u ? (static_cast<uint32_t>(travel) * scrollTop) / maxScroll : 0u));
    canvas.fillRect(static_cast<int16_t>(lineX - 1), thumbY, 3, clampedH, true);
}

void TileGrid::configure(core::Rect area, uint16_t itemCount, int16_t minTileW, int16_t minTileH) {
    area_ = area;
    count_ = itemCount;
    if (selected_ >= count_) selected_ = count_ > 0u ? static_cast<uint16_t>(count_ - 1u) : 0u;
    if (area_.empty() || count_ == 0u) {
        cols_ = 1;
        rows_ = 1;
        return;
    }

    int16_t maxCols = static_cast<int16_t>((area_.w + gap_) / (minTileW + gap_));
    if (maxCols < 1) maxCols = 1;
    if (static_cast<uint16_t>(maxCols) > count_) maxCols = static_cast<int16_t>(count_);

    int16_t maxRows = static_cast<int16_t>((area_.h + gap_) / (minTileH + gap_));
    if (maxRows < 1) maxRows = 1;
    if (static_cast<uint16_t>(maxRows) > count_) maxRows = static_cast<int16_t>(count_);

    // Choose the (cols, rows) layout that fits within bounds and yields the most balanced tile aspect ratio.
    uint16_t chosenCols = static_cast<uint16_t>(maxCols);
    uint16_t chosenRows = static_cast<uint16_t>((count_ + chosenCols - 1u) / chosenCols);
    int32_t bestScore = 0x7FFFFFFF;
    for (uint16_t r = 1u; r <= static_cast<uint16_t>(maxRows); ++r) {
        const uint16_t c = static_cast<uint16_t>((count_ + r - 1u) / r);
        if (c > static_cast<uint16_t>(maxCols)) continue;
        const int32_t tw = (area_.w - gap_ * static_cast<int32_t>(c - 1u)) / static_cast<int32_t>(c);
        const int32_t th = (area_.h - gap_ * static_cast<int32_t>(r - 1u)) / static_cast<int32_t>(r);
        if (tw <= 0 || th <= 0) continue;
        // Prefer aspect ratio near 1.15 (tw*100 / th ~ 115), lightly penalizing trailing empty slots.
        const int32_t ratio = (tw * 100) / th;
        const int32_t aspectDiff = ratio >= 115 ? (ratio - 115) : (115 - ratio);
        const int32_t emptySlots = static_cast<int32_t>(c * r - count_);
        const int32_t score = aspectDiff + emptySlots * 15;
        if (score < bestScore) {
            bestScore = score;
            chosenCols = c;
            chosenRows = r;
        }
    }

    cols_ = chosenCols > 0u ? chosenCols : 1u;
    rows_ = chosenRows > 0u ? chosenRows : 1u;
    tileW_ = static_cast<int16_t>((area_.w - gap_ * static_cast<int16_t>(cols_ - 1u)) /
                                  static_cast<int16_t>(cols_));
    tileH_ = static_cast<int16_t>((area_.h - gap_ * static_cast<int16_t>(rows_ - 1u)) /
                                  static_cast<int16_t>(rows_));
}

core::Rect TileGrid::tileRect(uint16_t index) const {
    if (index >= count_ || cols_ == 0u || rows_ == 0u) return {};
    const uint16_t r = static_cast<uint16_t>(index / cols_);
    const uint16_t c = static_cast<uint16_t>(index % cols_);
    // Distribute remainder pixels evenly so outer edges align pixel-perfectly with area_.
    const int32_t spanW = static_cast<int32_t>(area_.w) + gap_;
    const int32_t spanH = static_cast<int32_t>(area_.h) + gap_;
    // Center an incomplete trailing row instead of leaving a ragged empty slot on the right.
    const uint16_t rowStart = static_cast<uint16_t>(r * cols_);
    const uint16_t rowItems = static_cast<uint16_t>(count_ - rowStart);
    const uint16_t rowCount = rowItems < cols_ ? rowItems : static_cast<uint16_t>(cols_);
    const int32_t rowOffsetX = rowCount < cols_
                                   ? ((static_cast<int32_t>(cols_ - rowCount) * spanW) / (2 * cols_))
                                   : 0;
    const int16_t x0 = static_cast<int16_t>(area_.x + rowOffsetX + (static_cast<int32_t>(c) * spanW) / cols_);
    const int16_t x1 = static_cast<int16_t>(area_.x + rowOffsetX + (static_cast<int32_t>(c + 1u) * spanW) / cols_ - gap_);
    const int16_t y0 = static_cast<int16_t>(area_.y + (static_cast<int32_t>(r) * spanH) / rows_);
    const int16_t y1 = static_cast<int16_t>(area_.y + (static_cast<int32_t>(r + 1u) * spanH) / rows_ - gap_);
    return {
        x0,
        y0,
        static_cast<int16_t>(x1 > x0 ? x1 - x0 : 1),
        static_cast<int16_t>(y1 > y0 ? y1 - y0 : 1),
    };
}

FocusDelta TileGrid::moveFocus(int16_t delta) {
    FocusDelta res{};
    if (count_ == 0u || delta == 0) return res;
    const uint16_t oldSel = selected_;
    const int32_t c = static_cast<int32_t>(count_);
    selected_ = static_cast<uint16_t>((((static_cast<int32_t>(selected_) + delta) % c) + c) % c);
    if (selected_ == oldSel) return res;
    res.changed = true;
    res.damage = tileRect(oldSel).unite(tileRect(selected_));
    return res;
}

void drawModeTile(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect r,
                  const uint8_t* iconPgm, uint8_t iconSize, const char* label, bool selected) {
    if (r.empty()) return;
    canvas.fillRect(r, selected);
    if (!selected) {
        canvas.drawRect(r, true);
    }
    const bool ink = !selected;
    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);

    if (iconPgm && r.h >= static_cast<int16_t>(iconSize + 14)) {
        const int16_t gap = (r.h >= static_cast<int16_t>(iconSize + 24)) ? 6 : 3;
        const int16_t blockH = static_cast<int16_t>(iconSize + gap + 12);
        const int16_t ix = static_cast<int16_t>(r.x + (r.w - static_cast<int16_t>(iconSize)) / 2);
        const int16_t iy = static_cast<int16_t>(r.y + (r.h - blockH) / 2);
        canvas.drawBitmap1BppProgmem(ix, iy, iconPgm, iconSize, iconSize, ink);
        if (label && label[0]) {
            font.drawTextCentered(canvas, static_cast<int16_t>(r.x + 2),
                                  static_cast<int16_t>(iy + static_cast<int16_t>(iconSize) + gap),
                                  static_cast<uint16_t>(r.w > 4 ? r.w - 4 : r.w),
                                  label, ink);
        }
    } else if (label && label[0]) {
        font.drawTextCentered(canvas, static_cast<int16_t>(r.x + 2),
                              static_cast<int16_t>(r.y + (r.h - 12) / 2),
                              static_cast<uint16_t>(r.w > 4 ? r.w - 4 : r.w),
                              label, ink);
    }
    font.setTargetPixelSize(prevPx);
}

uint16_t drawDegreeC(gfx::Canvas& canvas, const gfx::FontRenderer& font, int16_t x, int16_t y,
                     bool black) {
    // U+00B0 is bundled in Emergency Font (UI_EXTRA_CHARS); 'C' pairs naturally with 'F' later.
    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    const uint16_t cw = font.drawText(canvas, x, y, kUnitCelsius, black);
    font.setTargetPixelSize(prevPx);
    return cw;
}

void TileGrid::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                      const TileItem* items, uint16_t count, core::Rect damage) const {
    if (!items || count == 0u || !area_.intersects(damage)) return;
    const uint16_t limit = count < count_ ? count : count_;
    for (uint16_t i = 0; i < limit; ++i) {
        const core::Rect r = tileRect(i);
        if (!r.intersects(damage)) continue;
        drawModeTile(canvas, font, r, items[i].icon24Pgm, 24u, items[i].label, i == selected_);
    }
}

void drawProgressBar(gfx::Canvas& canvas, core::Rect rect, uint32_t current, uint32_t total,
                     bool black) {
    if (rect.w < 4 || rect.h < 4) return;
    canvas.fillRect(rect, !black);
    canvas.drawRect(rect, black);
    const core::Rect inner = rect.inset(1);
    if (inner.empty()) return;
    if (total > 0u && current > 0u) {
        const uint32_t clamped = current > total ? total : current;
        const int16_t fillW = static_cast<int16_t>((static_cast<uint64_t>(inner.w) * clamped) / total);
        if (fillW > 0) {
            canvas.fillRect(inner.x, inner.y, fillW, inner.h, black);
        }
    }
}

void drawQrCard(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect area,
                const char* payload, const char* caption, bool invertForDarkMode) {
    if (area.empty() || !payload || !payload[0]) return;
    gfx::QrCode qr;
    if (!qr.encode(payload) || !qr.valid()) return;

    const int16_t captionH = (caption && caption[0]) ? 16 : 0;
    const int16_t availW = static_cast<int16_t>(area.w - 4);
    const int16_t availH = static_cast<int16_t>(area.h - captionH - 4);
    const int16_t minDim = availW < availH ? availW : availH;
    const int16_t quietModules = 2;
    const int16_t totalModules = static_cast<int16_t>(qr.size() + 2 * quietModules);
    if (minDim < totalModules) return;

    const int16_t scale = static_cast<int16_t>(minDim / totalModules);
    const int16_t qrPx = static_cast<int16_t>(qr.size() * scale);
    const int16_t boxPx = static_cast<int16_t>(totalModules * scale);
    const int16_t bx = static_cast<int16_t>(area.x + (area.w - boxPx) / 2);
    const int16_t by = static_cast<int16_t>(area.y + (area.h - captionH - boxPx) / 2);

    canvas.fillRect(bx, by, boxPx, boxPx, false);
    const int16_t qx = static_cast<int16_t>(bx + quietModules * scale);
    const int16_t qy = static_cast<int16_t>(by + quietModules * scale);
    for (uint8_t my = 0; my < qr.size(); ++my) {
        for (uint8_t mx = 0; mx < qr.size(); ++mx) {
            if (qr.module(mx, my)) {
                canvas.fillRect(static_cast<int16_t>(qx + mx * scale),
                                static_cast<int16_t>(qy + my * scale), scale, scale, true);
            }
        }
    }
    if (invertForDarkMode) {
        canvas.invertRect(bx, by, boxPx, boxPx);
    }
    (void)qrPx;

    if (caption && caption[0]) {
        const uint8_t prevPx = font.pixelSize();
        font.setTargetPixelSize(12);
        font.drawTextCentered(canvas, area.x, static_cast<int16_t>(by + boxPx + 2),
                              static_cast<uint16_t>(area.w), caption, true);
        font.setTargetPixelSize(prevPx);
    }
}

void drawHeaderBar(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect viewport,
                   const char* title, const char* rightText,
                   const compositor::BatteryIndicator* battery) {
    if (viewport.empty()) return;
    const int16_t h = compositor::SystemBar::heightFor(viewport);
    canvas.fillRect(viewport.x, viewport.y, viewport.w, h, false);
    const int16_t marginX = compositor::SystemBar::marginXFor(viewport);
    const int16_t textY = static_cast<int16_t>(viewport.y + (h - 2 - 12) / 2);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    int16_t rightEdge = static_cast<int16_t>(viewport.right() - marginX);
    if (battery) {
        rightEdge = battery->draw(canvas, font, static_cast<int16_t>(viewport.x + marginX + 24),
                                  rightEdge, textY);
    }
    if (rightText && rightText[0]) {
        const uint16_t rw = font.measureText(rightText);
        const int16_t rx = static_cast<int16_t>(rightEdge - static_cast<int16_t>(rw));
        if (rx > viewport.x + marginX + 24) {
            font.drawText(canvas, rx, textY, rightText, true);
            rightEdge = static_cast<int16_t>(rx - 6);
        }
    }
    if (title && title[0] && rightEdge > viewport.x + marginX + 12) {
        font.drawTextEllipsis(canvas, static_cast<int16_t>(viewport.x + marginX), textY,
                              static_cast<uint16_t>(rightEdge - (viewport.x + marginX)), title, true);
    }
    if (viewport.w > marginX * 2) {
        canvas.drawHLine(static_cast<int16_t>(viewport.x + marginX),
                         static_cast<int16_t>(viewport.y + h - 2),
                         static_cast<int16_t>(viewport.w - marginX * 2), true);
    }
    font.setTargetPixelSize(prevPx);
}

void drawEmptyState(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect area,
                    const uint8_t* icon24Pgm, const char* title, const char* subtitle) {
    if (area.empty()) return;
    const bool hasIcon = (icon24Pgm != nullptr);
    const bool hasTitle = (title && title[0]);
    const bool hasSub = (subtitle && subtitle[0]);
    if (!hasIcon && !hasTitle && !hasSub) return;

    int16_t blockH = 0;
    if (hasIcon) blockH = static_cast<int16_t>(blockH + 24);
    if (hasTitle) blockH = static_cast<int16_t>(blockH + (hasIcon ? 6 : 0) + 12);
    if (hasSub) blockH = static_cast<int16_t>(blockH + ((hasIcon || hasTitle) ? 4 : 0) + 12);

    const int16_t marginX = compositor::SystemBar::marginXFor(area);
    const int16_t textX = static_cast<int16_t>(area.x + marginX);
    const uint16_t textW = static_cast<uint16_t>(area.w > marginX * 2 ? area.w - marginX * 2 : area.w);
    int16_t cy = static_cast<int16_t>(area.y + (area.h - blockH) / 2);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    if (hasIcon) {
        canvas.drawBitmap1BppProgmem(static_cast<int16_t>(area.x + (area.w - 24) / 2),
                                     cy, icon24Pgm, 24, 24, true);
        cy = static_cast<int16_t>(cy + 30);
    }
    if (hasTitle) {
        font.drawTextCentered(canvas, textX, cy, textW, title, true);
        cy = static_cast<int16_t>(cy + 16);
    }
    if (hasSub) {
        font.drawTextCentered(canvas, textX, cy, textW, subtitle, true);
    }
    font.setTargetPixelSize(prevPx);
}

uint16_t drawTextBlock(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect area,
                       const char* utf8, bool black, uint16_t maxLines) {
    if (area.empty() || !utf8 || !utf8[0] || maxLines == 0u) return 0u;
    const uint8_t lineH = font.lineHeight();
    const size_t totalLen = std::strlen(utf8);
    size_t pos = 0;
    int16_t cy = area.y;
    uint16_t drawn = 0;

    while (pos < totalLen && drawn < maxLines && cy + font.pixelSize() <= area.bottom()) {
        if (utf8[pos] == '\n') {
            ++pos;
            cy = static_cast<int16_t>(cy + lineH);
            ++drawn;
            continue;
        }
        size_t lineStart = pos;
        uint16_t lineW = 0;
        while (pos < totalLen && utf8[pos] != '\n') {
            const auto r = gfx::decodeUtf8(utf8 + pos, totalLen - pos);
            if (r.bytesConsumed == 0u) break;
            const uint16_t cw = font.measureText(utf8 + pos, r.bytesConsumed);
            if (lineW > 0u && lineW + cw > static_cast<uint16_t>(area.w)) {
                break;
            }
            lineW = static_cast<uint16_t>(lineW + cw);
            pos += r.bytesConsumed;
        }
        if (pos > lineStart) {
            font.drawText(canvas, area.x, cy, utf8 + lineStart, pos - lineStart, black);
        }
        if (pos < totalLen && utf8[pos] == '\n') ++pos;
        cy = static_cast<int16_t>(cy + lineH);
        ++drawn;
    }
    return drawn;
}

}  // namespace uikit

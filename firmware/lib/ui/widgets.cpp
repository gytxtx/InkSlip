#include "widgets.h"

#include <cstdio>

namespace ui {

void drawHeaderBar(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                   const char* title, const char* rightText) {
    canvas.fillRect(0, 0, gfx::Canvas::kWidth, layout::kHeaderHeight, false);
    // Center vertically inside the (kHeaderHeight - 1) area above the 1px divider
    const int16_t contentH = static_cast<int16_t>(layout::kHeaderHeight - 1);
    const int16_t rawY = static_cast<int16_t>((contentH - font.pixelSize()) / 2);
    const int16_t textY = (rawY < 0) ? 0 : rawY;

    uint16_t rightW = 0;
    if (rightText && rightText[0] != '\0') {
        rightW = font.measureText(rightText);
        const int16_t rx = static_cast<int16_t>(gfx::Canvas::kWidth - layout::kMarginX - rightW);
        font.drawText(canvas, rx, textY, rightText, true);
    }

    const uint16_t maxTitleW = static_cast<uint16_t>(
        gfx::Canvas::kWidth - layout::kMarginX * 2 - (rightW > 0 ? (rightW + 8) : 0));
    if (title) {
        font.drawTextEllipsis(canvas, layout::kMarginX, textY, maxTitleW, title, true);
    }

    canvas.drawHLine(layout::kMarginX, layout::kHeaderHeight - 1,
                     gfx::Canvas::kWidth - layout::kMarginX * 2, true);
}

void drawBatteryIcon(gfx::Canvas& canvas, int16_t x, int16_t y, uint8_t percent,
                     bool black) {
    if (percent > 100) percent = 100;
    // Outer body 16x9 + 2x3 positive nub (odd height aligns cleanly with 8px glyph cap-height)
    canvas.drawRect(x, y, 16, 9, black);
    canvas.fillRect(static_cast<int16_t>(x + 16), static_cast<int16_t>(y + 3), 2, 3, black);
    const int16_t innerMaxW = 12;
    const int16_t fillW = static_cast<int16_t>((static_cast<uint16_t>(percent) * innerMaxW + 50) / 100);
    if (fillW > 0) {
        canvas.fillRect(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 2), fillW, 5, black);
    }
}

void drawProgressBar(gfx::Canvas& canvas, int16_t x, int16_t y, int16_t w, int16_t h,
                     uint8_t percent, bool black) {
    if (w <= 2 || h <= 2) return;
    if (percent > 100) percent = 100;
    canvas.drawRect(x, y, w, h, black);
    const int16_t innerW = static_cast<int16_t>(w - 2);
    const int16_t fillW = static_cast<int16_t>((static_cast<uint32_t>(percent) * innerW) / 100u);
    if (fillW > 0) {
        canvas.fillRect(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1),
                        fillW, static_cast<int16_t>(h - 2), black);
    }
}

void drawListRow(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                 int16_t y, int16_t h, const char* leftText,
                 const char* rightText, bool selected,
                 const gfx::FontRenderer* rightFont) {
    const int16_t rowX = layout::kMarginX;
    const int16_t rowW = gfx::Canvas::kWidth - layout::kMarginX * 2;
    canvas.fillRect(rowX, y, rowW, h, selected);

    const bool fgBlack = !selected;
    const int16_t textY = static_cast<int16_t>(y + (h - font.pixelSize()) / 2);

    uint16_t rightW = 0;
    if (rightText && rightText[0] != '\0') {
        const gfx::FontRenderer& rf = rightFont ? *rightFont : font;
        const int16_t rightTextY = static_cast<int16_t>(y + (h - rf.pixelSize()) / 2);
        rightW = rf.measureText(rightText);
        const int16_t rx = static_cast<int16_t>(rowX + rowW - 4 - rightW);
        rf.drawText(canvas, rx, rightTextY, rightText, fgBlack);
    }

    const uint16_t maxLeftW = static_cast<uint16_t>(
        rowW - 8 - (rightW > 0 ? (rightW + 8) : 0));
    if (leftText) {
        font.drawTextEllipsis(canvas, static_cast<int16_t>(rowX + 4), textY,
                              maxLeftW, leftText, fgBlack);
    }
}

void drawModeTile(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                  int16_t x, int16_t y, int16_t w, int16_t h,
                  const uint8_t* icon, uint8_t iconSize, const char* label, bool selected) {
    canvas.fillRect(x, y, w, h, selected);
    if (!selected) {
        canvas.drawRect(x, y, w, h, true);
    }
    const bool fgBlack = !selected;
    const bool compact = (h <= 48);
    if (icon) {
        const int16_t ix = static_cast<int16_t>(x + (w - iconSize) / 2);
        const int16_t iy = static_cast<int16_t>(y + (compact ? 3 : 11));
        canvas.drawBitmap1Bpp(ix, iy, icon, iconSize, iconSize, fgBlack);
    }
    if (label && w > 4) {
        const uint16_t maxW = static_cast<uint16_t>(w - 4);
        const uint16_t tw = font.measureText(label);
        const int16_t ty = static_cast<int16_t>(y + (compact ? 25 : 43));
        if (tw <= maxW) {
            const int16_t tx = static_cast<int16_t>(x + (w - static_cast<int16_t>(tw)) / 2);
            font.drawText(canvas, tx, ty, label, fgBlack);
        } else {
            font.drawTextEllipsis(canvas, static_cast<int16_t>(x + 2), ty, maxW, label, fgBlack);
        }
    }
}

void drawReaderStatusBar(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                         const char* chapter, uint8_t progressPct,
                         const char* timeText, uint8_t batteryPct) {
    if (canvas.isPortrait()) {
        const int16_t cw = static_cast<int16_t>(canvas.width());
        const int16_t ch = static_cast<int16_t>(canvas.height());
        const int16_t margin = 6;
        const int16_t y = static_cast<int16_t>(ch - 16);
        canvas.fillRect(0, y, cw, 16, false);
        canvas.drawHLine(margin, y, static_cast<int16_t>(cw - margin * 2), true);

        const int16_t textY = static_cast<int16_t>(y + 2);
        const int16_t batX = static_cast<int16_t>(cw - margin - 18);
        drawBatteryIcon(canvas, batX, static_cast<int16_t>(y + 3), batteryPct, true);

        int16_t rightEdge = static_cast<int16_t>(batX - 4);
        if (timeText && timeText[0] != '\0') {
            const uint16_t tw = font.measureText(timeText);
            const int16_t tx = static_cast<int16_t>(rightEdge - static_cast<int16_t>(tw));
            font.drawText(canvas, tx, textY, timeText, true);
            rightEdge = static_cast<int16_t>(tx - 4);
        }

        char pctBuf[8];
        std::snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(progressPct));
        const uint16_t pw = font.drawText(canvas, margin, textY, pctBuf, true);
        const int16_t chapX = static_cast<int16_t>(margin + static_cast<int16_t>(pw) + 4);
        const int16_t maxChapW = static_cast<int16_t>(rightEdge - chapX);
        if (chapter && maxChapW > 12) {
            font.drawTextEllipsis(canvas, chapX, textY, static_cast<uint16_t>(maxChapW), chapter, true);
        }
        return;
    }

    const int16_t y = layout::kStatusBarY;
    canvas.fillRect(0, y, gfx::Canvas::kWidth, gfx::Canvas::kHeight - y, false);
    canvas.drawHLine(layout::kReaderMarginX, y,
                     gfx::Canvas::kWidth - layout::kReaderMarginX * 2, true);

    // Content area below 1px divider: y+1..127 (15px tall, visual center at y+8 = 120).
    // 12px BuiltinAsciiFont draws 8px glyphs at [textY+2 .. textY+9].
    // Align text (y+4..y+11), battery 9px (y+3..y+11), and progress bar 6px (y+5..y+10) on center y+7.5.
    const int16_t textY = static_cast<int16_t>(y + 2);
    // Right side: Battery icon + Time + Progress%
    const int16_t batX = static_cast<int16_t>(gfx::Canvas::kWidth - layout::kReaderMarginX - 18);
    drawBatteryIcon(canvas, batX, static_cast<int16_t>(y + 3), batteryPct, true);

    int16_t rightEdge = static_cast<int16_t>(batX - 6);
    if (timeText && timeText[0] != '\0') {
        const uint16_t timeSlotW = font.measureText("00:00");
        const uint16_t tw = font.measureText(timeText);
        const uint16_t slotW = (tw > timeSlotW) ? tw : timeSlotW;
        const int16_t tx = static_cast<int16_t>(rightEdge - static_cast<int16_t>(tw));
        font.drawText(canvas, tx, textY, timeText, true);
        rightEdge = static_cast<int16_t>(rightEdge - static_cast<int16_t>(slotW) - 6);
    }

    // Reserve fixed slot width for "100%" (left-aligned next to progress bar) so the bar never shifts.
    char pctBuf[8];
    std::snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(progressPct));
    const uint16_t pctSlotW = font.measureText("100%");
    const int16_t px = static_cast<int16_t>(rightEdge - static_cast<int16_t>(pctSlotW));
    font.drawText(canvas, px, textY, pctBuf, true);
    rightEdge = px;

    // Compact progress bar at a fixed X position to the left of the percentage slot.
    const int16_t barW = 36;
    const int16_t barX = static_cast<int16_t>(rightEdge - barW - 4);
    drawProgressBar(canvas, barX, static_cast<int16_t>(y + 5), barW, 6, progressPct, true);

    // Left side: Chapter name truncated with ellipsis
    const int16_t maxChapW = static_cast<int16_t>(barX - layout::kReaderMarginX - 6);
    if (chapter && maxChapW > 12) {
        font.drawTextEllipsis(canvas, layout::kReaderMarginX, textY,
                              static_cast<uint16_t>(maxChapW), chapter, true);
    }
}

void drawConfirmDialog(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                       const char* title, const char* message,
                       const char* cancelLabel, const char* okLabel,
                       bool okSelected) {
    const int16_t w = 220;
    const int16_t h = 84;
    const int16_t x = static_cast<int16_t>((gfx::Canvas::kWidth - w) / 2);
    const int16_t y = static_cast<int16_t>((gfx::Canvas::kHeight - h) / 2);

    // Crisp double-border square frame on white background
    canvas.fillRect(x, y, w, h, false);
    canvas.drawRect(x, y, w, h, true);
    canvas.drawRect(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 2),
                    static_cast<int16_t>(w - 4), static_cast<int16_t>(h - 4), true);

    if (title) {
        font.drawTextEllipsis(canvas, static_cast<int16_t>(x + 10),
                              static_cast<int16_t>(y + 8), static_cast<uint16_t>(w - 20), title, true);
    }
    canvas.drawHLine(static_cast<int16_t>(x + 6), static_cast<int16_t>(y + 24),
                     static_cast<int16_t>(w - 12), true);
    if (message) {
        font.drawTextEllipsis(canvas, static_cast<int16_t>(x + 10),
                              static_cast<int16_t>(y + 32), static_cast<uint16_t>(w - 20), message, true);
    }

    const int16_t btnY = static_cast<int16_t>(y + h - 24);
    const int16_t btnW = 86;
    const int16_t btnH = 18;
    const int16_t cancelX = static_cast<int16_t>(x + 16);
    const int16_t okX = static_cast<int16_t>(x + w - 16 - btnW);

    // Cancel button
    canvas.fillRect(cancelX, btnY, btnW, btnH, !okSelected);
    canvas.drawRect(cancelX, btnY, btnW, btnH, true);
    if (cancelLabel) {
        const uint16_t cw = font.measureText(cancelLabel);
        font.drawText(canvas, static_cast<int16_t>(cancelX + (btnW - static_cast<int16_t>(cw)) / 2),
                      static_cast<int16_t>(btnY + (btnH - font.pixelSize()) / 2),
                      cancelLabel, okSelected);
    }

    // OK button
    canvas.fillRect(okX, btnY, btnW, btnH, okSelected);
    canvas.drawRect(okX, btnY, btnW, btnH, true);
    if (okLabel) {
        const uint16_t ow = font.measureText(okLabel);
        font.drawText(canvas, static_cast<int16_t>(okX + (btnW - static_cast<int16_t>(ow)) / 2),
                      static_cast<int16_t>(btnY + (btnH - font.pixelSize()) / 2),
                      okLabel, !okSelected);
    }
}

namespace {

void drawBigDigit(gfx::Canvas& canvas, int16_t x, int16_t y, int16_t w, int16_t h,
                  int16_t t, char ch) {
    // bit0=top, bit1=topR, bit2=botR, bit3=bot, bit4=botL, bit5=topL, bit6=mid
    static constexpr uint8_t kSegMap[10] = {
        0x3Fu,  // 0
        0x06u,  // 1
        0x5Bu,  // 2
        0x4Fu,  // 3
        0x66u,  // 4
        0x6Du,  // 5
        0x7Du,  // 6
        0x07u,  // 7
        0x7Fu,  // 8
        0x6Fu,  // 9
    };
    uint8_t mask = 0;
    if (ch >= '0' && ch <= '9') {
        mask = kSegMap[static_cast<uint8_t>(ch - '0')];
    } else if (ch == '-') {
        mask = 0x40u;  // mid bar
    } else {
        return;
    }

    const int16_t halfH = static_cast<int16_t>(h / 2);
    const int16_t midY = static_cast<int16_t>(y + (h - t) / 2);
    if (mask & 0x01u) canvas.fillRect(x, y, w, t, true);
    if (mask & 0x02u) canvas.fillRect(static_cast<int16_t>(x + w - t), y, t, static_cast<int16_t>(halfH + 2), true);
    if (mask & 0x04u) canvas.fillRect(static_cast<int16_t>(x + w - t), static_cast<int16_t>(y + halfH - 2), t, static_cast<int16_t>(h - halfH + 2), true);
    if (mask & 0x08u) canvas.fillRect(x, static_cast<int16_t>(y + h - t), w, t, true);
    if (mask & 0x10u) canvas.fillRect(x, static_cast<int16_t>(y + halfH - 2), t, static_cast<int16_t>(h - halfH + 2), true);
    if (mask & 0x20u) canvas.fillRect(x, y, t, static_cast<int16_t>(halfH + 2), true);
    if (mask & 0x40u) canvas.fillRect(x, midY, w, t, true);
}

}  // namespace

void drawBigClockTime(gfx::Canvas& canvas, int16_t boxX, int16_t boxY,
                      int16_t boxW, int16_t boxH, const char* timeText) {
    if (!timeText || timeText[0] == '\0') return;
    constexpr int16_t kDigitW = 24;
    constexpr int16_t kDigitH = 46;
    constexpr int16_t kStroke = 5;
    constexpr int16_t kColonW = 10;
    constexpr int16_t kGap    = 5;

    // Measure total width of up to 5 chars ("HH:MM")
    int16_t totalW = 0;
    uint8_t count = 0;
    for (uint8_t i = 0; timeText[i] != '\0' && i < 5u; ++i) {
        if (count > 0) totalW = static_cast<int16_t>(totalW + kGap);
        totalW = static_cast<int16_t>(totalW + ((timeText[i] == ':') ? kColonW : kDigitW));
        ++count;
    }

    int16_t cx = static_cast<int16_t>(boxX + (boxW - totalW) / 2);
    const int16_t cy = static_cast<int16_t>(boxY + (boxH - kDigitH) / 2);
    for (uint8_t i = 0; i < count; ++i) {
        if (timeText[i] == ':') {
            canvas.fillRect(static_cast<int16_t>(cx + 2), static_cast<int16_t>(cy + 13), kStroke, kStroke, true);
            canvas.fillRect(static_cast<int16_t>(cx + 2), static_cast<int16_t>(cy + 28), kStroke, kStroke, true);
            cx = static_cast<int16_t>(cx + kColonW + kGap);
        } else {
            drawBigDigit(canvas, cx, cy, kDigitW, kDigitH, kStroke, timeText[i]);
            cx = static_cast<int16_t>(cx + kDigitW + kGap);
        }
    }
}

void drawSleepScreen(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                     const char* title, const char* message,
                     const char* wakeHint, const char* timeText,
                     uint8_t batteryPct) {
    canvas.clear(true);
    char rightMeta[24];
    std::snprintf(rightMeta, sizeof(rightMeta), "%s  %u%%",
                  (timeText && timeText[0] != '\0') ? timeText : "--:--",
                  static_cast<unsigned>(batteryPct));
    drawHeaderBar(canvas, font, title ? title : "SLEEP", rightMeta);

    const int16_t cardX = 18;
    const int16_t cardY = 30;
    const int16_t cardW = static_cast<int16_t>(gfx::Canvas::kWidth - cardX * 2);
    const int16_t cardH = 84;
    canvas.drawRect(cardX, cardY, cardW, cardH, true);
    canvas.drawRect(static_cast<int16_t>(cardX + 2), static_cast<int16_t>(cardY + 2),
                    static_cast<int16_t>(cardW - 4), static_cast<int16_t>(cardH - 4), true);

    drawBatteryIcon(canvas, static_cast<int16_t>(cardX + cardW - 30),
                    static_cast<int16_t>(cardY + 12), batteryPct, true);
    if (title) {
        font.drawTextEllipsis(canvas, static_cast<int16_t>(cardX + 12),
                              static_cast<int16_t>(cardY + 10),
                              static_cast<uint16_t>(cardW - 48), title, true);
    }
    canvas.drawHLine(static_cast<int16_t>(cardX + 8), static_cast<int16_t>(cardY + 28),
                     static_cast<int16_t>(cardW - 16), true);
    if (message) {
        font.drawTextEllipsis(canvas, static_cast<int16_t>(cardX + 12),
                              static_cast<int16_t>(cardY + 38),
                              static_cast<uint16_t>(cardW - 24), message, true);
    }
    if (wakeHint) {
        font.drawTextEllipsis(canvas, static_cast<int16_t>(cardX + 12),
                              static_cast<int16_t>(cardY + 60),
                              static_cast<uint16_t>(cardW - 24), wakeHint, true);
    }
}

void drawQrCode(gfx::Canvas& canvas, int16_t boxX, int16_t boxY,
                int16_t boxW, int16_t boxH, const gfx::QrCode& qr) {
    if (boxW <= 0 || boxH <= 0) return;
    canvas.fillRect(boxX, boxY, boxW, boxH, false);
    if (!qr.valid()) return;

    const int16_t n = static_cast<int16_t>(qr.size());
    const int16_t side = (boxW < boxH) ? boxW : boxH;
    // Choose the largest integer module size that preserves at least 3 modules of white quiet zone per side.
    int16_t scale = static_cast<int16_t>(side / (n + 6));
    if (scale < 1) {
        scale = static_cast<int16_t>(side / n);
    }
    if (scale < 1) return;
    if (scale > 4) scale = 4;

    const int16_t drawSide = static_cast<int16_t>(n * scale);
    const int16_t ox = static_cast<int16_t>(boxX + (boxW - drawSide) / 2);
    const int16_t oy = static_cast<int16_t>(boxY + (boxH - drawSide) / 2);

    for (uint8_t y = 0; y < qr.size(); ++y) {
        const int16_t py = static_cast<int16_t>(oy + static_cast<int16_t>(y) * scale);
        for (uint8_t x = 0; x < qr.size(); ++x) {
            if (qr.module(x, y)) {
                canvas.fillRect(static_cast<int16_t>(ox + static_cast<int16_t>(x) * scale),
                                py, scale, scale, true);
            }
        }
    }
}

}  // namespace ui

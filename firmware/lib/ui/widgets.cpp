#include "widgets.h"

#include <cstdio>
#include <cstring>
#include "app_info.h"
#include "display_numerals.h"
#include "icons.h"
#include "utf8.h"

namespace ui {

namespace {

bool containsToken(const char* haystack, const char* needle) {
    if (!haystack || !needle || needle[0] == '\0') return false;
    const size_t nlen = std::strlen(needle);
    for (const char* p = haystack; *p != '\0'; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] != '\0') {
            char a = p[i];
            char b = needle[i];
            if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
            if (a != b) break;
            ++i;
        }
        if (i == nlen) return true;
    }
    return false;
}

}  // namespace

const uint8_t* weatherIcon24(const char* cond) {
    if (!cond || cond[0] == '\0') return icons::kWeather24;
    if (containsToken(cond, "\xE9\x9B\xB7") || containsToken(cond, "storm") || containsToken(cond, "thunder")) {
        return icons::kCloudLightning24;
    }
    if (containsToken(cond, "\xE9\x9B\xAA") || containsToken(cond, "snow") || containsToken(cond, "sleet")) {
        return icons::kCloudSnow24;
    }
    if (containsToken(cond, "\xE9\x9B\xA8") || containsToken(cond, "rain") || containsToken(cond, "shower") ||
        containsToken(cond, "drizzle")) {
        return icons::kCloudRain24;
    }
    if (containsToken(cond, "\xE9\xA3\x8E") || containsToken(cond, "wind")) {
        return icons::kWind24;
    }
    if (containsToken(cond, "\xE5\xA4\x9A\xE4\xBA\x91") || containsToken(cond, "partly")) {
        return icons::kWeather24;
    }
    if (containsToken(cond, "\xE9\x98\xB4") || containsToken(cond, "\xE4\xBA\x91") ||
        containsToken(cond, "\xE9\x9B\xBE") || containsToken(cond, "\xE9\x9C\xBE") ||
        containsToken(cond, "cloud") || containsToken(cond, "overcast") || containsToken(cond, "fog")) {
        return icons::kCloud24;
    }
    if (containsToken(cond, "\xE6\x99\xB4") || containsToken(cond, "clear") || containsToken(cond, "sun")) {
        return icons::kSun24;
    }
    return icons::kWeather24;
}

const uint8_t* weatherIcon16(const char* cond) {
    if (!cond || cond[0] == '\0') return icons::kCloudSun16;
    if (containsToken(cond, "\xE9\x9B\xB7") || containsToken(cond, "storm") || containsToken(cond, "thunder")) {
        return icons::kCloudLightning16;
    }
    if (containsToken(cond, "\xE9\x9B\xAA") || containsToken(cond, "snow") || containsToken(cond, "sleet")) {
        return icons::kCloudSnow16;
    }
    if (containsToken(cond, "\xE9\x9B\xA8") || containsToken(cond, "rain") || containsToken(cond, "shower") ||
        containsToken(cond, "drizzle")) {
        return icons::kCloudRain16;
    }
    if (containsToken(cond, "\xE9\xA3\x8E") || containsToken(cond, "wind")) {
        return icons::kWind16;
    }
    if (containsToken(cond, "\xE5\xA4\x9A\xE4\xBA\x91") || containsToken(cond, "partly")) {
        return icons::kCloudSun16;
    }
    if (containsToken(cond, "\xE9\x98\xB4") || containsToken(cond, "\xE4\xBA\x91") ||
        containsToken(cond, "\xE9\x9B\xBE") || containsToken(cond, "\xE9\x9C\xBE") ||
        containsToken(cond, "cloud") || containsToken(cond, "overcast") || containsToken(cond, "fog")) {
        return icons::kCloud16;
    }
    if (containsToken(cond, "\xE6\x99\xB4") || containsToken(cond, "clear") || containsToken(cond, "sun")) {
        return icons::kSun16;
    }
    return icons::kCloudSun16;
}

const uint8_t* weatherIcon24ByCode(uint8_t condCode, const char* fallbackCondition) {
    // Matches services::WeatherCondCode (1..12); 0 = custom text fallback.
    switch (condCode) {
        case 1u:  return icons::kSun24;             // clear
        case 2u:  return icons::kWeather24;         // cloudy
        case 3u:  return icons::kCloud24;           // overcast
        case 4u:  return icons::kCloud24;           // fog
        case 5u:                                    // drizzle
        case 6u:                                    // rain
        case 7u:                                    // heavyRain
        case 9u:  return icons::kCloudRain24;       // showers
        case 8u:                                    // snow
        case 10u: return icons::kCloudSnow24;       // snowShowers
        case 11u: return icons::kCloudLightning24;  // storm
        case 12u: return icons::kWind24;            // windy
        default:  return weatherIcon24(fallbackCondition);
    }
}

const uint8_t* weatherIcon16ByCode(uint8_t condCode, const char* fallbackCondition) {
    switch (condCode) {
        case 1u:  return icons::kSun16;             // clear
        case 2u:  return icons::kCloudSun16;        // cloudy
        case 3u:  return icons::kCloud16;           // overcast
        case 4u:  return icons::kCloud16;           // fog
        case 5u:                                    // drizzle
        case 6u:                                    // rain
        case 7u:                                    // heavyRain
        case 9u:  return icons::kCloudRain16;       // showers
        case 8u:                                    // snow
        case 10u: return icons::kCloudSnow16;       // snowShowers
        case 11u: return icons::kCloudLightning16;  // storm
        case 12u: return icons::kWind16;            // windy
        default:  return weatherIcon16(fallbackCondition);
    }
}

void drawHeaderBar(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                   const char* title, const char* rightText, int16_t batteryPct) {
    const int16_t cw = static_cast<int16_t>(canvas.width());
    canvas.fillRect(0, 0, cw, layout::kHeaderHeight, false);

    const int16_t contentH = static_cast<int16_t>(layout::kHeaderHeight - 1);
    const int16_t rawY = static_cast<int16_t>((contentH - font.pixelSize()) / 2);
    const int16_t textY = (rawY < 0) ? 0 : rawY;

    int16_t rightEdge = static_cast<int16_t>(cw - layout::kMarginX);

    if (batteryPct >= 0) {
        const uint8_t pct = (batteryPct > 100) ? 100u : static_cast<uint8_t>(batteryPct);
        char pctBuf[8];
        std::snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(pct));
        const uint16_t pw = font.measureText(pctBuf);
        const int16_t px = static_cast<int16_t>(rightEdge - static_cast<int16_t>(pw));
        font.drawText(canvas, px, textY, pctBuf, true);
        rightEdge = static_cast<int16_t>(px - 3);
        const int16_t batX = static_cast<int16_t>(rightEdge - 18);
        drawBatteryIcon(canvas, batX, static_cast<int16_t>((contentH - 9) / 2), pct, true);
        rightEdge = static_cast<int16_t>(batX - 6);
    }

    if (rightText && rightText[0] != '\0') {
        const uint16_t rw = font.measureText(rightText);
        const int16_t rx = static_cast<int16_t>(rightEdge - static_cast<int16_t>(rw));
        if (rx > layout::kMarginX + 20) {
            font.drawText(canvas, rx, textY, rightText, true);
            rightEdge = static_cast<int16_t>(rx - 6);
        }
    }

    const int16_t maxTitleW = static_cast<int16_t>(rightEdge - layout::kMarginX);
    if (title && maxTitleW > 8) {
        font.drawTextEllipsis(canvas, layout::kMarginX, textY,
                              static_cast<uint16_t>(maxTitleW), title, true);
    }

    canvas.drawHLine(layout::kMarginX, static_cast<int16_t>(layout::kHeaderHeight - 1),
                     static_cast<int16_t>(cw - layout::kMarginX * 2), true);
}

void drawBatteryIcon(gfx::Canvas& canvas, int16_t x, int16_t y, uint8_t percent,
                     bool black) {
    if (percent > 100) percent = 100;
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
    const int16_t innerH = static_cast<int16_t>(h - 2);
    const int16_t fillW = static_cast<int16_t>((static_cast<uint32_t>(percent) * innerW) / 100u);
    if (fillW > 0) {
        canvas.fillRect(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1),
                        fillW, innerH, black);
    }
    if (fillW < innerW) {
        const gfx::FillPattern bg = (h >= 6)
            ? (black ? gfx::FillPattern::kLightGray : gfx::FillPattern::kDarkGray)
            : (black ? gfx::FillPattern::kWhite : gfx::FillPattern::kBlack);
        canvas.fillRectPattern(static_cast<int16_t>(x + 1 + fillW), static_cast<int16_t>(y + 1),
                               static_cast<int16_t>(innerW - fillW), innerH, bg);
    }
}

void drawScrollbar(gfx::Canvas& canvas, int16_t topY, int16_t trackH,
                   uint16_t total, uint16_t pageRows, uint16_t curPage) {
    if (pageRows == 0 || total <= pageRows || trackH < 12) return;
    const uint16_t totalPages = static_cast<uint16_t>((total + pageRows - 1u) / pageRows);
    if (totalPages <= 1u) return;

    const int16_t x = static_cast<int16_t>(canvas.width() - 4);
    canvas.fillRect(static_cast<int16_t>(x - 1), topY, 3, trackH, false);
    canvas.drawDottedVLine(x, topY, trackH, 2, true);

    int16_t thumbH = static_cast<int16_t>(trackH / totalPages);
    if (thumbH < 10) thumbH = 10;
    if (thumbH > trackH) thumbH = trackH;
    const int16_t maxOffset = static_cast<int16_t>(trackH - thumbH);
    const uint16_t clampedPage = (curPage >= totalPages) ? static_cast<uint16_t>(totalPages - 1u) : curPage;
    const int16_t thumbY = static_cast<int16_t>(
        topY + (static_cast<int32_t>(clampedPage) * maxOffset) / static_cast<int32_t>(totalPages - 1u));
    canvas.fillRect(static_cast<int16_t>(x - 1), thumbY, 3, thumbH, true);
}

void drawListRow(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                 int16_t y, int16_t h, const char* leftText,
                 const char* rightText, bool selected,
                 const ListRowOptions& opts) {
    const int16_t cw = static_cast<int16_t>(canvas.width());
    const int16_t rowX = opts.marginX;
    const int16_t rightPad = opts.hasScrollbar ? 8 : opts.marginX;
    const int16_t rowW = static_cast<int16_t>(cw - rowX - rightPad);
    if (rowW <= 12) return;

    canvas.fillRect(rowX, y, rowW, h, selected);
    const bool fgBlack = !selected;

    int16_t leftX = static_cast<int16_t>(rowX + 4);
    if (opts.leftIcon) {
        const int16_t iy = static_cast<int16_t>(y + (h - 16) / 2);
        canvas.drawBitmap1BppProgmem(leftX, iy, opts.leftIcon, 16, 16, fgBlack);
        leftX = static_cast<int16_t>(leftX + 20);
    }

    int16_t rightEdge = static_cast<int16_t>(rowX + rowW - 4);
    if (opts.chevron) {
        const int16_t cy = static_cast<int16_t>(y + (h - 16) / 2);
        canvas.drawBitmap1BppProgmem(static_cast<int16_t>(rightEdge - 12), cy,
                                     icons::kChevronRight16, 16, 16, fgBlack);
        rightEdge = static_cast<int16_t>(rightEdge - 14);
    }

    if (rightText && rightText[0] != '\0') {
        const gfx::FontRenderer& rf = opts.rightFont ? *opts.rightFont : font;
        const uint16_t rw = rf.measureText(rightText);
        if (opts.badge) {
            const int16_t bw = static_cast<int16_t>(rw + 8);
            const int16_t bh = 14;
            const int16_t bx = static_cast<int16_t>(rightEdge - bw);
            const int16_t by = static_cast<int16_t>(y + (h - bh) / 2);
            if (bx > leftX + 16) {
                canvas.fillRect(bx, by, bw, bh, !selected);
                const int16_t ty = static_cast<int16_t>(by + (bh - rf.pixelSize()) / 2);
                rf.drawText(canvas, static_cast<int16_t>(bx + 4), ty, rightText, selected);
                rightEdge = static_cast<int16_t>(bx - 5);
            }
        } else {
            const int16_t rightTextY = static_cast<int16_t>(y + (h - rf.pixelSize()) / 2);
            const int16_t rx = static_cast<int16_t>(rightEdge - static_cast<int16_t>(rw));
            if (rx > leftX + 12) {
                rf.drawText(canvas, rx, rightTextY, rightText, fgBlack);
                rightEdge = static_cast<int16_t>(rx - 6);
            }
        }
    }

    const int16_t textY = static_cast<int16_t>(y + (h - font.pixelSize()) / 2);
    const int16_t maxLeftW = static_cast<int16_t>(rightEdge - leftX);
    if (leftText && maxLeftW > 8) {
        font.drawTextEllipsis(canvas, leftX, textY, static_cast<uint16_t>(maxLeftW), leftText, fgBlack);
    }
}

void drawListRow(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                 int16_t y, int16_t h, const char* leftText,
                 const char* rightText, bool selected,
                 const gfx::FontRenderer* rightFont) {
    ListRowOptions opts{};
    opts.rightFont = rightFont;
    drawListRow(canvas, font, y, h, leftText, rightText, selected, opts);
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
        const int16_t iy = static_cast<int16_t>(y + (compact ? 4 : 11));
        canvas.drawBitmap1BppProgmem(ix, iy, icon, iconSize, iconSize, fgBlack);
    }
    if (label && w > 4) {
        const uint16_t maxW = static_cast<uint16_t>(w - 4);
        const uint16_t tw = font.measureText(label);
        const int16_t ty = static_cast<int16_t>(y + (compact ? 27 : 42));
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
                         const char* timeText, uint8_t batteryPct,
                         bool bookmarked, bool autoTurnActive) {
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

        int16_t lx = margin;
        if (bookmarked) {
            canvas.drawBitmap1BppProgmem(lx, static_cast<int16_t>(y + 2), icons::kBookmark12, 12, 12, true);
            lx = static_cast<int16_t>(lx + 13);
        }
        if (autoTurnActive) {
            canvas.drawBitmap1BppProgmem(lx, static_cast<int16_t>(y + 2), icons::kPlay12, 12, 12, true);
            lx = static_cast<int16_t>(lx + 12);
        }

        char pctBuf[8];
        std::snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(progressPct));
        const uint16_t pw = font.measureText(pctBuf);
        if (lx + static_cast<int16_t>(pw) <= rightEdge) {
            font.drawText(canvas, lx, textY, pctBuf, true);
            lx = static_cast<int16_t>(lx + static_cast<int16_t>(pw) + 4);
        }
        const int16_t maxChapW = static_cast<int16_t>(rightEdge - lx);
        if (chapter && maxChapW > 12) {
            font.drawTextEllipsis(canvas, lx, textY, static_cast<uint16_t>(maxChapW), chapter, true);
        }
        return;
    }

    const int16_t y = layout::kStatusBarY;
    canvas.fillRect(0, y, gfx::Canvas::kWidth, static_cast<int16_t>(gfx::Canvas::kHeight - y), false);
    canvas.drawHLine(layout::kReaderMarginX, y,
                     static_cast<int16_t>(gfx::Canvas::kWidth - layout::kReaderMarginX * 2), true);

    const int16_t textY = static_cast<int16_t>(y + 2);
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

    char pctBuf[8];
    std::snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(progressPct));
    const uint16_t pctSlotW = font.measureText("100%");
    const int16_t px = static_cast<int16_t>(rightEdge - static_cast<int16_t>(pctSlotW));
    font.drawText(canvas, px, textY, pctBuf, true);
    rightEdge = px;

    const int16_t barW = 34;
    const int16_t barX = static_cast<int16_t>(rightEdge - barW - 4);
    drawProgressBar(canvas, barX, static_cast<int16_t>(y + 5), barW, 6, progressPct, true);

    int16_t lx = layout::kReaderMarginX;
    if (bookmarked) {
        canvas.drawBitmap1BppProgmem(lx, static_cast<int16_t>(y + 2), icons::kBookmark12, 12, 12, true);
        lx = static_cast<int16_t>(lx + 14);
    }
    if (autoTurnActive) {
        canvas.drawBitmap1BppProgmem(lx, static_cast<int16_t>(y + 2), icons::kPlay12, 12, 12, true);
        lx = static_cast<int16_t>(lx + 13);
    }

    const int16_t maxChapW = static_cast<int16_t>(barX - lx - 6);
    if (chapter && maxChapW > 12) {
        font.drawTextEllipsis(canvas, lx, textY, static_cast<uint16_t>(maxChapW), chapter, true);
    }
}

void drawConfirmDialog(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                       const char* title, const char* message,
                       const char* cancelLabel, const char* okLabel,
                       bool okSelected, const uint8_t* titleIcon) {
    const int16_t cw = static_cast<int16_t>(canvas.width());
    const int16_t ch = static_cast<int16_t>(canvas.height());
    const int16_t w = (cw < 248) ? static_cast<int16_t>(cw - 12) : 232;
    const int16_t h = 84;
    const int16_t x = static_cast<int16_t>((cw - w) / 2);
    const int16_t y = static_cast<int16_t>((ch - h) / 2);

    // 3px white moat + crisp 0px 2px frame
    canvas.fillRect(static_cast<int16_t>(x - 3), static_cast<int16_t>(y - 3),
                    static_cast<int16_t>(w + 6), static_cast<int16_t>(h + 6), false);
    canvas.drawRect(x, y, w, h, true);
    canvas.drawRect(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1),
                    static_cast<int16_t>(w - 2), static_cast<int16_t>(h - 2), true);

    int16_t tx = static_cast<int16_t>(x + 9);
    if (titleIcon) {
        canvas.drawBitmap1BppProgmem(tx, static_cast<int16_t>(y + 5), titleIcon, 16, 16, true);
        tx = static_cast<int16_t>(tx + 20);
    }
    if (title) {
        font.drawTextEllipsis(canvas, tx, static_cast<int16_t>(y + 7),
                              static_cast<uint16_t>(w - (tx - x) - 10), title, true);
    }
    canvas.drawHLine(static_cast<int16_t>(x + 6), static_cast<int16_t>(y + 23),
                     static_cast<int16_t>(w - 12), true);
    if (message) {
        font.drawTextEllipsis(canvas, static_cast<int16_t>(x + 10),
                              static_cast<int16_t>(y + 32), static_cast<uint16_t>(w - 20), message, true);
    }

    const int16_t btnY = static_cast<int16_t>(y + h - 25);
    const int16_t btnW = static_cast<int16_t>((w - 32) / 2);
    const int16_t btnH = 18;
    const int16_t cancelX = static_cast<int16_t>(x + 10);
    const int16_t okX = static_cast<int16_t>(x + w - 10 - btnW);

    canvas.fillRect(cancelX, btnY, btnW, btnH, !okSelected);
    canvas.drawRect(cancelX, btnY, btnW, btnH, true);
    if (cancelLabel) {
        const uint16_t cwTxt = font.measureText(cancelLabel);
        const int16_t lx = (cwTxt + 4 <= static_cast<uint16_t>(btnW))
                               ? static_cast<int16_t>(cancelX + (btnW - static_cast<int16_t>(cwTxt)) / 2)
                               : static_cast<int16_t>(cancelX + 2);
        font.drawTextEllipsis(canvas, lx, static_cast<int16_t>(btnY + (btnH - font.pixelSize()) / 2),
                              static_cast<uint16_t>(btnW - 4), cancelLabel, okSelected);
    }

    canvas.fillRect(okX, btnY, btnW, btnH, okSelected);
    canvas.drawRect(okX, btnY, btnW, btnH, true);
    if (okLabel) {
        const uint16_t owTxt = font.measureText(okLabel);
        const int16_t lx = (owTxt + 4 <= static_cast<uint16_t>(btnW))
                               ? static_cast<int16_t>(okX + (btnW - static_cast<int16_t>(owTxt)) / 2)
                               : static_cast<int16_t>(okX + 2);
        font.drawTextEllipsis(canvas, lx, static_cast<int16_t>(btnY + (btnH - font.pixelSize()) / 2),
                              static_cast<uint16_t>(btnW - 4), okLabel, !okSelected);
    }
}

void drawNoticeDialog(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                      const char* title, const char* message,
                      const char* hint, const uint8_t* titleIcon) {
    const int16_t cw = static_cast<int16_t>(canvas.width());
    const int16_t ch = static_cast<int16_t>(canvas.height());
    const int16_t w = (cw < 248) ? static_cast<int16_t>(cw - 12) : 232;
    const int16_t h = 76;
    const int16_t x = static_cast<int16_t>((cw - w) / 2);
    const int16_t y = static_cast<int16_t>((ch - h) / 2);

    canvas.fillRect(static_cast<int16_t>(x - 3), static_cast<int16_t>(y - 3),
                    static_cast<int16_t>(w + 6), static_cast<int16_t>(h + 6), false);
    canvas.drawRect(x, y, w, h, true);
    canvas.drawRect(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1),
                    static_cast<int16_t>(w - 2), static_cast<int16_t>(h - 2), true);

    const uint8_t* icon = titleIcon ? titleIcon : icons::kInfo16;
    canvas.drawBitmap1BppProgmem(static_cast<int16_t>(x + 9), static_cast<int16_t>(y + 5),
                                 icon, 16, 16, true);
    if (title) {
        font.drawTextEllipsis(canvas, static_cast<int16_t>(x + 29), static_cast<int16_t>(y + 7),
                              static_cast<uint16_t>(w - 39), title, true);
    }
    canvas.drawHLine(static_cast<int16_t>(x + 6), static_cast<int16_t>(y + 23),
                     static_cast<int16_t>(w - 12), true);
    if (message) {
        font.drawTextEllipsis(canvas, static_cast<int16_t>(x + 10), static_cast<int16_t>(y + 31),
                              static_cast<uint16_t>(w - 20), message, true);
    }
    canvas.drawDottedHLine(static_cast<int16_t>(x + 8), static_cast<int16_t>(y + h - 22),
                           static_cast<int16_t>(w - 16), 2, true);
    if (hint) {
        const uint16_t hw = font.measureText(hint);
        const int16_t hx = (hw + 12 <= static_cast<uint16_t>(w))
                               ? static_cast<int16_t>(x + (w - static_cast<int16_t>(hw)) / 2)
                               : static_cast<int16_t>(x + 6);
        font.drawTextEllipsis(canvas, hx, static_cast<int16_t>(y + h - 18),
                              static_cast<uint16_t>(w - 12), hint, true);
    }
}

void drawActionSheet(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                     const char* title, const uint8_t* titleIcon,
                     const ActionSheetItem* items, uint8_t itemCount,
                     uint8_t focusIndex) {
    if (!items || itemCount == 0) return;
    const int16_t cw = static_cast<int16_t>(canvas.width());
    const int16_t ch = static_cast<int16_t>(canvas.height());
    const int16_t w = (cw < 236) ? static_cast<int16_t>(cw - 12) : 220;
    const int16_t headerH = 24;
    const int16_t rowH = 22;
    const int16_t h = static_cast<int16_t>(headerH + static_cast<int16_t>(itemCount) * rowH + 6);
    const int16_t x = static_cast<int16_t>((cw - w) / 2);
    const int16_t y = static_cast<int16_t>((ch - h) / 2);

    // White moat + crisp 0px 2px frame
    canvas.fillRect(static_cast<int16_t>(x - 3), static_cast<int16_t>(y - 3),
                    static_cast<int16_t>(w + 6), static_cast<int16_t>(h + 6), false);
    canvas.drawRect(x, y, w, h, true);
    canvas.drawRect(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1),
                    static_cast<int16_t>(w - 2), static_cast<int16_t>(h - 2), true);

    int16_t tx = static_cast<int16_t>(x + 8);
    if (titleIcon) {
        canvas.drawBitmap1BppProgmem(tx, static_cast<int16_t>(y + 4), titleIcon, 16, 16, true);
        tx = static_cast<int16_t>(tx + 20);
    }
    if (title) {
        font.drawTextEllipsis(canvas, tx, static_cast<int16_t>(y + 6),
                              static_cast<uint16_t>(w - (tx - x) - 8), title, true);
    }
    canvas.drawHLine(static_cast<int16_t>(x + 6), static_cast<int16_t>(y + headerH - 2),
                     static_cast<int16_t>(w - 12), true);

    const uint8_t activeIdx = static_cast<uint8_t>(focusIndex % itemCount);
    const int16_t rx = static_cast<int16_t>(x + 6);
    const int16_t rw = static_cast<int16_t>(w - 12);
    for (uint8_t i = 0; i < itemCount; ++i) {
        const int16_t ry = static_cast<int16_t>(y + headerH + 2 + static_cast<int16_t>(i) * rowH);
        const bool sel = (i == activeIdx);
        const bool fgBlack = !sel;
        canvas.fillRect(rx, ry, rw, static_cast<int16_t>(rowH - 2), sel);

        int16_t lx = static_cast<int16_t>(rx + 4);
        if (items[i].icon) {
            canvas.drawBitmap1BppProgmem(lx, static_cast<int16_t>(ry + 2), items[i].icon, 16, 16, fgBlack);
            lx = static_cast<int16_t>(lx + 20);
        }

        int16_t rightEdge = static_cast<int16_t>(rx + rw - 5);
        if (items[i].rightHint && items[i].rightHint[0] != '\0') {
            const uint16_t hw = font.measureText(items[i].rightHint);
            const int16_t hx = static_cast<int16_t>(rightEdge - static_cast<int16_t>(hw));
            if (hx > lx + 16) {
                font.drawText(canvas, hx, static_cast<int16_t>(ry + 4), items[i].rightHint, fgBlack);
                rightEdge = static_cast<int16_t>(hx - 6);
            }
        }
        if (items[i].label && rightEdge > lx + 8) {
            font.drawTextEllipsis(canvas, lx, static_cast<int16_t>(ry + 4),
                                  static_cast<uint16_t>(rightEdge - lx), items[i].label, fgBlack);
        }
    }
}

void drawBigClockTime(gfx::Canvas& canvas, int16_t boxX, int16_t boxY,
                      int16_t boxW, int16_t boxH, const char* timeText) {
    if (!timeText || timeText[0] == '\0') return;
    const uint16_t w = gfx::measureDisplayNumerals(timeText, gfx::DisplayNumeralSize::kLarge);
    const uint8_t h = gfx::displayNumeralsHeight(gfx::DisplayNumeralSize::kLarge);
    const int16_t cx = static_cast<int16_t>(boxX + (boxW - static_cast<int16_t>(w)) / 2);
    const int16_t cy = static_cast<int16_t>(boxY + (boxH - static_cast<int16_t>(h)) / 2);
    gfx::drawDisplayNumerals(canvas, cx, cy, timeText, gfx::DisplayNumeralSize::kLarge, true);
}

void drawSleepCard(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                   const SleepScreenContent& content) {
    canvas.setPortrait(false);
    canvas.clear(true);

    char headerTitle[48];
    if (content.headerStatus && content.headerStatus[0] != '\0') {
        std::snprintf(headerTitle, sizeof(headerTitle), "%s - %s",
                      app_info::kName, content.headerStatus);
    } else {
        std::snprintf(headerTitle, sizeof(headerTitle), "%s", app_info::kName);
    }
    drawHeaderBar(canvas, font, headerTitle,
                  (content.timeText && content.timeText[0] != '\0') ? content.timeText : "--:--",
                  content.batteryPct);

    // Left Lucide 24x24 icon + crisp vertical divider (no double outer box)
    const uint8_t* icon = content.icon24 ? content.icon24 : icons::kMoon24;
    canvas.drawBitmap1BppProgmem(16, 44, icon, 24, 24, true);
    canvas.drawVLine(52, 28, 66, true);

    const int16_t contentX = 62;
    const uint16_t contentW = static_cast<uint16_t>(gfx::Canvas::kWidth - contentX - 10);

    if (content.showProgress) {
        if (content.primaryTitle) {
            font.drawTextEllipsis(canvas, contentX, 30, contentW, content.primaryTitle, true);
        }
        if (content.secondaryLine && content.secondaryLine[0] != '\0') {
            font.drawTextEllipsis(canvas, contentX, 49, contentW, content.secondaryLine, true);
        }
        // Progress bar + percentage + optional session duration
        const int16_t barY = 72;
        int16_t rightEdge = static_cast<int16_t>(gfx::Canvas::kWidth - 10);
        if (content.sessionText && content.sessionText[0] != '\0') {
            const uint16_t sw = font.measureText(content.sessionText);
            const int16_t sx = static_cast<int16_t>(rightEdge - static_cast<int16_t>(sw));
            font.drawText(canvas, sx, static_cast<int16_t>(barY - 2), content.sessionText, true);
            rightEdge = static_cast<int16_t>(sx - 8);
        }
        char pctBuf[8];
        std::snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(content.progressPct));
        const uint16_t pw = font.measureText(pctBuf);
        const int16_t px = static_cast<int16_t>(rightEdge - static_cast<int16_t>(pw));
        font.drawText(canvas, px, static_cast<int16_t>(barY - 2), pctBuf, true);
        const int16_t barW = static_cast<int16_t>(px - contentX - 6);
        if (barW > 18) {
            drawProgressBar(canvas, contentX, barY, barW, 8, content.progressPct, true);
        }
    } else {
        if (content.primaryTitle) {
            font.drawTextEllipsis(canvas, contentX, 36, contentW, content.primaryTitle, true);
        }
        if (content.secondaryLine && content.secondaryLine[0] != '\0') {
            font.drawTextEllipsis(canvas, contentX, 58, contentW, content.secondaryLine, true);
        }
    }

    canvas.drawDottedHLine(8, 100, static_cast<int16_t>(gfx::Canvas::kWidth - 16), 2, true);
    canvas.drawBitmap1BppProgmem(8, 106, icons::kMoon16, 16, 16, true);
    if (content.wakeHint) {
        font.drawTextEllipsis(canvas, 28, 108, static_cast<uint16_t>(gfx::Canvas::kWidth - 36),
                              content.wakeHint, true);
    }
}

void drawSleepNoteScreen(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                         const services::SleepNote& note, const char* dateText,
                         uint8_t batteryPct, const char* defaultTitle,
                         const char* emptyHint, bool invertQr) {
    canvas.setPortrait(false);
    canvas.clear(true);

    const char* title = (note.title[0] != '\0') ? note.title
                        : (defaultTitle ? defaultTitle : app_info::kName);
    drawHeaderBar(canvas, font, title,
                  (dateText && dateText[0] != '\0') ? dateText : nullptr,
                  batteryPct);

    const bool hasQr = note.qrPayload[0] != '\0';
    int16_t textMaxW = static_cast<int16_t>(gfx::Canvas::kWidth - 16);
    if (hasQr) {
        textMaxW = 176;
        canvas.drawVLine(190, 24, 98, true);
        gfx::QrCode qr;
        if (qr.encode(note.qrPayload)) {
            drawQrCode(canvas, 194, 24, 96, 96, qr);
            if (invertQr) {
                canvas.invertRect(194, 24, 96, 96);
            }
        }
    }

    const char* body = (note.body[0] != '\0') ? note.body
                       : (!hasQr && emptyHint ? emptyHint : "");
    const size_t bodyLen = std::strlen(body);
    const int16_t lineStep = static_cast<int16_t>(font.pixelSize() + 4);
    const int16_t startX = 8;
    int16_t curY = 26;
    const int16_t maxY = static_cast<int16_t>(gfx::Canvas::kHeight - font.pixelSize() - 4);

    size_t pos = 0;
    while (pos < bodyLen && curY <= maxY) {
        if (body[pos] == '\r') {
            ++pos;
            continue;
        }
        if (body[pos] == '\n') {
            ++pos;
            curY = static_cast<int16_t>(curY + lineStep);
            continue;
        }
        const size_t lineStart = pos;
        uint16_t lineW = 0;
        size_t lineEnd = pos;
        while (pos < bodyLen) {
            if (body[pos] == '\r' || body[pos] == '\n') break;
            const auto dec = gfx::decodeUtf8(body + pos, bodyLen - pos);
            const uint8_t adv = font.measureCodepoint(dec.codepoint);
            if (lineW > 0 && static_cast<int16_t>(lineW + adv) > textMaxW) {
                break;
            }
            lineW = static_cast<uint16_t>(lineW + adv);
            pos += dec.bytesConsumed;
            lineEnd = pos;
        }
        if (lineEnd > lineStart) {
            font.drawText(canvas, startX, curY, body + lineStart, lineEnd - lineStart, true);
        } else if (pos < bodyLen) {
            // Ensure forward progress if a single glyph exceeds width
            const auto dec = gfx::decodeUtf8(body + pos, bodyLen - pos);
            pos += dec.bytesConsumed;
        }
        if (pos < bodyLen && body[pos] == '\r') ++pos;
        if (pos < bodyLen && body[pos] == '\n') ++pos;
        curY = static_cast<int16_t>(curY + lineStep);
    }
}

void drawSleepScreen(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                     const char* title, const char* message,
                     const char* wakeHint, const char* timeText,
                     uint8_t batteryPct) {
    SleepScreenContent content{};
    content.headerStatus = title ? title : "SLEEP";
    content.timeText = timeText;
    content.batteryPct = batteryPct;
    content.icon24 = icons::kMoon24;
    content.primaryTitle = message ? message : "";
    content.wakeHint = wakeHint;
    drawSleepCard(canvas, font, content);
}

void drawQrCode(gfx::Canvas& canvas, int16_t boxX, int16_t boxY,
                int16_t boxW, int16_t boxH, const gfx::QrCode& qr) {
    if (boxW <= 0 || boxH <= 0) return;
    canvas.fillRect(boxX, boxY, boxW, boxH, false);
    if (!qr.valid()) return;

    const int16_t n = static_cast<int16_t>(qr.size());
    const int16_t side = (boxW < boxH) ? boxW : boxH;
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

#include "system_bar.h"

#include <cstdio>
#include <cstring>

namespace compositor {

bool SystemBar::setState(const SystemBarState& next) {
    if (std::strcmp(state_.title, next.title) == 0 &&
        std::strcmp(state_.clockText, next.clockText) == 0 &&
        state_.batteryPct == next.batteryPct &&
        state_.batteryValid == next.batteryValid &&
        state_.sdMounted == next.sdMounted &&
        state_.transferActive == next.transferActive) {
        return false;
    }
    state_ = next;
    return true;
}

void SystemBar::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                       core::Rect viewport, core::Rect /*damage*/) {
    if (disabled_) return;
    const core::Rect bar = bounds(viewport);
    canvas.fillRect(bar, false);

    const int16_t marginX = viewport.w >= 360 ? 10 : 6;
    const int16_t contentH = static_cast<int16_t>(bar.h - 2);
    const int16_t textY = static_cast<int16_t>((contentH - 12) / 2);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);

    int16_t rightEdge = static_cast<int16_t>(bar.right() - marginX);

    // Right-to-left crisp status cluster: [AP] [SD] [HH:MM] [85% icon]
    if (state_.batteryValid) {
        const uint8_t pct = state_.batteryPct > 100u ? 100u : state_.batteryPct;
        char bat[8];
        std::snprintf(bat, sizeof(bat), "%u%%", static_cast<unsigned>(pct));
        const uint16_t pw = font.measureText(bat);
        const int16_t batX = static_cast<int16_t>(rightEdge - 18);
        const int16_t px = static_cast<int16_t>(batX - 3 - static_cast<int16_t>(pw));
        if (px > marginX + 24) {
            const int16_t batY = static_cast<int16_t>((contentH - 9) / 2);
            // 18x9 square-corner battery icon (ADR-0022).
            canvas.drawRect(batX, batY, 16, 9, true);
            canvas.fillRect(static_cast<int16_t>(batX + 16), static_cast<int16_t>(batY + 3), 2, 3, true);
            int16_t fillW = static_cast<int16_t>((static_cast<uint16_t>(pct) * 12u + 50u) / 100u);
            if (pct > 0u && fillW == 0) fillW = 1;
            if (fillW > 0) {
                canvas.fillRect(static_cast<int16_t>(batX + 2), static_cast<int16_t>(batY + 2), fillW, 5, true);
            }
            font.drawText(canvas, px, textY, bat, true);
            rightEdge = static_cast<int16_t>(px - 6);
        }
    }

    if (state_.clockText[0]) {
        const uint16_t cw = font.measureText(state_.clockText);
        const int16_t cx = static_cast<int16_t>(rightEdge - static_cast<int16_t>(cw));
        if (cx > marginX + 24) {
            font.drawText(canvas, cx, textY, state_.clockText, true);
            rightEdge = static_cast<int16_t>(cx - 6);
        }
    }

    auto drawBadge = [&](const char* tok, bool inverted) {
        if (!tok || !tok[0]) return;
        const uint16_t tw = font.measureText(tok);
        const int16_t bw = static_cast<int16_t>(tw + 6);
        const int16_t bh = 14;
        const int16_t bx = static_cast<int16_t>(rightEdge - bw);
        const int16_t by = static_cast<int16_t>((contentH - bh) / 2);
        if (bx > marginX + 24) {
            if (inverted) {
                canvas.fillRect(bx, by, bw, bh, true);
                font.drawText(canvas, static_cast<int16_t>(bx + 3),
                              static_cast<int16_t>(by + (bh - 12) / 2), tok, false);
            } else {
                canvas.drawRect(bx, by, bw, bh, true);
                font.drawText(canvas, static_cast<int16_t>(bx + 3),
                              static_cast<int16_t>(by + (bh - 12) / 2), tok, true);
            }
            rightEdge = static_cast<int16_t>(bx - 5);
        }
    };
    if (state_.sdMounted) drawBadge("SD", false);
    if (state_.transferActive) drawBadge("AP", true);

    if (state_.title[0]) {
        const int16_t maxTitleW = static_cast<int16_t>(rightEdge - marginX);
        if (maxTitleW > 12) {
            font.drawTextEllipsis(canvas, marginX, textY, static_cast<uint16_t>(maxTitleW),
                                  state_.title, true);
        }
    }

    // Inset 1px divider line with 1px white gap below it so focused content never fuses into the rule.
    const int16_t divY = static_cast<int16_t>(bar.bottom() - 2);
    if (bar.w > marginX * 2) {
        canvas.drawHLine(marginX, divY, static_cast<int16_t>(bar.w - marginX * 2), true);
    } else {
        canvas.drawHLine(bar.x, divY, bar.w, true);
    }
    font.setTargetPixelSize(prevPx);
}

}  // namespace compositor

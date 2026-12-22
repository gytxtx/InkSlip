#include "system_bar.h"

#include <cstdio>
#include <cstring>

namespace compositor {

static void drawBatteryIcon(gfx::Canvas& canvas, int16_t x, int16_t y, uint8_t percent, bool black) {
    if (percent > 100u) percent = 100u;
    canvas.drawRect(x, y, 16, 9, black);
    canvas.fillRect(static_cast<int16_t>(x + 16), static_cast<int16_t>(y + 3), 2, 3, black);
    int16_t fillW = static_cast<int16_t>((static_cast<uint16_t>(percent) * 12u + 50u) / 100u);
    if (percent > 0u && fillW == 0) fillW = 1;
    if (fillW > 0) {
        canvas.fillRect(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 2), fillW, 5, black);
    }
}

BatteryIndicator BatteryIndicator::from(bool valid, uint8_t percent, float volts, uint8_t display) {
    if (!valid) return {};
    const auto style = static_cast<services::BatteryDisplay>(display);
    if (style == services::BatteryDisplay::kVoltage) {
        if (!(volts > 0.0f && volts < 10.0f)) return {};
        return {static_cast<uint16_t>(volts * 100.0f + 0.5f), style, true};
    }
    return {static_cast<uint16_t>(percent > 100u ? 100u : percent), style, true};
}

int16_t BatteryIndicator::draw(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                               int16_t left, int16_t right, int16_t textY) const {
    if (!valid) return right;
    using services::BatteryDisplay;
    const bool icon = style == BatteryDisplay::kIcon || style == BatteryDisplay::kIconPercent;
    char label[8]{};
    if (style == BatteryDisplay::kVoltage) {
        std::snprintf(label, sizeof(label), "%u.%02uV", value / 100u, value % 100u);
    } else if (style != BatteryDisplay::kIcon) {
        std::snprintf(label, sizeof(label), "%u%%", static_cast<unsigned>(value));
    }
    const int16_t x = static_cast<int16_t>(right - (icon ? 18 : 0) -
                                            (icon && label[0] ? 3 : 0) - font.measureText(label));
    if (x < left) return right;
    if (icon) drawBatteryIcon(canvas, right - 18, textY + 2, static_cast<uint8_t>(value), true);
    if (label[0]) font.drawText(canvas, x, textY, label, true);
    return static_cast<int16_t>(x - 6);
}

bool SystemBar::setState(const SystemBarState& next) {
    if (std::strcmp(state_.title, next.title) == 0 &&
        std::strcmp(state_.clockText, next.clockText) == 0 &&
        state_.battery == next.battery &&
        state_.sdMounted == next.sdMounted &&
        state_.network == next.network) {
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
    rightEdge = state_.battery.draw(canvas, font, marginX + 24, rightEdge, textY);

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
    switch (state_.network) {
        case NetworkStatus::kConnecting: drawBadge("STA...", false); break;
        case NetworkStatus::kSta: drawBadge("STA", true); break;
        case NetworkStatus::kAp: drawBadge("AP", true); break;
        case NetworkStatus::kOff: break;
    }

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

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
    if (!enabled_) return;
    const core::Rect bar = bounds(viewport);
    canvas.fillRect(bar, false);
    canvas.drawHLine(bar.x, static_cast<int16_t>(bar.bottom() - 1), bar.w, true);

    // Right status cluster: [WIFI] [SD] [85%] [HH:MM] separated by double spaces (ASCII-only).
    char rightBuf[48] = {};
    size_t pos = 0;
    auto appendToken = [&](const char* tok) {
        if (!tok || !tok[0]) return;
        const int n = std::snprintf(rightBuf + pos, sizeof(rightBuf) - pos,
                                    pos > 0 ? "  %s" : "%s", tok);
        if (n > 0 && pos + static_cast<size_t>(n) < sizeof(rightBuf)) {
            pos += static_cast<size_t>(n);
        }
    };
    if (state_.transferActive) appendToken("AP");
    if (state_.sdMounted) appendToken("SD");
    if (state_.batteryValid) {
        char bat[8];
        std::snprintf(bat, sizeof(bat), "%u%%", static_cast<unsigned>(state_.batteryPct));
        appendToken(bat);
    }
    if (state_.clockText[0]) appendToken(state_.clockText);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    const uint16_t rightW = rightBuf[0] ? font.measureText(rightBuf) : 0u;
    const int16_t textY = 2;

    if (rightW > 0u) {
        const int16_t rx = static_cast<int16_t>(bar.right() - static_cast<int16_t>(rightW) - 4);
        font.drawText(canvas, rx, textY, rightBuf, true);
    }

    if (state_.title[0]) {
        const int16_t maxTitleW = static_cast<int16_t>(bar.w - static_cast<int16_t>(rightW) - 12);
        if (maxTitleW > 12) {
            font.drawTextEllipsis(canvas, 4, textY, static_cast<uint16_t>(maxTitleW),
                                  state_.title, true);
        }
    }
    font.setTargetPixelSize(prevPx);
}

}  // namespace compositor

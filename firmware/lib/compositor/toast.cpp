#include "toast.h"

#include <cstdio>

namespace compositor {

void Toast::show(const char* message, uint32_t nowMs, uint16_t durationMs) {
    if (!message || !message[0]) {
        clear();
        return;
    }
    std::snprintf(message_, sizeof(message_), "%s", message);
    active_ = true;
    expireAtMs_ = nowMs + durationMs;
}

void Toast::clear() {
    active_ = false;
    message_[0] = '\0';
}

bool Toast::tick(uint32_t nowMs) {
    if (!active_) return false;
    // Wraparound-safe signed difference
    if (static_cast<int32_t>(nowMs - expireAtMs_) >= 0) {
        clear();
        return true;
    }
    return false;
}

core::Rect Toast::bounds(core::Rect viewport) const {
    if (!active_ || viewport.empty()) return {};
    const int16_t prefW = viewport.w >= 360 ? 240 : 188;
    const int16_t maxW = static_cast<int16_t>(viewport.w - 12);
    const int16_t w = maxW > prefW ? prefW : (maxW > 44 ? maxW : viewport.w);
    const int16_t x = static_cast<int16_t>(viewport.x + (viewport.w - w) / 2);
    const int16_t y = static_cast<int16_t>(viewport.bottom() - kHeight - kBottomMargin);
    return {x, y, w, kHeight};
}

void Toast::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                   core::Rect viewport, core::Rect /*damage*/) {
    if (!active_) return;
    const core::Rect box = bounds(viewport);
    if (box.empty()) return;

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);

    // Content-fitted pill centered inside deterministic bounds() so short toasts stay unobtrusive
    // while Compositor partial-vs-full redraw parity stays exact (ADR-0008, ADR-0022).
    const int16_t maxBarW = static_cast<int16_t>(box.w - kMoat * 2);
    const int16_t textW = static_cast<int16_t>(font.measureText(message_));
    int16_t barW = static_cast<int16_t>(textW + 20);
    if (barW < 84) barW = 84;
    if (barW > maxBarW) barW = maxBarW;
    if (barW <= 0) {
        font.setTargetPixelSize(prevPx);
        return;
    }

    const int16_t moatW = static_cast<int16_t>(barW + kMoat * 2);
    const int16_t moatX = static_cast<int16_t>(box.x + (box.w - moatW) / 2);
    const core::Rect moatBox{moatX, box.y, moatW, box.h};

    // 2px outer white moat + 0px crisp square inverted bar (ADR-0022).
    canvas.fillRect(moatBox, false);
    const core::Rect bar = moatBox.inset(kMoat);
    if (!bar.empty()) {
        canvas.fillRect(bar, true);
        font.drawTextCentered(canvas, static_cast<int16_t>(bar.x + 6),
                              static_cast<int16_t>(bar.y + (bar.h - 12) / 2),
                              static_cast<uint16_t>(bar.w > 12 ? bar.w - 12 : bar.w),
                              message_, false);
    }
    font.setTargetPixelSize(prevPx);
}

}  // namespace compositor

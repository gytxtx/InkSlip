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
    const int16_t maxW = static_cast<int16_t>(viewport.w - 16);
    const int16_t w = maxW > 180 ? 180 : (maxW > 40 ? maxW : viewport.w);
    const int16_t x = static_cast<int16_t>(viewport.x + (viewport.w - w) / 2);
    const int16_t y = static_cast<int16_t>(viewport.bottom() - kHeight - kBottomMargin);
    return {x, y, w, kHeight};
}

void Toast::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                   core::Rect viewport, core::Rect /*damage*/) {
    if (!active_) return;
    const core::Rect box = bounds(viewport);
    if (box.empty()) return;

    canvas.fillRoundRect(box.x, box.y, box.w, box.h, 2, true);
    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    font.drawTextCentered(canvas, static_cast<int16_t>(box.x + 6),
                          static_cast<int16_t>(box.y + 4),
                          static_cast<uint16_t>(box.w > 12 ? box.w - 12 : box.w),
                          message_, false);
    font.setTargetPixelSize(prevPx);
}

}  // namespace compositor

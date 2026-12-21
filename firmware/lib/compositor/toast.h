#pragma once

#include <cstdint>
#include "layer.h"

namespace compositor {

// L3 non-blocking Toast strip anchored near bottom-center of the viewport (GLOSSARY: Toast).
// Non-virtual value type with all-zero defaults so owning Compositor stays in .bss (ADR-0011).
class Toast final {
public:
    static constexpr int16_t kMoat = 2;
    static constexpr int16_t kHeight = 22;  // 18px inverted bar + 2px top/bottom white moat
    static constexpr int16_t kBottomMargin = 6;

    void show(const char* message, uint32_t nowMs, uint16_t durationMs = 2000u);
    void clear();

    // Returns true if toast expired on this tick (caller should invalidate previous bounds).
    bool tick(uint32_t nowMs);

    bool visible() const { return active_; }
    core::Rect bounds(core::Rect viewport) const;
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage);

private:
    bool active_ = false;
    uint32_t expireAtMs_ = 0;
    char message_[64]{};
};

}  // namespace compositor

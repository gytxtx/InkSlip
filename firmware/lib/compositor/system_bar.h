#pragma once

#include <cstdint>
#include "layer.h"

namespace compositor {

struct SystemBarState {
    char title[32]{};
    char clockText[8]{};     // e.g. "21:10"
    uint8_t batteryPct = 0u;
    bool batteryValid = false;
    bool sdMounted = false;
    bool transferActive = false;
};

// L1 global SystemBar managed by Compositor (GLOSSARY: SystemBar).
// Non-virtual value type with all-zero defaults so owning Compositor stays in .bss (ADR-0011).
class SystemBar final {
public:
    static constexpr int16_t kHeight = 18;
    static constexpr int16_t kLargeHeight = 22;

    static int16_t heightFor(core::Rect viewport) {
        return viewport.h >= 200 ? kLargeHeight : kHeight;
    }

    void setEnabled(bool enabled) { disabled_ = !enabled; }
    bool visible() const { return !disabled_; }

    // Update bar state; returns true if visual state changed and needs redraw.
    bool setState(const SystemBarState& state);
    const SystemBarState& state() const { return state_; }

    core::Rect bounds(core::Rect viewport) const {
        return {0, 0, viewport.w, heightFor(viewport)};
    }

    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage);

private:
    bool disabled_ = false;
    SystemBarState state_{};
};

}  // namespace compositor

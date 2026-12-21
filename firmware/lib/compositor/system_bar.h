#pragma once

#include <cstdint>
#include "layer.h"

namespace compositor {

struct SystemBarState {
    char title[32]{};
    char clockText[8]{};     // e.g. "21:10"
    uint8_t batteryPct = 100u;
    bool batteryValid = false;
    bool sdMounted = false;
    bool transferActive = false;
};

// L1 global SystemBar managed by Compositor (GLOSSARY: SystemBar).
class SystemBar final : public ILayer {
public:
    static constexpr int16_t kHeight = 16;

    void setEnabled(bool enabled) { enabled_ = enabled; }
    bool visible() const override { return enabled_; }

    // Update bar state; returns true if visual state changed and needs redraw.
    bool setState(const SystemBarState& state);
    const SystemBarState& state() const { return state_; }

    core::Rect bounds(core::Rect viewport) const override {
        return {0, 0, viewport.w, kHeight};
    }

    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage) override;

private:
    bool enabled_ = true;
    SystemBarState state_{};
};

}  // namespace compositor

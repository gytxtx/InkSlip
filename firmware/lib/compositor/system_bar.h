#pragma once

#include <cstdint>
#include "layer.h"
#include "config_generated.h"

namespace compositor {

// Keep only the visible value so ADC noise below display precision causes no refresh.
struct BatteryIndicator {
    uint16_t value = 0; // percentage or hundredths of a volt
    services::BatteryDisplay style{};
    bool valid = false;

    static BatteryIndicator from(bool valid, uint8_t percent, float volts, uint8_t display);
    bool operator==(const BatteryIndicator& other) const {
        return value == other.value && style == other.style && valid == other.valid;
    }
    // Right-align within the available span, returning its new right edge (12 px font).
    int16_t draw(gfx::Canvas& canvas, const gfx::FontRenderer& font, int16_t left,
                 int16_t right, int16_t textY) const;
};

enum class NetworkStatus : uint8_t { kOff, kConnecting, kSta, kAp };

struct SystemBarState {
    char title[32]{};
    char clockText[9]{};     // e.g. "21:10"
    BatteryIndicator battery{};
    bool sdMounted = false;
    NetworkStatus network{};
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

    // Shared horizontal content margin so headers, dividers, lists, and standby chrome align.
    static int16_t marginXFor(core::Rect viewport) {
        return viewport.w >= 360 ? 10 : 6;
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

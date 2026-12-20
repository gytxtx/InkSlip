#pragma once

#include <cstdint>

namespace hal {

struct Rect {
    int16_t x = 0;
    int16_t y = 0;
    int16_t w = 0;
    int16_t h = 0;

    constexpr bool empty() const { return w <= 0 || h <= 0; }
    constexpr int16_t right() const { return x + w; }
    constexpr int16_t bottom() const { return y + h; }
};

// Map logical Canvas dirty rectangle to 8-px X-aligned physical panel coordinates.
// Supports both portrait (180 deg) and landscape (270 deg CW) GDEM029A01 mappings.
constexpr Rect mapLogicalDirtyToPhysical(uint16_t fbW, uint16_t fbH, const Rect& dirty,
                                         uint16_t physW, uint16_t physH) {
    if (dirty.empty() || physW == 0 || physH == 0) return {};
    int16_t px0 = 0;
    int16_t px1 = 0;
    int16_t py0 = 0;
    int16_t py1 = 0;
    if (fbW == physW && fbH == physH) {
        // Portrait 180 deg: physX = fbW - 1 - lx, physY = fbH - 1 - ly.
        px0 = static_cast<int16_t>((static_cast<int16_t>(fbW) - dirty.right()) & ~7);
        px1 = static_cast<int16_t>(((static_cast<int16_t>(fbW) - dirty.x) + 7) & ~7);
        py0 = static_cast<int16_t>(static_cast<int16_t>(fbH) - dirty.bottom());
        py1 = static_cast<int16_t>(static_cast<int16_t>(fbH) - dirty.y);
    } else {
        // Landscape rotation 3 (270 deg CW): physX = ly, physY = fbW - 1 - lx.
        px0 = static_cast<int16_t>(dirty.y & ~7);
        px1 = static_cast<int16_t>((dirty.bottom() + 7) & ~7);
        py0 = static_cast<int16_t>(static_cast<int16_t>(fbW) - dirty.right());
        py1 = static_cast<int16_t>(static_cast<int16_t>(fbW) - dirty.x);
    }
    if (px0 < 0) px0 = 0;
    if (px1 > static_cast<int16_t>(physW)) px1 = static_cast<int16_t>(physW);
    if (py0 < 0) py0 = 0;
    if (py1 > static_cast<int16_t>(physH)) py1 = static_cast<int16_t>(physH);
    if (px1 <= px0 || py1 <= py0) return {};
    return {px0, py0, static_cast<int16_t>(px1 - px0), static_cast<int16_t>(py1 - py0)};
}

enum class RefreshMode : uint8_t {
    kNone = 0,
    kPartialRect,  // Update only dirty regions
    kPartialFull,  // Full-screen partial refresh (fast page turn)
    kFullClean,    // Full waveform clean refresh (anti-ghosting)
};

class IDisplay {
public:
    virtual ~IDisplay() = default;
    virtual void init() = 0;
    virtual void flush(const uint8_t* framebuffer, uint16_t width, uint16_t height,
                       RefreshMode mode, const Rect& dirty) = 0;
    virtual void setInverted(bool /*inverted*/) {}
    virtual void powerOff() = 0;
    virtual void hibernate() = 0;
};

}  // namespace hal

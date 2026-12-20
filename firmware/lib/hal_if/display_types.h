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
    virtual void powerOff() = 0;
    virtual void hibernate() = 0;
};

}  // namespace hal

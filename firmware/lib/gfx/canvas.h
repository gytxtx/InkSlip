#pragma once

#include <cstddef>
#include <cstdint>
#include "types.h"

namespace gfx {

// Viewport-agnostic 1-bit monochrome Canvas backed by a caller-owned framebuffer (ADR-0006).
// Bit layout: 1 bit per pixel, MSB first, 1 = white, 0 = black (matching e-paper panel RAM).
// All draw primitives obey the active clip rectangle for zero-buffer Z-Order composition (ADR-0008).
class Canvas {
public:
    Canvas() = default;
    Canvas(uint8_t* buffer, uint16_t physWidth, uint16_t physHeight) {
        attach(buffer, physWidth, physHeight);
    }

    void attach(uint8_t* buffer, uint16_t physWidth, uint16_t physHeight);

    uint16_t physWidth() const { return physW_; }
    uint16_t physHeight() const { return physH_; }
    uint16_t width() const { return portrait_ ? physH_ : physW_; }
    uint16_t height() const { return portrait_ ? physW_ : physH_; }
    core::Rect bounds() const {
        return {0, 0, static_cast<int16_t>(width()), static_cast<int16_t>(height())};
    }

    bool isPortrait() const { return portrait_; }
    void setPortrait(bool portrait);

    // Clipping for layered Compositor redraws (coordinates in current logical orientation).
    void setClip(core::Rect clip);
    void resetClip();
    core::Rect clipRect() const { return clip_; }

    uint8_t* data() { return buf_; }
    const uint8_t* data() const { return buf_; }
    size_t bufferBytes() const {
        return static_cast<size_t>((physW_ + 7u) / 8u) * static_cast<size_t>(physH_);
    }

    // Clear entire framebuffer (ignores clip) or fill clipped rect.
    void clear(bool white = true);

    void setPixel(int16_t x, int16_t y, bool black = true);
    bool getPixel(int16_t x, int16_t y) const;

    void drawHLine(int16_t x, int16_t y, int16_t len, bool black = true);
    void drawVLine(int16_t x, int16_t y, int16_t len, bool black = true);
    void drawDottedHLine(int16_t x, int16_t y, int16_t len, int16_t step = 2, bool black = true);
    void drawDottedVLine(int16_t x, int16_t y, int16_t len, int16_t step = 2, bool black = true);
    void drawRect(int16_t x, int16_t y, int16_t w, int16_t h, bool black = true);
    void drawRect(core::Rect r, bool black = true) { drawRect(r.x, r.y, r.w, r.h, black); }
    void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, bool black = true);
    void fillRect(core::Rect r, bool black = true) { fillRect(r.x, r.y, r.w, r.h, black); }
    void invertRect(int16_t x, int16_t y, int16_t w, int16_t h);
    void invertRect(core::Rect r) { invertRect(r.x, r.y, r.w, r.h); }

    void drawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, bool black = true);
    void fillRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, bool black = true);

    // 4x4 ordered Bayer halftone fill (density 0=all white .. 16=all black).
    void fillHalftone(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t density);
    void fillHalftone(core::Rect r, uint8_t density) { fillHalftone(r.x, r.y, r.w, r.h, density); }

    // 1-bit MSB-first monochrome bitmap blitters (set bit = ink pixel).
    void drawBitmap1Bpp(int16_t x, int16_t y, const uint8_t* bitmap,
                        uint16_t bw, uint16_t bh, bool black = true);
    void drawBitmap1BppProgmem(int16_t x, int16_t y, const uint8_t* bitmap,
                               uint16_t bw, uint16_t bh, bool black = true);
    void drawBitmap1BppScaled(int16_t x, int16_t y, const uint8_t* bitmap,
                              uint16_t srcW, uint16_t srcH,
                              int16_t dstW, int16_t dstH, bool black = true);

private:
    bool mapToPhysical(int16_t lx, int16_t ly, uint16_t& px, uint16_t& py) const;

    uint8_t* buf_ = nullptr;
    uint16_t physW_ = 0;
    uint16_t physH_ = 0;
    uint16_t rowBytes_ = 0;
    bool portrait_ = false;
    core::Rect clip_{};
};

// Zero-initialized static framebuffer wrapper (.bss-safe per ADR-0011).
template <uint16_t PhysWidth, uint16_t PhysHeight>
struct StaticFramebuffer {
    static constexpr uint16_t kWidth = PhysWidth;
    static constexpr uint16_t kHeight = PhysHeight;
    static constexpr size_t kBytes =
        static_cast<size_t>((PhysWidth + 7u) / 8u) * static_cast<size_t>(PhysHeight);

    uint8_t bytes[kBytes];

    Canvas makeCanvas() { return Canvas(bytes, PhysWidth, PhysHeight); }
};

}  // namespace gfx

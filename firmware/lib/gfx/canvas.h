#pragma once

#include <cstddef>
#include <cstdint>
#include "display_types.h"

namespace gfx {

enum class FillPattern : uint8_t {
    kWhite = 0,
    kLightGray = 1,   // 25% ordered halftone (4x4 Bayer)
    kMediumGray = 2,  // 50% checkerboard halftone
    kDarkGray = 3,    // 75% ordered halftone
    kBlack = 4,
};

// 1-bit monochrome framebuffer for 296 x 128 landscape display.
// Memory footprint: 296 * 128 / 8 = 4,736 bytes (zero dynamic allocation).
// Bit semantics: 1 = white (paper), 0 = black (ink).
class Canvas {
public:
    static constexpr uint16_t kWidth      = 296;
    static constexpr uint16_t kHeight     = 128;
    static constexpr uint16_t kRowBytes   = (kWidth + 7) / 8;  // 37 bytes/row
    static constexpr size_t   kBufferSize = kRowBytes * kHeight;  // 4736 bytes

    Canvas();

    void setPortrait(bool portrait);
    bool isPortrait() const { return portrait_; }
    uint16_t width() const { return portrait_ ? kHeight : kWidth; }
    uint16_t height() const { return portrait_ ? kWidth : kHeight; }
    uint16_t rowBytes() const { return static_cast<uint16_t>((width() + 7u) >> 3); }

    void clear(bool white = true);
    void setPixel(int16_t x, int16_t y, bool black);
    bool getPixel(int16_t x, int16_t y) const;

    void drawHLine(int16_t x, int16_t y, int16_t len, bool black = true);
    void drawVLine(int16_t x, int16_t y, int16_t len, bool black = true);
    void drawDottedHLine(int16_t x, int16_t y, int16_t len, uint8_t step = 2, bool black = true);
    void drawDottedVLine(int16_t x, int16_t y, int16_t len, uint8_t step = 2, bool black = true);
    void drawRect(int16_t x, int16_t y, int16_t w, int16_t h, bool black = true);
    void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, bool black = true);
    void fillRectPattern(int16_t x, int16_t y, int16_t w, int16_t h, FillPattern pattern);
    void invertRect(int16_t x, int16_t y, int16_t w, int16_t h);
    void blitRaw1Bpp(const uint8_t* data, size_t len);

    // Draw 1-bit MSB-first monochrome bitmap (bit 1 = foreground ink).
    void drawBitmap1Bpp(int16_t x, int16_t y, const uint8_t* bitmap,
                        int16_t w, int16_t h, bool black = true);
    void drawBitmap1BppProgmem(int16_t x, int16_t y, const uint8_t* bitmap,
                               int16_t w, int16_t h, bool black = true);
    void drawBitmap1BppScaled(int16_t x, int16_t y, const uint8_t* bitmap,
                              int16_t srcW, int16_t srcH,
                              int16_t dstW, int16_t dstH, bool black = true);

    const uint8_t* data() const { return buffer_; }
    uint8_t* mutableBuffer() { return buffer_; }
    size_t size() const { return kBufferSize; }

    bool isDirty() const { return !dirty_.empty(); }
    // Returns 8-pixel aligned bounding box suitable for SSD1608/IL3820 partial window.
    hal::Rect dirtyRectAligned() const;
    hal::Rect dirtyRectRaw() const { return dirty_; }
    void markFullDirty() { dirty_ = {0, 0, static_cast<int16_t>(width()), static_cast<int16_t>(height())}; }
    void clearDirty() { dirty_ = {}; }

private:
    void markDirty(int16_t x, int16_t y, int16_t w, int16_t h);

    uint8_t buffer_[kBufferSize];
    hal::Rect dirty_{};
    bool portrait_ = false;
};

}  // namespace gfx

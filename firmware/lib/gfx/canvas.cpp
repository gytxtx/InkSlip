#include "canvas.h"

#include <algorithm>
#include <cstring>
#if defined(FIRMWARE_TARGET_ESP8266)
#include <pgmspace.h>
#define CANVAS_READ_PGM_BYTE(ptr) pgm_read_byte(ptr)
#else
#define CANVAS_READ_PGM_BYTE(ptr) (*(ptr))
#endif

namespace gfx {

Canvas::Canvas() {
    clear(true);
}

void Canvas::setPortrait(bool portrait) {
    if (portrait_ != portrait) {
        portrait_ = portrait;
        dirty_ = {};
    }
}

void Canvas::clear(bool white) {
    std::memset(buffer_, white ? 0xFF : 0x00, kBufferSize);
    dirty_ = {0, 0, static_cast<int16_t>(width()), static_cast<int16_t>(height())};
}

void Canvas::setPixel(int16_t x, int16_t y, bool black) {
    const int16_t w = static_cast<int16_t>(width());
    const int16_t h = static_cast<int16_t>(height());
    if (x < 0 || y < 0 || x >= w || y >= h) {
        return;
    }
    const size_t idx = static_cast<size_t>(y) * rowBytes() + static_cast<size_t>(x >> 3);
    const uint8_t mask = static_cast<uint8_t>(0x80u >> (x & 7));
    if (black) {
        buffer_[idx] &= static_cast<uint8_t>(~mask);
    } else {
        buffer_[idx] |= mask;
    }
    markDirty(x, y, 1, 1);
}

bool Canvas::getPixel(int16_t x, int16_t y) const {
    const int16_t w = static_cast<int16_t>(width());
    const int16_t h = static_cast<int16_t>(height());
    if (x < 0 || y < 0 || x >= w || y >= h) {
        return false;
    }
    const size_t idx = static_cast<size_t>(y) * rowBytes() + static_cast<size_t>(x >> 3);
    const uint8_t mask = static_cast<uint8_t>(0x80u >> (x & 7));
    return (buffer_[idx] & mask) == 0;  // true = black ink
}

void Canvas::drawHLine(int16_t x, int16_t y, int16_t len, bool black) {
    const int16_t w = static_cast<int16_t>(width());
    const int16_t h = static_cast<int16_t>(height());
    if (len <= 0 || y < 0 || y >= h) {
        return;
    }
    const int16_t x0 = std::max<int16_t>(0, x);
    const int16_t x1 = std::min<int16_t>(w, static_cast<int16_t>(x + len));
    if (x0 >= x1) {
        return;
    }
    const size_t rb = rowBytes();
    for (int16_t cx = x0; cx < x1; ++cx) {
        const size_t idx = static_cast<size_t>(y) * rb + static_cast<size_t>(cx >> 3);
        const uint8_t mask = static_cast<uint8_t>(0x80u >> (cx & 7));
        if (black) {
            buffer_[idx] &= static_cast<uint8_t>(~mask);
        } else {
            buffer_[idx] |= mask;
        }
    }
    markDirty(x0, y, static_cast<int16_t>(x1 - x0), 1);
}

void Canvas::drawVLine(int16_t x, int16_t y, int16_t len, bool black) {
    const int16_t w = static_cast<int16_t>(width());
    const int16_t h = static_cast<int16_t>(height());
    if (len <= 0 || x < 0 || x >= w) {
        return;
    }
    const int16_t y0 = std::max<int16_t>(0, y);
    const int16_t y1 = std::min<int16_t>(h, static_cast<int16_t>(y + len));
    if (y0 >= y1) {
        return;
    }
    const uint8_t mask = static_cast<uint8_t>(0x80u >> (x & 7));
    const size_t col = static_cast<size_t>(x >> 3);
    const size_t rb = rowBytes();
    for (int16_t cy = y0; cy < y1; ++cy) {
        const size_t idx = static_cast<size_t>(cy) * rb + col;
        if (black) {
            buffer_[idx] &= static_cast<uint8_t>(~mask);
        } else {
            buffer_[idx] |= mask;
        }
    }
    markDirty(x, y0, 1, static_cast<int16_t>(y1 - y0));
}

void Canvas::drawDottedHLine(int16_t x, int16_t y, int16_t len, uint8_t step, bool black) {
    if (len <= 0 || step == 0) return;
    for (int16_t i = 0; i < len; i = static_cast<int16_t>(i + step)) {
        setPixel(static_cast<int16_t>(x + i), y, black);
    }
}

void Canvas::drawDottedVLine(int16_t x, int16_t y, int16_t len, uint8_t step, bool black) {
    if (len <= 0 || step == 0) return;
    for (int16_t i = 0; i < len; i = static_cast<int16_t>(i + step)) {
        setPixel(x, static_cast<int16_t>(y + i), black);
    }
}

void Canvas::drawRect(int16_t x, int16_t y, int16_t w, int16_t h, bool black) {
    if (w <= 0 || h <= 0) {
        return;
    }
    drawHLine(x, y, w, black);
    if (h > 1) {
        drawHLine(x, static_cast<int16_t>(y + h - 1), w, black);
    }
    if (h > 2) {
        drawVLine(x, static_cast<int16_t>(y + 1), static_cast<int16_t>(h - 2), black);
        if (w > 1) {
            drawVLine(static_cast<int16_t>(x + w - 1), static_cast<int16_t>(y + 1),
                      static_cast<int16_t>(h - 2), black);
        }
    }
}

void Canvas::fillRect(int16_t x, int16_t y, int16_t w, int16_t h, bool black) {
    if (w <= 0 || h <= 0) {
        return;
    }
    const int16_t cw = static_cast<int16_t>(width());
    const int16_t ch = static_cast<int16_t>(height());
    const int16_t x0 = std::max<int16_t>(0, x);
    const int16_t y0 = std::max<int16_t>(0, y);
    const int16_t x1 = std::min<int16_t>(cw, static_cast<int16_t>(x + w));
    const int16_t y1 = std::min<int16_t>(ch, static_cast<int16_t>(y + h));
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    const size_t rb = rowBytes();
    for (int16_t cy = y0; cy < y1; ++cy) {
        for (int16_t cx = x0; cx < x1; ++cx) {
            const size_t idx = static_cast<size_t>(cy) * rb + static_cast<size_t>(cx >> 3);
            const uint8_t mask = static_cast<uint8_t>(0x80u >> (cx & 7));
            if (black) {
                buffer_[idx] &= static_cast<uint8_t>(~mask);
            } else {
                buffer_[idx] |= mask;
            }
        }
    }
    markDirty(x0, y0, static_cast<int16_t>(x1 - x0), static_cast<int16_t>(y1 - y0));
}

void Canvas::invertRect(int16_t x, int16_t y, int16_t w, int16_t h) {
    if (w <= 0 || h <= 0) {
        return;
    }
    const int16_t cw = static_cast<int16_t>(width());
    const int16_t ch = static_cast<int16_t>(height());
    const int16_t x0 = std::max<int16_t>(0, x);
    const int16_t y0 = std::max<int16_t>(0, y);
    const int16_t x1 = std::min<int16_t>(cw, static_cast<int16_t>(x + w));
    const int16_t y1 = std::min<int16_t>(ch, static_cast<int16_t>(y + h));
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    const size_t rb = rowBytes();
    for (int16_t cy = y0; cy < y1; ++cy) {
        for (int16_t cx = x0; cx < x1; ++cx) {
            const size_t idx = static_cast<size_t>(cy) * rb + static_cast<size_t>(cx >> 3);
            const uint8_t mask = static_cast<uint8_t>(0x80u >> (cx & 7));
            buffer_[idx] ^= mask;
        }
    }
    markDirty(x0, y0, static_cast<int16_t>(x1 - x0), static_cast<int16_t>(y1 - y0));
}

void Canvas::drawBitmap1Bpp(int16_t x, int16_t y, const uint8_t* bitmap,
                            int16_t w, int16_t h, bool black) {
    if (!bitmap || w <= 0 || h <= 0) {
        return;
    }
    const int16_t ch = static_cast<int16_t>(height());
    const int16_t srcRowBytes = static_cast<int16_t>((w + 7) / 8);
    for (int16_t row = 0; row < h; ++row) {
        const int16_t dy = static_cast<int16_t>(y + row);
        if (dy < 0 || dy >= ch) {
            continue;
        }
        for (int16_t col = 0; col < w; ++col) {
            const uint8_t b = bitmap[row * srcRowBytes + (col >> 3)];
            if (b & (0x80u >> (col & 7))) {
                setPixel(static_cast<int16_t>(x + col), dy, black);
            }
        }
    }
}

void Canvas::drawBitmap1BppProgmem(int16_t x, int16_t y, const uint8_t* bitmap,
                                   int16_t w, int16_t h, bool black) {
    if (!bitmap || w <= 0 || h <= 0) {
        return;
    }
    const int16_t ch = static_cast<int16_t>(height());
    const int16_t srcRowBytes = static_cast<int16_t>((w + 7) / 8);
    for (int16_t row = 0; row < h; ++row) {
        const int16_t dy = static_cast<int16_t>(y + row);
        if (dy < 0 || dy >= ch) {
            continue;
        }
        for (int16_t col = 0; col < w; ++col) {
            const uint8_t b = CANVAS_READ_PGM_BYTE(bitmap + row * srcRowBytes + (col >> 3));
            if (b & (0x80u >> (col & 7))) {
                setPixel(static_cast<int16_t>(x + col), dy, black);
            }
        }
    }
}

void Canvas::drawBitmap1BppScaled(int16_t x, int16_t y, const uint8_t* bitmap,
                                  int16_t srcW, int16_t srcH,
                                  int16_t dstW, int16_t dstH, bool black) {
    if (!bitmap || srcW <= 0 || srcH <= 0 || dstW <= 0 || dstH <= 0) {
        return;
    }
    if (srcW == dstW && srcH == dstH) {
        drawBitmap1Bpp(x, y, bitmap, srcW, srcH, black);
        return;
    }
    const int16_t ch = static_cast<int16_t>(height());
    const int16_t srcRowBytes = static_cast<int16_t>((srcW + 7) / 8);
    for (int16_t row = 0; row < dstH; ++row) {
        const int16_t dy = static_cast<int16_t>(y + row);
        if (dy < 0 || dy >= ch) {
            continue;
        }
        const int16_t sy = static_cast<int16_t>((static_cast<int32_t>(row) * srcH) / dstH);
        const uint8_t* srcRow = bitmap + static_cast<size_t>(sy) * srcRowBytes;
        for (int16_t col = 0; col < dstW; ++col) {
            const int16_t sx = static_cast<int16_t>((static_cast<int32_t>(col) * srcW) / dstW);
            if (srcRow[sx >> 3] & (0x80u >> (sx & 7))) {
                setPixel(static_cast<int16_t>(x + col), dy, black);
            }
        }
    }
}

hal::Rect Canvas::dirtyRectAligned() const {
    if (dirty_.empty()) {
        return {};
    }
    const int16_t x0 = static_cast<int16_t>(dirty_.x & ~7);
    const int16_t x1 = std::min<int16_t>(
        static_cast<int16_t>(width()),
        static_cast<int16_t>((dirty_.right() + 7) & ~7));
    const int16_t y0 = static_cast<int16_t>(dirty_.y & ~7);
    const int16_t y1 = std::min<int16_t>(
        static_cast<int16_t>(height()),
        static_cast<int16_t>((dirty_.bottom() + 7) & ~7));
    return {x0, y0, static_cast<int16_t>(x1 - x0), static_cast<int16_t>(y1 - y0)};
}

void Canvas::markDirty(int16_t x, int16_t y, int16_t w, int16_t h) {
    if (w <= 0 || h <= 0) {
        return;
    }
    if (dirty_.empty()) {
        dirty_ = {x, y, w, h};
        return;
    }
    const int16_t x0 = std::min<int16_t>(dirty_.x, x);
    const int16_t y0 = std::min<int16_t>(dirty_.y, y);
    const int16_t x1 = std::max<int16_t>(dirty_.right(), static_cast<int16_t>(x + w));
    const int16_t y1 = std::max<int16_t>(dirty_.bottom(), static_cast<int16_t>(y + h));
    dirty_ = {x0, y0, static_cast<int16_t>(x1 - x0), static_cast<int16_t>(y1 - y0)};
}

}  // namespace gfx

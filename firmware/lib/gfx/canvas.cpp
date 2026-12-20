#include "canvas.h"

#include <algorithm>
#include <cstring>
#include "progmem.h"
#define CANVAS_READ_PGM_BYTE(ptr) INKSLIP_PGM_READ_U8((ptr))

namespace gfx {

namespace {

inline void applyMask(uint8_t& cell, uint8_t mask, bool black) {
    if (black) {
        cell &= static_cast<uint8_t>(~mask);
    } else {
        cell |= mask;
    }
}

// Rasterize an 8-pixel-aligned byte span on one row without per-pixel overhead.
void fillSpan(uint8_t* row, int16_t x0, int16_t x1, bool black) {
    if (x0 >= x1) {
        return;
    }
    const int16_t b0 = static_cast<int16_t>(x0 >> 3);
    const int16_t b1 = static_cast<int16_t>((x1 - 1) >> 3);
    const uint8_t firstMask = static_cast<uint8_t>(0xFFu >> (x0 & 7));
    const uint8_t lastMask = static_cast<uint8_t>(0xFFu << (7 - ((x1 - 1) & 7)));
    if (b0 == b1) {
        applyMask(row[b0], static_cast<uint8_t>(firstMask & lastMask), black);
        return;
    }
    applyMask(row[b0], firstMask, black);
    const size_t interior = static_cast<size_t>(b1 - b0 - 1);
    if (interior > 0u) {
        std::memset(row + b0 + 1, black ? 0x00 : 0xFF, interior);
    }
    applyMask(row[b1], lastMask, black);
}

void invertSpan(uint8_t* row, int16_t x0, int16_t x1) {
    if (x0 >= x1) {
        return;
    }
    const int16_t b0 = static_cast<int16_t>(x0 >> 3);
    const int16_t b1 = static_cast<int16_t>((x1 - 1) >> 3);
    const uint8_t firstMask = static_cast<uint8_t>(0xFFu >> (x0 & 7));
    const uint8_t lastMask = static_cast<uint8_t>(0xFFu << (7 - ((x1 - 1) & 7)));
    if (b0 == b1) {
        row[b0] ^= static_cast<uint8_t>(firstMask & lastMask);
        return;
    }
    row[b0] ^= firstMask;
    for (int16_t b = static_cast<int16_t>(b0 + 1); b < b1; ++b) {
        row[b] ^= 0xFFu;
    }
    row[b1] ^= lastMask;
}

template <bool kProgmem>
inline uint8_t readBitmapByte(const uint8_t* ptr) {
    if constexpr (kProgmem) {
        return CANVAS_READ_PGM_BYTE(ptr);
    } else {
        return *ptr;
    }
}

// Clip and blit a 1-bit MSB-first source bitmap into the framebuffer a destination byte at
// a time. Returns the clipped dirty rectangle (empty if fully off-screen).
template <bool kProgmem>
hal::Rect blitBitmap1Bpp(uint8_t* buf, uint16_t rowBytes, uint16_t canvasW, uint16_t canvasH,
                         int16_t x, int16_t y, const uint8_t* bitmap,
                         int16_t w, int16_t h, bool black) {
    const int32_t rx = static_cast<int32_t>(x);
    const int32_t ry = static_cast<int32_t>(y);
    const int32_t cx0 = std::max<int32_t>(0, rx);
    const int32_t cy0 = std::max<int32_t>(0, ry);
    const int32_t cx1 = std::min<int32_t>(canvasW, rx + w);
    const int32_t cy1 = std::min<int32_t>(canvasH, ry + h);
    if (cx0 >= cx1 || cy0 >= cy1) {
        return {};
    }
    const int16_t dx0 = static_cast<int16_t>(cx0);
    const int16_t dx1 = static_cast<int16_t>(cx1);
    const int16_t srcRowBytes = static_cast<int16_t>((w + 7) >> 3);
    const int16_t b0 = static_cast<int16_t>(dx0 >> 3);
    const int16_t b1 = static_cast<int16_t>((dx1 - 1) >> 3);
    for (int32_t dy = cy0; dy < cy1; ++dy) {
        const uint8_t* srcRow = bitmap + static_cast<size_t>(dy - ry) * srcRowBytes;
        uint8_t* dstRow = buf + static_cast<size_t>(dy) * rowBytes;
        for (int16_t b = b0; b <= b1; ++b) {
            const int16_t lo = (b == b0) ? static_cast<int16_t>(dx0 & 7) : 0;
            const int16_t hi = (b == b1) ? static_cast<int16_t>((dx1 - 1) & 7) : 7;
            const int16_t count = static_cast<int16_t>(hi - lo + 1);
            const int32_t sc0 = static_cast<int32_t>(b) * 8 + lo - rx;
            const int32_t srcByte = sc0 >> 3;
            const int16_t srcBit = static_cast<int16_t>(sc0 & 7);
            const uint16_t pair =
                static_cast<uint16_t>((static_cast<uint16_t>(readBitmapByte<kProgmem>(srcRow + srcByte)) << 8) |
                                      ((srcByte + 1 < srcRowBytes)
                                           ? readBitmapByte<kProgmem>(srcRow + srcByte + 1)
                                           : 0u));
            uint8_t bits = static_cast<uint8_t>((static_cast<uint32_t>(pair) << srcBit) >> 8);
            bits &= static_cast<uint8_t>(0xFFu << (8 - count));
            const uint8_t mask = static_cast<uint8_t>(bits >> lo);
            if (mask != 0u) {
                if (black) {
                    dstRow[b] &= static_cast<uint8_t>(~mask);
                } else {
                    dstRow[b] |= mask;
                }
            }
        }
    }
    return {dx0, static_cast<int16_t>(cy0), static_cast<int16_t>(cx1 - cx0),
            static_cast<int16_t>(cy1 - cy0)};
}

}  // namespace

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
    applyMask(buffer_[idx], mask, black);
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
    fillSpan(buffer_ + static_cast<size_t>(y) * rowBytes(), x0, x1, black);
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
    uint8_t* p = buffer_ + static_cast<size_t>(y0) * rb + col;
    for (int16_t cy = y0; cy < y1; ++cy, p += rb) {
        applyMask(*p, mask, black);
    }
    markDirty(x, y0, 1, static_cast<int16_t>(y1 - y0));
}

void Canvas::drawDottedHLine(int16_t x, int16_t y, int16_t len, uint8_t step, bool black) {
    if (len <= 0 || step == 0) return;
    const int16_t w = static_cast<int16_t>(width());
    const int16_t h = static_cast<int16_t>(height());
    if (y < 0 || y >= h) return;
    const int16_t x1 = std::min<int16_t>(w, static_cast<int16_t>(x + len));
    uint8_t* row = buffer_ + static_cast<size_t>(y) * rowBytes();
    int16_t firstX = -1;
    int16_t lastX = -1;
    // Skip dotted offsets that fall before the left clip edge.
    int32_t i = 0;
    if (x < 0) {
        const int32_t skip = (-static_cast<int32_t>(x) + step - 1) / step;
        i = skip * step;
    }
    for (; i < len; i += step) {
        const int16_t px = static_cast<int16_t>(x + i);
        if (px >= x1) break;
        if (px < 0) continue;
        const uint8_t mask = static_cast<uint8_t>(0x80u >> (px & 7));
        applyMask(row[px >> 3], mask, black);
        if (firstX < 0) firstX = px;
        lastX = px;
    }
    if (firstX >= 0) {
        markDirty(firstX, y, static_cast<int16_t>(lastX - firstX + 1), 1);
    }
}

void Canvas::drawDottedVLine(int16_t x, int16_t y, int16_t len, uint8_t step, bool black) {
    if (len <= 0 || step == 0) return;
    const int16_t w = static_cast<int16_t>(width());
    const int16_t h = static_cast<int16_t>(height());
    if (x < 0 || x >= w) return;
    const int16_t y1 = std::min<int16_t>(h, static_cast<int16_t>(y + len));
    const uint8_t mask = static_cast<uint8_t>(0x80u >> (x & 7));
    const size_t col = static_cast<size_t>(x >> 3);
    const size_t rb = rowBytes();
    int16_t firstY = -1;
    int16_t lastY = -1;
    int32_t i = 0;
    if (y < 0) {
        const int32_t skip = (-static_cast<int32_t>(y) + step - 1) / step;
        i = skip * step;
    }
    for (; i < len; i += step) {
        const int16_t py = static_cast<int16_t>(y + i);
        if (py >= y1) break;
        if (py < 0) continue;
        applyMask(buffer_[static_cast<size_t>(py) * rb + col], mask, black);
        if (firstY < 0) firstY = py;
        lastY = py;
    }
    if (firstY >= 0) {
        markDirty(x, firstY, 1, static_cast<int16_t>(lastY - firstY + 1));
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
    uint8_t* row = buffer_ + static_cast<size_t>(y0) * rb;
    for (int16_t cy = y0; cy < y1; ++cy, row += rb) {
        fillSpan(row, x0, x1, black);
    }
    markDirty(x0, y0, static_cast<int16_t>(x1 - x0), static_cast<int16_t>(y1 - y0));
}

void Canvas::fillRectPattern(int16_t x, int16_t y, int16_t w, int16_t h, FillPattern pattern) {
    if (w <= 0 || h <= 0) {
        return;
    }
    if (pattern == FillPattern::kWhite || pattern == FillPattern::kBlack) {
        fillRect(x, y, w, h, pattern == FillPattern::kBlack);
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
    // 4x4 Bayer threshold matrix (0..15): crisp, flicker-free e-ink halftone.
    static constexpr uint8_t kBayer4[4][4] = {
        { 0,  8,  2, 10},
        {12,  4, 14,  6},
        { 3, 11,  1,  9},
        {15,  7, 13,  5},
    };
    const uint8_t thresh = (pattern == FillPattern::kLightGray) ? 4u
                         : (pattern == FillPattern::kMediumGray) ? 8u : 12u;
    const size_t rb = rowBytes();
    uint8_t* row = buffer_ + static_cast<size_t>(y0) * rb;
    for (int16_t cy = y0; cy < y1; ++cy, row += rb) {
        const uint8_t* bayerRow = kBayer4[cy & 3];
        for (int16_t cx = x0; cx < x1; ++cx) {
            const bool black = bayerRow[cx & 3] < thresh;
            applyMask(row[cx >> 3], static_cast<uint8_t>(0x80u >> (cx & 7)), black);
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
    uint8_t* row = buffer_ + static_cast<size_t>(y0) * rb;
    for (int16_t cy = y0; cy < y1; ++cy, row += rb) {
        invertSpan(row, x0, x1);
    }
    markDirty(x0, y0, static_cast<int16_t>(x1 - x0), static_cast<int16_t>(y1 - y0));
}

void Canvas::blitRaw1Bpp(const uint8_t* data, size_t len) {
    if (!data || len == 0) return;
    const size_t n = (len < kBufferSize) ? len : kBufferSize;
    std::memcpy(buffer_, data, n);
    if (n < kBufferSize) {
        std::memset(buffer_ + n, 0xFF, kBufferSize - n);
    }
    dirty_ = {0, 0, static_cast<int16_t>(width()), static_cast<int16_t>(height())};
}

void Canvas::drawBitmap1Bpp(int16_t x, int16_t y, const uint8_t* bitmap,
                            int16_t w, int16_t h, bool black) {
    if (!bitmap || w <= 0 || h <= 0) {
        return;
    }
    const hal::Rect r = blitBitmap1Bpp<false>(
        buffer_, rowBytes(), static_cast<uint16_t>(width()), static_cast<uint16_t>(height()),
        x, y, bitmap, w, h, black);
    if (!r.empty()) {
        markDirty(r.x, r.y, r.w, r.h);
    }
}

void Canvas::drawBitmap1BppProgmem(int16_t x, int16_t y, const uint8_t* bitmap,
                                   int16_t w, int16_t h, bool black) {
    if (!bitmap || w <= 0 || h <= 0) {
        return;
    }
    const hal::Rect r = blitBitmap1Bpp<true>(
        buffer_, rowBytes(), static_cast<uint16_t>(width()), static_cast<uint16_t>(height()),
        x, y, bitmap, w, h, black);
    if (!r.empty()) {
        markDirty(r.x, r.y, r.w, r.h);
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
    const int16_t cw = static_cast<int16_t>(width());
    const int16_t ch = static_cast<int16_t>(height());
    const int32_t x0 = std::max<int32_t>(0, x);
    const int32_t y0 = std::max<int32_t>(0, y);
    const int32_t x1 = std::min<int32_t>(cw, static_cast<int32_t>(x) + dstW);
    const int32_t y1 = std::min<int32_t>(ch, static_cast<int32_t>(y) + dstH);
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    const int16_t srcRowBytes = static_cast<int16_t>((srcW + 7) / 8);
    const size_t rb = rowBytes();
    const int16_t startCol = static_cast<int16_t>(x0 - x);
    const int32_t colProd = static_cast<int32_t>(startCol) * srcW;
    int16_t sx = static_cast<int16_t>(colProd / dstW);
    int32_t sxAcc = static_cast<int32_t>(colProd % dstW);
    // Vertical sampling via DDA to avoid per-row integer division.
    const int16_t startRow = static_cast<int16_t>(y0 - y);
    const int32_t rowProd = static_cast<int32_t>(startRow) * srcH;
    int16_t sy = static_cast<int16_t>(rowProd / dstH);
    int32_t syAcc = static_cast<int32_t>(rowProd % dstH);
    for (int32_t dy = y0; dy < y1; ++dy) {
        const uint8_t* srcRow = bitmap + static_cast<size_t>(sy) * srcRowBytes;
        uint8_t* dstRow = buffer_ + static_cast<size_t>(dy) * rb;
        int16_t cxSample = sx;
        int32_t cxAcc = sxAcc;
        for (int32_t dx = x0; dx < x1; ++dx) {
            if (srcRow[cxSample >> 3] & static_cast<uint8_t>(0x80u >> (cxSample & 7))) {
                applyMask(dstRow[dx >> 3], static_cast<uint8_t>(0x80u >> (dx & 7)), black);
            }
            cxAcc += srcW;
            while (cxAcc >= dstW) {
                cxAcc -= dstW;
                ++cxSample;
            }
        }
        syAcc += srcH;
        while (syAcc >= dstH) {
            syAcc -= dstH;
            ++sy;
        }
    }
    markDirty(static_cast<int16_t>(x0), static_cast<int16_t>(y0),
              static_cast<int16_t>(x1 - x0), static_cast<int16_t>(y1 - y0));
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

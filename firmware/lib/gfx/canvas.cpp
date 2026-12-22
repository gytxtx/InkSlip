#include "canvas.h"
#include "progmem.h"

#include <cstring>

namespace gfx {

namespace {

// 4x4 ordered Bayer threshold matrix (values 0..15).
static const uint8_t kBayer4x4[4][4] INKSLIP_PROGMEM = {
    { 0u,  8u,  2u, 10u},
    {12u,  4u, 14u,  6u},
    { 3u, 11u,  1u,  9u},
    {15u,  7u, 13u,  5u},
};

// Fill/invert a physical row span [px0, px1) directly in the 1-bit MSB-first buffer.
// Bit 1 = white, 0 = black. Caller guarantees px0 >= 0, px1 <= physWidth.
inline void fillPhysicalSpan(uint8_t* row, int16_t px0, int16_t px1, bool black) {
    if (px1 <= px0) return;
    const int16_t b0 = static_cast<int16_t>(px0 >> 3);
    const int16_t b1 = static_cast<int16_t>((px1 - 1) >> 3);
    if (b0 == b1) {
        const uint8_t mask = static_cast<uint8_t>((0xFFu >> (px0 & 7)) &
                                                  (0xFFu << (7 - ((px1 - 1) & 7))));
        if (black) {
            row[b0] &= static_cast<uint8_t>(~mask);
        } else {
            row[b0] |= mask;
        }
        return;
    }
    const uint8_t firstMask = static_cast<uint8_t>(0xFFu >> (px0 & 7));
    if (black) {
        row[b0] &= static_cast<uint8_t>(~firstMask);
        if (b1 > b0 + 1) std::memset(row + b0 + 1, 0x00, static_cast<size_t>(b1 - b0 - 1));
    } else {
        row[b0] |= firstMask;
        if (b1 > b0 + 1) std::memset(row + b0 + 1, 0xFF, static_cast<size_t>(b1 - b0 - 1));
    }
    const uint8_t lastMask = static_cast<uint8_t>(0xFFu << (7 - ((px1 - 1) & 7)));
    if (black) {
        row[b1] &= static_cast<uint8_t>(~lastMask);
    } else {
        row[b1] |= lastMask;
    }
}

inline void invertPhysicalSpan(uint8_t* row, int16_t px0, int16_t px1) {
    if (px1 <= px0) return;
    const int16_t b0 = static_cast<int16_t>(px0 >> 3);
    const int16_t b1 = static_cast<int16_t>((px1 - 1) >> 3);
    if (b0 == b1) {
        const uint8_t mask = static_cast<uint8_t>((0xFFu >> (px0 & 7)) &
                                                  (0xFFu << (7 - ((px1 - 1) & 7))));
        row[b0] ^= mask;
        return;
    }
    row[b0] ^= static_cast<uint8_t>(0xFFu >> (px0 & 7));
    for (int16_t b = static_cast<int16_t>(b0 + 1); b < b1; ++b) row[b] ^= 0xFFu;
    row[b1] ^= static_cast<uint8_t>(0xFFu << (7 - ((px1 - 1) & 7)));
}

// Paint a 1-bit MSB-first source row segment [srcStart, srcStart + rowWidth) at
// logical destination pixels starting at dstLeft. Only source bits that are set are
// painted (transparent background, matching drawBitmap1Bpp).
inline void blitSourceRowLandscape(uint8_t* dstRow, int16_t dstLeft, int16_t dstRight,
                                   const uint8_t* srcRow, uint16_t srcRowBytes,
                                   int16_t srcStart, bool black) {
    int16_t pos = dstLeft;
    int16_t srcBit = srcStart;
    while (pos < dstRight && (pos & 7) != 0) {
        if ((srcRow[srcBit >> 3] & (0x80u >> (srcBit & 7))) != 0u) {
            const uint8_t mask = static_cast<uint8_t>(0x80u >> (pos & 7));
            if (black) {
                dstRow[pos >> 3] &= static_cast<uint8_t>(~mask);
            } else {
                dstRow[pos >> 3] |= mask;
            }
        }
        ++pos;
        ++srcBit;
    }
    while (static_cast<int16_t>(pos + 8) <= dstRight) {
        const int16_t srcByte = static_cast<int16_t>(srcBit >> 3);
        const uint8_t lo = srcRow[srcByte];
        const uint8_t hi = (srcByte + 1 < static_cast<int16_t>(srcRowBytes)) ? srcRow[srcByte + 1] : 0u;
        const uint8_t bits = static_cast<uint8_t>(
            (((static_cast<uint16_t>(lo) << 8) | hi) << (srcBit & 7)) >> 8);
        if (black) {
            dstRow[pos >> 3] &= static_cast<uint8_t>(~bits);
        } else {
            dstRow[pos >> 3] |= bits;
        }
        pos = static_cast<int16_t>(pos + 8);
        srcBit = static_cast<int16_t>(srcBit + 8);
    }
    while (pos < dstRight) {
        if ((srcRow[srcBit >> 3] & (0x80u >> (srcBit & 7))) != 0u) {
            const uint8_t mask = static_cast<uint8_t>(0x80u >> (pos & 7));
            if (black) {
                dstRow[pos >> 3] &= static_cast<uint8_t>(~mask);
            } else {
                dstRow[pos >> 3] |= mask;
            }
        }
        ++pos;
        ++srcBit;
    }
}

}  // namespace

void Canvas::attach(uint8_t* buffer, uint16_t physWidth, uint16_t physHeight) {
    buf_ = buffer;
    physW_ = physWidth;
    physH_ = physHeight;
    rowBytes_ = static_cast<uint16_t>((physWidth + 7u) / 8u);
    portrait_ = false;
    resetClip();
}

void Canvas::setPortrait(bool portrait) {
    if (portrait_ != portrait) {
        portrait_ = portrait;
        resetClip();
    }
}

void Canvas::setClip(core::Rect clip) {
    clip_ = clip.clampTo(static_cast<int16_t>(width()), static_cast<int16_t>(height()));
}

void Canvas::resetClip() {
    clip_ = bounds();
}

void Canvas::clear(bool white) {
    if (!buf_ || bufferBytes() == 0u) return;
    std::memset(buf_, white ? 0xFF : 0x00, bufferBytes());
}

bool Canvas::mapToPhysical(int16_t lx, int16_t ly, uint16_t& px, uint16_t& py) const {
    if (!buf_ || lx < 0 || ly < 0) return false;
    const uint16_t lw = width();
    const uint16_t lh = height();
    if (static_cast<uint16_t>(lx) >= lw || static_cast<uint16_t>(ly) >= lh) return false;
    if (!portrait_) {
        px = static_cast<uint16_t>(lx);
        py = static_cast<uint16_t>(ly);
    } else {
        // Logical portrait (physH x physW) rotates 90 deg CCW into physical landscape RAM.
        px = static_cast<uint16_t>(ly);
        py = static_cast<uint16_t>(physH_ - 1u - static_cast<uint16_t>(lx));
    }
    return px < physW_ && py < physH_;
}

void Canvas::setPixel(int16_t x, int16_t y, bool black) {
    if (x < clip_.x || x >= clip_.right() || y < clip_.y || y >= clip_.bottom()) return;
    uint16_t px = 0, py = 0;
    if (!mapToPhysical(x, y, px, py)) return;
    const size_t idx = static_cast<size_t>(py) * rowBytes_ + (px >> 3);
    const uint8_t mask = static_cast<uint8_t>(0x80u >> (px & 7u));
    if (black) {
        buf_[idx] &= static_cast<uint8_t>(~mask);
    } else {
        buf_[idx] |= mask;
    }
}

bool Canvas::getPixel(int16_t x, int16_t y) const {
    uint16_t px = 0, py = 0;
    if (!mapToPhysical(x, y, px, py)) return false;
    const size_t idx = static_cast<size_t>(py) * rowBytes_ + (px >> 3);
    const uint8_t mask = static_cast<uint8_t>(0x80u >> (px & 7u));
    return (buf_[idx] & mask) == 0u;  // true = black ink
}

void Canvas::drawHLine(int16_t x, int16_t y, int16_t len, bool black) {
    if (!buf_ || len <= 0 || y < clip_.y || y >= clip_.bottom()) return;
    const int16_t x0 = x > clip_.x ? x : clip_.x;
    const int16_t x1 = static_cast<int16_t>(x + len) < clip_.right()
                           ? static_cast<int16_t>(x + len)
                           : clip_.right();
    if (x1 <= x0) return;
    if (!portrait_) {
        fillPhysicalSpan(buf_ + static_cast<size_t>(y) * rowBytes_, x0, x1, black);
        return;
    }
    const uint16_t px = static_cast<uint16_t>(y);
    if (px >= physW_) return;
    const uint16_t byteCol = static_cast<uint16_t>(px >> 3);
    const uint8_t mask = static_cast<uint8_t>(0x80u >> (px & 7u));
    for (int16_t cx = x0; cx < x1; ++cx) {
        const uint16_t py = static_cast<uint16_t>(physH_ - 1u - static_cast<uint16_t>(cx));
        if (py >= physH_) continue;
        uint8_t& cell = buf_[static_cast<size_t>(py) * rowBytes_ + byteCol];
        if (black) {
            cell &= static_cast<uint8_t>(~mask);
        } else {
            cell |= mask;
        }
    }
}

void Canvas::drawVLine(int16_t x, int16_t y, int16_t len, bool black) {
    if (!buf_ || len <= 0 || x < clip_.x || x >= clip_.right()) return;
    const int16_t y0 = y > clip_.y ? y : clip_.y;
    const int16_t y1 = static_cast<int16_t>(y + len) < clip_.bottom()
                           ? static_cast<int16_t>(y + len)
                           : clip_.bottom();
    if (y1 <= y0) return;
    if (portrait_) {
        const uint16_t py = static_cast<uint16_t>(physH_ - 1u - static_cast<uint16_t>(x));
        if (py >= physH_) return;
        fillPhysicalSpan(buf_ + static_cast<size_t>(py) * rowBytes_, y0, y1, black);
        return;
    }
    const uint16_t px = static_cast<uint16_t>(x);
    if (px >= physW_) return;
    const uint16_t byteCol = static_cast<uint16_t>(px >> 3);
    const uint8_t mask = static_cast<uint8_t>(0x80u >> (px & 7u));
    for (int16_t cy = y0; cy < y1; ++cy) {
        uint8_t& cell = buf_[static_cast<size_t>(cy) * rowBytes_ + byteCol];
        if (black) {
            cell &= static_cast<uint8_t>(~mask);
        } else {
            cell |= mask;
        }
    }
}

void Canvas::drawDottedHLine(int16_t x, int16_t y, int16_t len, int16_t step, bool black) {
    if (len <= 0 || y < clip_.y || y >= clip_.bottom()) return;
    if (step < 1) step = 1;
    for (int16_t offset = 0; offset < len; offset = static_cast<int16_t>(offset + step)) {
        const int16_t cx = static_cast<int16_t>(x + offset);
        if (cx >= clip_.x && cx < clip_.right()) {
            setPixel(cx, y, black);
        }
    }
}

void Canvas::drawDottedVLine(int16_t x, int16_t y, int16_t len, int16_t step, bool black) {
    if (len <= 0 || x < clip_.x || x >= clip_.right()) return;
    if (step < 1) step = 1;
    for (int16_t offset = 0; offset < len; offset = static_cast<int16_t>(offset + step)) {
        const int16_t cy = static_cast<int16_t>(y + offset);
        if (cy >= clip_.y && cy < clip_.bottom()) {
            setPixel(x, cy, black);
        }
    }
}

void Canvas::drawRect(int16_t x, int16_t y, int16_t w, int16_t h, bool black) {
    if (w <= 0 || h <= 0) return;
    drawHLine(x, y, w, black);
    if (h > 1) drawHLine(x, static_cast<int16_t>(y + h - 1), w, black);
    if (h > 2) {
        drawVLine(x, static_cast<int16_t>(y + 1), static_cast<int16_t>(h - 2), black);
        if (w > 1) {
            drawVLine(static_cast<int16_t>(x + w - 1), static_cast<int16_t>(y + 1),
                      static_cast<int16_t>(h - 2), black);
        }
    }
}

void Canvas::fillRect(int16_t x, int16_t y, int16_t w, int16_t h, bool black) {
    if (!buf_) return;
    const core::Rect r = core::Rect{x, y, w, h}.intersect(clip_);
    if (r.empty()) return;
    if (!portrait_) {
        for (int16_t cy = r.y; cy < r.bottom(); ++cy) {
            fillPhysicalSpan(buf_ + static_cast<size_t>(cy) * rowBytes_, r.x, r.right(), black);
        }
        return;
    }
    // Portrait logical x maps to a physical row; logical y is the physical x span.
    for (int16_t cx = r.x; cx < r.right(); ++cx) {
        const uint16_t py = static_cast<uint16_t>(physH_ - 1 - cx);
        fillPhysicalSpan(buf_ + static_cast<size_t>(py) * rowBytes_, r.y, r.bottom(), black);
    }
}

void Canvas::invertRect(int16_t x, int16_t y, int16_t w, int16_t h) {
    if (!buf_) return;
    const core::Rect r = core::Rect{x, y, w, h}.intersect(clip_);
    if (r.empty()) return;
    if (!portrait_) {
        for (int16_t cy = r.y; cy < r.bottom(); ++cy) {
            invertPhysicalSpan(buf_ + static_cast<size_t>(cy) * rowBytes_, r.x, r.right());
        }
        return;
    }
    for (int16_t cx = r.x; cx < r.right(); ++cx) {
        const uint16_t py = static_cast<uint16_t>(physH_ - 1 - cx);
        invertPhysicalSpan(buf_ + static_cast<size_t>(py) * rowBytes_, r.y, r.bottom());
    }
}

void Canvas::drawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, bool black) {
    if (w <= 0 || h <= 0) return;
    if (r <= 0 || w < 4 || h < 4) {
        drawRect(x, y, w, h, black);
        return;
    }
    const int16_t c = r > 2 ? 2 : r;
    drawHLine(static_cast<int16_t>(x + c), y, static_cast<int16_t>(w - 2 * c), black);
    drawHLine(static_cast<int16_t>(x + c), static_cast<int16_t>(y + h - 1),
              static_cast<int16_t>(w - 2 * c), black);
    drawVLine(x, static_cast<int16_t>(y + c), static_cast<int16_t>(h - 2 * c), black);
    drawVLine(static_cast<int16_t>(x + w - 1), static_cast<int16_t>(y + c),
              static_cast<int16_t>(h - 2 * c), black);
    if (c == 1) {
        setPixel(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1), black);
        setPixel(static_cast<int16_t>(x + w - 2), static_cast<int16_t>(y + 1), black);
        setPixel(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + h - 2), black);
        setPixel(static_cast<int16_t>(x + w - 2), static_cast<int16_t>(y + h - 2), black);
    } else {
        // Crisp 2px pixel-art corner bevels
        setPixel(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1), black);
        setPixel(static_cast<int16_t>(x + w - 2), static_cast<int16_t>(y + 1), black);
        setPixel(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + h - 2), black);
        setPixel(static_cast<int16_t>(x + w - 2), static_cast<int16_t>(y + h - 2), black);
    }
}

void Canvas::fillRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, bool black) {
    if (w <= 0 || h <= 0) return;
    if (r <= 0 || w < 4 || h < 4) {
        fillRect(x, y, w, h, black);
        return;
    }
    const int16_t c = r > 2 ? 2 : r;
    fillRect(static_cast<int16_t>(x + c), y, static_cast<int16_t>(w - 2 * c), h, black);
    fillRect(x, static_cast<int16_t>(y + c), c, static_cast<int16_t>(h - 2 * c), black);
    fillRect(static_cast<int16_t>(x + w - c), static_cast<int16_t>(y + c), c,
             static_cast<int16_t>(h - 2 * c), black);
    if (c == 2) {
        setPixel(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1), black);
        setPixel(static_cast<int16_t>(x + w - 2), static_cast<int16_t>(y + 1), black);
        setPixel(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + h - 2), black);
        setPixel(static_cast<int16_t>(x + w - 2), static_cast<int16_t>(y + h - 2), black);
    }
}

void Canvas::fillHalftone(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t density) {
    const core::Rect r = core::Rect{x, y, w, h}.intersect(clip_);
    if (r.empty()) return;
    for (int16_t cy = r.y; cy < r.bottom(); ++cy) {
        const uint8_t row = static_cast<uint8_t>(cy & 3);
        for (int16_t cx = r.x; cx < r.right(); ++cx) {
            const uint8_t thresh = INKSLIP_PGM_READ_U8(&kBayer4x4[row][cx & 3]);
            setPixel(cx, cy, density > thresh);
        }
    }
}

void Canvas::drawBitmap1Bpp(int16_t x, int16_t y, const uint8_t* bitmap,
                            uint16_t bw, uint16_t bh, bool black) {
    if (!buf_ || !bitmap || bw == 0u || bh == 0u) return;
    int32_t c0 = static_cast<int32_t>(clip_.x) - x;
    if (c0 < 0) c0 = 0;
    int32_t c1 = static_cast<int32_t>(clip_.right()) - x;
    if (c1 > static_cast<int32_t>(bw)) c1 = static_cast<int32_t>(bw);
    if (c0 >= c1) return;
    const uint16_t rb = static_cast<uint16_t>((bw + 7u) / 8u);
    for (uint16_t row = 0; row < bh; ++row) {
        const int16_t dy = static_cast<int16_t>(y + static_cast<int16_t>(row));
        if (dy < clip_.y || dy >= clip_.bottom()) continue;
        const uint8_t* src = bitmap + static_cast<size_t>(row) * rb;
        if (!portrait_) {
            blitSourceRowLandscape(buf_ + static_cast<size_t>(dy) * rowBytes_,
                                   static_cast<int16_t>(x + c0),
                                   static_cast<int16_t>(x + c1),
                                   src, rb, static_cast<int16_t>(c0), black);
        } else {
            const uint16_t px = static_cast<uint16_t>(dy);
            if (px >= physW_) continue;
            const uint16_t byteCol = static_cast<uint16_t>(px >> 3);
            const uint8_t mask = static_cast<uint8_t>(0x80u >> (px & 7u));
            for (int32_t c = c0; c < c1; ++c) {
                if ((src[c >> 3] & (0x80u >> (c & 7))) == 0u) continue;
                const uint16_t py = static_cast<uint16_t>(
                    physH_ - 1 - static_cast<uint16_t>(x + c));
                if (py >= physH_) continue;
                uint8_t& cell = buf_[static_cast<size_t>(py) * rowBytes_ + byteCol];
                if (black) {
                    cell &= static_cast<uint8_t>(~mask);
                } else {
                    cell |= mask;
                }
            }
        }
    }
}

void Canvas::drawBitmap1BppProgmem(int16_t x, int16_t y, const uint8_t* bitmap,
                                   uint16_t bw, uint16_t bh, bool black) {
    if (!buf_ || !bitmap || bw == 0u || bh == 0u) return;
    int32_t c0 = static_cast<int32_t>(clip_.x) - x;
    if (c0 < 0) c0 = 0;
    int32_t c1 = static_cast<int32_t>(clip_.right()) - x;
    if (c1 > static_cast<int32_t>(bw)) c1 = static_cast<int32_t>(bw);
    if (c0 >= c1) return;
    const uint16_t rb = static_cast<uint16_t>((bw + 7u) / 8u);
    // Copy one source row at a time from Flash so each byte is read once per row
    // instead of once per pixel (PROGMEM byte reads are slow on ESP8266).
    uint8_t rowBuf[32];
    const bool cacheRow = rb <= sizeof(rowBuf);
    for (uint16_t row = 0; row < bh; ++row) {
        const int16_t dy = static_cast<int16_t>(y + static_cast<int16_t>(row));
        if (dy < clip_.y || dy >= clip_.bottom()) continue;
        const uint8_t* src = bitmap + static_cast<size_t>(row) * rb;
        if (cacheRow) {
            INKSLIP_PGM_MEMCPY(rowBuf, src, rb);
            src = rowBuf;
        }
        if (!portrait_) {
            if (cacheRow) {
                blitSourceRowLandscape(buf_ + static_cast<size_t>(dy) * rowBytes_,
                                       static_cast<int16_t>(x + c0),
                                       static_cast<int16_t>(x + c1),
                                       src, rb, static_cast<int16_t>(c0), black);
            } else {
                uint8_t* dstRow = buf_ + static_cast<size_t>(dy) * rowBytes_;
                for (int32_t c = c0; c < c1; ++c) {
                    const uint8_t bit = INKSLIP_PGM_READ_U8(src + (c >> 3));
                    if ((bit & (0x80u >> (c & 7))) == 0u) continue;
                    const int16_t pos = static_cast<int16_t>(x + c);
                    const uint8_t mask = static_cast<uint8_t>(0x80u >> (pos & 7));
                    if (black) {
                        dstRow[pos >> 3] &= static_cast<uint8_t>(~mask);
                    } else {
                        dstRow[pos >> 3] |= mask;
                    }
                }
            }
        } else {
            const uint16_t px = static_cast<uint16_t>(dy);
            if (px >= physW_) continue;
            const uint16_t byteCol = static_cast<uint16_t>(px >> 3);
            const uint8_t mask = static_cast<uint8_t>(0x80u >> (px & 7u));
            for (int32_t c = c0; c < c1; ++c) {
                const uint8_t bit = cacheRow ? src[c >> 3] : INKSLIP_PGM_READ_U8(src + (c >> 3));
                if ((bit & (0x80u >> (c & 7))) == 0u) continue;
                const uint16_t py = static_cast<uint16_t>(
                    physH_ - 1 - static_cast<uint16_t>(x + c));
                if (py >= physH_) continue;
                uint8_t& cell = buf_[static_cast<size_t>(py) * rowBytes_ + byteCol];
                if (black) {
                    cell &= static_cast<uint8_t>(~mask);
                } else {
                    cell |= mask;
                }
            }
        }
    }
}

void Canvas::drawBitmap1BppScaled(int16_t x, int16_t y, const uint8_t* bitmap,
                                  uint16_t srcW, uint16_t srcH,
                                  int16_t dstW, int16_t dstH, bool black) {
    if (!bitmap || srcW == 0u || srcH == 0u || dstW <= 0 || dstH <= 0) return;
    if (!core::Rect{x, y, dstW, dstH}.intersects(clip_)) return;
    const uint16_t rb = static_cast<uint16_t>((srcW + 7u) / 8u);
    for (int16_t dy = 0; dy < dstH; ++dy) {
        const int16_t py = static_cast<int16_t>(y + dy);
        if (py < clip_.y || py >= clip_.bottom()) continue;
        const uint16_t sy = static_cast<uint16_t>((static_cast<uint32_t>(dy) * srcH) / static_cast<uint32_t>(dstH));
        const uint8_t* src = bitmap + static_cast<size_t>(sy) * rb;
        for (int16_t dx = 0; dx < dstW; ++dx) {
            const uint16_t sx = static_cast<uint16_t>((static_cast<uint32_t>(dx) * srcW) / static_cast<uint32_t>(dstW));
            if (src[sx >> 3] & (0x80u >> (sx & 7u))) {
                setPixel(static_cast<int16_t>(x + dx), py, black);
            }
        }
    }
}

}  // namespace gfx

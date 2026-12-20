#include "font_renderer.h"

#include <cstring>
#include "utf8.h"

namespace gfx {

uint8_t FontRenderer::nativePixelSize() const {
    if (primary_) return primary_->pixelSize();
    if (fallback_) return fallback_->pixelSize();
    return 12;
}

uint8_t FontRenderer::pixelSize() const {
    return (targetPixelSize_ > 0) ? targetPixelSize_ : nativePixelSize();
}

uint8_t FontRenderer::lineHeight() const {
    const uint8_t nat = nativePixelSize();
    const uint8_t lh = primary_ ? primary_->lineHeight()
                                : (fallback_ ? fallback_->lineHeight() : 14);
    if (targetPixelSize_ == 0 || targetPixelSize_ == nat || nat == 0) {
        return lh;
    }
    return static_cast<uint8_t>((static_cast<uint16_t>(lh) * targetPixelSize_ + nat / 2) / nat);
}

bool FontRenderer::lookupGlyph(uint32_t cp, GlyphMetrics& out, uint8_t* scratch) const {
    if (primary_ && primary_->loadGlyph(cp, out, scratch, kScratchSize)) {
        return true;
    }
    if (fallback_ && fallback_->loadGlyph(cp, out, scratch, kScratchSize)) {
        return true;
    }
    return false;
}

uint8_t FontRenderer::measureCodepoint(uint32_t cp) const {
    const uint8_t nat = nativePixelSize();
    const uint8_t eff = pixelSize();
    auto scaleDim = [nat, eff](uint8_t v) -> uint8_t {
        if (eff == nat || nat == 0) return v;
        const uint16_t s = static_cast<uint16_t>((static_cast<uint16_t>(v) * eff + nat / 2) / nat);
        return (s == 0 && v > 0) ? 1u : static_cast<uint8_t>(s > 255u ? 255u : s);
    };

    uint8_t adv = 0;
    if (primary_ && primary_->measureAdvance(cp, adv)) {
        return scaleDim(adv);
    }
    uint8_t scratch[kScratchSize];
    GlyphMetrics gm{};
    if (lookupGlyph(cp, gm, scratch)) {
        return scaleDim(gm.advanceX);
    }
    // Missing glyph box width: full-width for CJK/non-ASCII, half-width for ASCII
    return (cp < 0x80u) ? static_cast<uint8_t>((eff / 2) + 1) : eff;
}

uint8_t FontRenderer::drawCodepoint(Canvas& canvas, int16_t x, int16_t y,
                                    uint32_t cp, bool black) const {
    const uint8_t nat = nativePixelSize();
    const uint8_t eff = pixelSize();
    auto scaleDim = [nat, eff](uint8_t v) -> uint8_t {
        if (eff == nat || nat == 0) return v;
        const uint16_t s = static_cast<uint16_t>((static_cast<uint16_t>(v) * eff + nat / 2) / nat);
        return (s == 0 && v > 0) ? 1u : static_cast<uint8_t>(s > 255u ? 255u : s);
    };

    uint8_t scratch[kScratchSize];
    GlyphMetrics gm{};
    if (lookupGlyph(cp, gm, scratch)) {
        if (gm.bitmap && gm.width > 0 && gm.height > 0) {
            if (eff == nat || nat == 0) {
                canvas.drawBitmap1Bpp(x, static_cast<int16_t>(y + gm.offsetY),
                                      gm.bitmap, gm.width, gm.height, black);
            } else {
                const int16_t dstW = scaleDim(gm.width);
                const int16_t dstH = scaleDim(gm.height);
                const int16_t dstOffY = static_cast<int16_t>((static_cast<int32_t>(gm.offsetY) * eff) / nat);
                canvas.drawBitmap1BppScaled(x, static_cast<int16_t>(y + dstOffY),
                                            gm.bitmap, gm.width, gm.height, dstW, dstH, black);
            }
        }
        return scaleDim(gm.advanceX);
    }

    // Crisp square missing-glyph box '□'
    const uint8_t adv = (cp < 0x80u) ? static_cast<uint8_t>((eff / 2) + 1) : eff;
    const int16_t boxW = static_cast<int16_t>((adv > 3) ? (adv - 2) : adv);
    const int16_t boxH = static_cast<int16_t>((eff > 3) ? (eff - 2) : eff);
    canvas.drawRect(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1), boxW, boxH, black);
    return adv;
}

uint16_t FontRenderer::measureText(const char* utf8, size_t len) const {
    if (!utf8 || len == 0) return 0;
    uint16_t total = 0;
    size_t pos = 0;
    while (pos < len) {
        const Utf8Result r = decodeUtf8(utf8 + pos, len - pos);
        if (r.bytesConsumed == 0) break;
        total = static_cast<uint16_t>(total + measureCodepoint(r.codepoint));
        pos += r.bytesConsumed;
    }
    return total;
}

uint16_t FontRenderer::measureText(const char* utf8) const {
    return utf8 ? measureText(utf8, std::strlen(utf8)) : 0;
}

uint16_t FontRenderer::drawText(Canvas& canvas, int16_t x, int16_t y,
                                const char* utf8, size_t len, bool black) const {
    if (!utf8 || len == 0) return 0;
    int16_t cx = x;
    size_t pos = 0;
    while (pos < len) {
        const Utf8Result r = decodeUtf8(utf8 + pos, len - pos);
        if (r.bytesConsumed == 0) break;
        cx = static_cast<int16_t>(cx + drawCodepoint(canvas, cx, y, r.codepoint, black));
        pos += r.bytesConsumed;
    }
    return static_cast<uint16_t>(cx - x);
}

uint16_t FontRenderer::drawText(Canvas& canvas, int16_t x, int16_t y,
                                const char* utf8, bool black) const {
    return utf8 ? drawText(canvas, x, y, utf8, std::strlen(utf8), black) : 0;
}

uint16_t FontRenderer::drawTextEllipsis(Canvas& canvas, int16_t x, int16_t y,
                                        uint16_t maxWidth, const char* utf8,
                                        bool black) const {
    if (!utf8) return 0;
    const size_t len = std::strlen(utf8);
    if (measureText(utf8, len) <= maxWidth) {
        return drawText(canvas, x, y, utf8, len, black);
    }

    const uint16_t dotsW = measureText("...", 3);
    if (dotsW >= maxWidth) {
        return 0;
    }
    const uint16_t limit = static_cast<uint16_t>(maxWidth - dotsW);
    size_t fitEnd = 0;
    uint16_t usedW = 0;
    size_t pos = 0;
    while (pos < len) {
        const Utf8Result r = decodeUtf8(utf8 + pos, len - pos);
        if (r.bytesConsumed == 0) break;
        const uint8_t adv = measureCodepoint(r.codepoint);
        if (static_cast<uint16_t>(usedW + adv) > limit) {
            break;
        }
        usedW = static_cast<uint16_t>(usedW + adv);
        pos += r.bytesConsumed;
        fitEnd = pos;
    }
    // Trim trailing spaces/dots before appending "..." to avoid " ..." or "...."
    while (fitEnd > 0 &&
           (utf8[fitEnd - 1] == ' ' || utf8[fitEnd - 1] == '\t' || utf8[fitEnd - 1] == '.')) {
        --fitEnd;
    }
    int16_t cx = x;
    if (fitEnd > 0) {
        cx = static_cast<int16_t>(cx + drawText(canvas, cx, y, utf8, fitEnd, black));
    }
    cx = static_cast<int16_t>(cx + drawText(canvas, cx, y, "...", 3, black));
    return static_cast<uint16_t>(cx - x);
}

}  // namespace gfx

#include "font_renderer.h"

#include <cstring>
#include "utf8.h"

namespace gfx {

namespace {

uint8_t scaleDim(uint8_t v, uint8_t srcPx, uint8_t dstPx) {
    if (dstPx == srcPx || srcPx == 0) return v;
    const uint16_t s = static_cast<uint16_t>((static_cast<uint16_t>(v) * dstPx + srcPx / 2u) / srcPx);
    return (s == 0u && v > 0u) ? 1u : static_cast<uint8_t>(s > 255u ? 255u : s);
}

bool isZeroWidthCodepoint(uint32_t cp) {
    switch (cp) {
        case 0x00ADu:  // Soft hyphen
        case 0x200Bu:  // Zero-width space
        case 0x200Cu:  // Zero-width non-joiner
        case 0x200Du:  // Zero-width joiner
        case 0x2060u:  // Word joiner
        case 0xFEFFu:  // UTF-8 BOM / zero-width no-break space
            return true;
        default:
            return false;
    }
}

uint8_t tabAdvancePx(uint8_t effPx) {
    const uint16_t wide = static_cast<uint16_t>(effPx) * 2u;
    return (wide > 255u) ? 255u : static_cast<uint8_t>(wide);
}

bool isLeadingIndentCp(uint32_t cp) {
    return cp == ' ' || cp == '\t' || cp == 0x3000u;
}

bool isStretchableGap(uint32_t prevCp, uint32_t curCp, bool hasNonAscii) {
    if (!hasNonAscii) {
        return prevCp == ' ';
    }
    return !(isAsciiWordChar(prevCp) && isAsciiWordChar(curCp));
}

}  // namespace

uint8_t FontRenderer::nativePixelSize() const {
    for (uint8_t i = 0; i < kMaxSources; ++i) {
        if (sources_[i]) return sources_[i]->pixelSize();
    }
    return 12;
}

uint8_t FontRenderer::pixelSize() const {
    return (targetPixelSize_ > 0) ? targetPixelSize_ : nativePixelSize();
}

uint8_t FontRenderer::lineHeight() const {
    const IFontSource* lead = nullptr;
    for (uint8_t i = 0; i < kMaxSources; ++i) {
        if (sources_[i]) {
            lead = sources_[i];
            break;
        }
    }
    const uint8_t nat = lead ? lead->pixelSize() : 12u;
    const uint8_t lh = lead ? lead->lineHeight() : 14u;
    if (targetPixelSize_ == 0 || targetPixelSize_ == nat || nat == 0) {
        return lh;
    }
    return static_cast<uint8_t>((static_cast<uint16_t>(lh) * targetPixelSize_ + nat / 2u) / nat);
}

bool FontRenderer::lookupGlyph(uint32_t cp, GlyphMetrics& out, uint8_t* scratch,
                               uint8_t& outSrcPx) const {
    for (uint8_t i = 0; i < kMaxSources; ++i) {
        const IFontSource* src = sources_[i];
        if (src && src->loadGlyph(cp, out, scratch, kScratchSize)) {
            outSrcPx = src->pixelSize();
            return true;
        }
    }
    return false;
}

uint8_t FontRenderer::measureCodepoint(uint32_t cp) const {
    return measureCodepoint(cp, pixelSize());
}

#if defined(__GNUC__)
__attribute__((noinline))
#endif
bool FontRenderer::measureViaLoadGlyph(const IFontSource* src, uint32_t cp, uint8_t& outAdv) {
    uint8_t scratch[kScratchSize];
    GlyphMetrics gm{};
    if (src->loadGlyph(cp, gm, scratch, kScratchSize)) {
        outAdv = gm.advanceX;
        return true;
    }
    return false;
}

uint8_t FontRenderer::measureCodepoint(uint32_t cp, uint8_t eff) const {
    if (isZeroWidthCodepoint(cp)) {
        return 0u;
    }
    if (cp == '\t') {
        return tabAdvancePx(eff);
    }

    // Fast path: ask sources in priority order for advanceX without reserving scratch stack space.
    for (uint8_t i = 0; i < kMaxSources; ++i) {
        const IFontSource* src = sources_[i];
        if (!src) continue;
        uint8_t adv = 0;
        if (src->measureAdvance(cp, adv) || measureViaLoadGlyph(src, cp, adv)) {
            return scaleDim(adv, src->pixelSize(), eff);
        }
    }
    // Missing glyph box width: full-width for CJK/non-ASCII, half-width for ASCII
    return (cp < 0x80u) ? static_cast<uint8_t>((eff / 2u) + 1u) : eff;
}

uint8_t FontRenderer::drawCodepoint(Canvas& canvas, int16_t x, int16_t y,
                                    uint32_t cp, uint8_t eff, bool black) const {
    if (isZeroWidthCodepoint(cp)) {
        return 0u;
    }
    if (cp == '\t') {
        return tabAdvancePx(eff);
    }

    uint8_t scratch[kScratchSize];
    GlyphMetrics gm{};
    uint8_t srcPx = eff;
    if (lookupGlyph(cp, gm, scratch, srcPx)) {
        if (gm.bitmap && gm.width > 0 && gm.height > 0) {
            if (eff == srcPx || srcPx == 0) {
                canvas.drawBitmap1Bpp(x, static_cast<int16_t>(y + gm.offsetY),
                                      gm.bitmap, gm.width, gm.height, black);
            } else {
                const int16_t dstW = scaleDim(gm.width, srcPx, eff);
                const int16_t dstH = scaleDim(gm.height, srcPx, eff);
                const int16_t dstOffY = static_cast<int16_t>((static_cast<int32_t>(gm.offsetY) * eff) / srcPx);
                canvas.drawBitmap1BppScaled(x, static_cast<int16_t>(y + dstOffY),
                                            gm.bitmap, gm.width, gm.height, dstW, dstH, black);
            }
        }
        return scaleDim(gm.advanceX, srcPx, eff);
    }

    // Crisp square missing-glyph box '□'
    const uint8_t adv = (cp < 0x80u) ? static_cast<uint8_t>((eff / 2u) + 1u) : eff;
    const int16_t boxW = static_cast<int16_t>((adv > 3) ? (adv - 2) : adv);
    const int16_t boxH = static_cast<int16_t>((eff > 3) ? (eff - 2) : eff);
    canvas.drawRect(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1), boxW, boxH, black);
    return adv;
}

uint16_t FontRenderer::measureText(const char* utf8, size_t len) const {
    if (!utf8 || len == 0) return 0;
    const uint8_t eff = pixelSize();
    uint16_t total = 0;
    size_t pos = 0;
    while (pos < len) {
        const Utf8Result r = decodeUtf8(utf8 + pos, len - pos);
        if (r.bytesConsumed == 0) break;
        total = static_cast<uint16_t>(total + measureCodepoint(r.codepoint, eff));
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
    const uint8_t eff = pixelSize();
    int16_t cx = x;
    size_t pos = 0;
    while (pos < len) {
        const Utf8Result r = decodeUtf8(utf8 + pos, len - pos);
        if (r.bytesConsumed == 0) break;
        cx = static_cast<int16_t>(cx + drawCodepoint(canvas, cx, y, r.codepoint, eff, black));
        pos += r.bytesConsumed;
    }
    return static_cast<uint16_t>(cx - x);
}

uint16_t FontRenderer::drawText(Canvas& canvas, int16_t x, int16_t y,
                                const char* utf8, bool black) const {
    return utf8 ? drawText(canvas, x, y, utf8, std::strlen(utf8), black) : 0;
}

uint16_t FontRenderer::drawTextJustified(Canvas& canvas, int16_t x, int16_t y,
                                         uint16_t targetWidth, const char* utf8,
                                         size_t len, bool black) const {
    if (!utf8 || len == 0) return 0;

    // Trim trailing ASCII spaces on soft-wrapped lines so the last visible word meets the right edge.
    size_t trimLen = len;
    while (trimLen > 0 && utf8[trimLen - 1] == ' ') {
        --trimLen;
    }
    if (trimLen == 0) return 0;

    const uint8_t eff = pixelSize();
    uint16_t usedW = 0;
    uint16_t asciiSpaceGaps = 0;
    uint16_t cjkGaps = 0;
    bool hasNonAscii = false;
    bool pastIndent = false;
    bool hasPrev = false;
    uint32_t prevCp = 0;

    size_t pos = 0;
    while (pos < trimLen) {
        const Utf8Result r = decodeUtf8(utf8 + pos, trimLen - pos);
        if (r.bytesConsumed == 0) break;
        usedW = static_cast<uint16_t>(usedW + measureCodepoint(r.codepoint, eff));
        if (!isZeroWidthCodepoint(r.codepoint)) {
            if (r.codepoint >= 0x80u && r.codepoint != 0x3000u) {
                hasNonAscii = true;
            }
            if (!pastIndent && !isLeadingIndentCp(r.codepoint)) {
                pastIndent = true;
            }
            if (pastIndent && hasPrev) {
                if (prevCp == ' ') {
                    ++asciiSpaceGaps;
                }
                if (!(isAsciiWordChar(prevCp) && isAsciiWordChar(r.codepoint))) {
                    ++cjkGaps;
                }
            }
            if (pastIndent) {
                hasPrev = true;
                prevCp = r.codepoint;
            }
        }
        pos += r.bytesConsumed;
    }

    const uint16_t gapCount = hasNonAscii ? cjkGaps : asciiSpaceGaps;
    if (usedW == 0u || usedW >= targetWidth || gapCount == 0u) {
        return drawText(canvas, x, y, utf8, trimLen, black);
    }

    const uint16_t slack = static_cast<uint16_t>(targetWidth - usedW);
    const uint16_t maxPerGap = hasNonAscii
                                   ? static_cast<uint16_t>((eff >= 16u) ? (eff / 4u) : 3u)
                                   : static_cast<uint16_t>((eff >= 12u) ? (eff / 2u) : 6u);
    if (static_cast<uint32_t>(slack) > static_cast<uint32_t>(gapCount) * maxPerGap) {
        return drawText(canvas, x, y, utf8, trimLen, black);
    }

    const uint16_t baseExtra = static_cast<uint16_t>(slack / gapCount);
    const uint16_t remExtra = static_cast<uint16_t>(slack % gapCount);
    uint16_t errAcc = 0;

    int16_t cx = x;
    pastIndent = false;
    hasPrev = false;
    prevCp = 0;
    pos = 0;
    while (pos < trimLen) {
        const Utf8Result r = decodeUtf8(utf8 + pos, trimLen - pos);
        if (r.bytesConsumed == 0) break;
        if (!isZeroWidthCodepoint(r.codepoint)) {
            if (!pastIndent && !isLeadingIndentCp(r.codepoint)) {
                pastIndent = true;
            }
            if (pastIndent && hasPrev && isStretchableGap(prevCp, r.codepoint, hasNonAscii)) {
                uint16_t extra = baseExtra;
                errAcc = static_cast<uint16_t>(errAcc + remExtra);
                if (errAcc >= gapCount) {
                    errAcc = static_cast<uint16_t>(errAcc - gapCount);
                    ++extra;
                }
                cx = static_cast<int16_t>(cx + static_cast<int16_t>(extra));
            }
            if (pastIndent) {
                hasPrev = true;
                prevCp = r.codepoint;
            }
        }
        cx = static_cast<int16_t>(cx + drawCodepoint(canvas, cx, y, r.codepoint, eff, black));
        pos += r.bytesConsumed;
    }
    return static_cast<uint16_t>(cx - x);
}

uint16_t FontRenderer::drawTextEllipsis(Canvas& canvas, int16_t x, int16_t y,
                                        uint16_t maxWidth, const char* utf8,
                                        bool black) const {
    if (!utf8) return 0;
    const size_t len = std::strlen(utf8);
    const uint8_t eff = pixelSize();
    const uint16_t dotsW = static_cast<uint16_t>(measureCodepoint('.', eff) * 3u);
    const bool canEllipsize = dotsW < maxWidth;
    const uint16_t limit = canEllipsize ? static_cast<uint16_t>(maxWidth - dotsW) : 0u;
    uint16_t totalW = 0;
    uint16_t fitW = 0;
    size_t fitEnd = 0;
    size_t pos = 0;
    while (pos < len) {
        const Utf8Result r = decodeUtf8(utf8 + pos, len - pos);
        if (r.bytesConsumed == 0) break;
        const uint8_t adv = measureCodepoint(r.codepoint, eff);
        totalW = static_cast<uint16_t>(totalW + adv);
        if (canEllipsize && fitEnd == pos &&
            static_cast<uint32_t>(fitW) + adv <= static_cast<uint32_t>(limit)) {
            fitW = static_cast<uint16_t>(fitW + adv);
            pos += r.bytesConsumed;
            fitEnd = pos;
            continue;
        }
        pos += r.bytesConsumed;
        if (totalW > maxWidth) {
            break;
        }
    }
    if (totalW <= maxWidth) {
        return drawText(canvas, x, y, utf8, len, black);
    }
    if (!canEllipsize) {
        return 0;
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

uint16_t FontRenderer::drawTextEllipsisKeepExt(Canvas& canvas, int16_t x, int16_t y,
                                               uint16_t maxWidth, const char* utf8,
                                               bool black) const {
    if (!utf8 || maxWidth == 0) return 0;
    const size_t len = std::strlen(utf8);
    const uint8_t eff = pixelSize();

    // Fast path: draw as-is if the full filename fits within maxWidth.
    uint16_t totalW = 0;
    size_t pos = 0;
    bool overflow = false;
    while (pos < len) {
        const Utf8Result r = decodeUtf8(utf8 + pos, len - pos);
        if (r.bytesConsumed == 0) break;
        totalW = static_cast<uint16_t>(totalW + measureCodepoint(r.codepoint, eff));
        pos += r.bytesConsumed;
        if (totalW > maxWidth) {
            overflow = true;
            break;
        }
    }
    if (!overflow) {
        return drawText(canvas, x, y, utf8, len, black);
    }

    // Locate the last '.' separating stem and extension (ignore leading/trailing dots).
    size_t dotPos = len;
    for (size_t i = len; i > 0; --i) {
        if (utf8[i - 1] == '.') {
            dotPos = i - 1;
            break;
        }
    }
    constexpr size_t kMaxExtBytes = 10;
    if (dotPos == 0 || dotPos >= len - 1) {
        return drawTextEllipsis(canvas, x, y, maxWidth, utf8, black);
    }
    const char* ext = utf8 + dotPos + 1;
    const size_t extLen = len - dotPos - 1;
    if (extLen > kMaxExtBytes) {
        return drawTextEllipsis(canvas, x, y, maxWidth, utf8, black);
    }
    for (size_t i = 0; i < extLen; ++i) {
        const char ch = ext[i];
        if (ch == '/' || ch == '\\' || ch == ' ' || ch == '\t') {
            return drawTextEllipsis(canvas, x, y, maxWidth, utf8, black);
        }
    }

    const uint16_t dotsW = static_cast<uint16_t>(measureCodepoint('.', eff) * 3u);
    const uint16_t extW = measureText(ext, extLen);
    if (static_cast<uint32_t>(dotsW) + extW >= static_cast<uint32_t>(maxWidth)) {
        return drawTextEllipsis(canvas, x, y, maxWidth, utf8, black);
    }

    const uint16_t stemLimit = static_cast<uint16_t>(maxWidth - dotsW - extW);
    uint16_t fitW = 0;
    size_t fitEnd = 0;
    pos = 0;
    while (pos < dotPos) {
        const Utf8Result r = decodeUtf8(utf8 + pos, dotPos - pos);
        if (r.bytesConsumed == 0) break;
        const uint8_t adv = measureCodepoint(r.codepoint, eff);
        if (static_cast<uint32_t>(fitW) + adv > static_cast<uint32_t>(stemLimit)) {
            break;
        }
        fitW = static_cast<uint16_t>(fitW + adv);
        pos += r.bytesConsumed;
        fitEnd = pos;
    }

    // Trim trailing spaces/dots before "..." to avoid " ...ext" or "....ext".
    while (fitEnd > 0 &&
           (utf8[fitEnd - 1] == ' ' || utf8[fitEnd - 1] == '\t' || utf8[fitEnd - 1] == '.')) {
        --fitEnd;
    }
    if (fitEnd == 0) {
        return drawTextEllipsis(canvas, x, y, maxWidth, utf8, black);
    }

    int16_t cx = x;
    cx = static_cast<int16_t>(cx + drawText(canvas, cx, y, utf8, fitEnd, black));
    cx = static_cast<int16_t>(cx + drawText(canvas, cx, y, "...", 3, black));
    cx = static_cast<int16_t>(cx + drawText(canvas, cx, y, ext, extLen, black));
    return static_cast<uint16_t>(cx - x);
}

uint16_t FontRenderer::drawTextCentered(Canvas& canvas, int16_t boxX, int16_t y, uint16_t boxW,
                                        const char* utf8, bool black) const {
    if (!utf8 || boxW == 0) return 0;
    const size_t len = std::strlen(utf8);
    const uint8_t eff = pixelSize();
    uint16_t w = 0;
    size_t pos = 0;
    bool overflow = false;
    while (pos < len) {
        const Utf8Result r = decodeUtf8(utf8 + pos, len - pos);
        if (r.bytesConsumed == 0) break;
        w = static_cast<uint16_t>(w + measureCodepoint(r.codepoint, eff));
        pos += r.bytesConsumed;
        if (w > boxW) {
            overflow = true;
            break;
        }
    }
    if (overflow) {
        return drawTextEllipsis(canvas, boxX, y, boxW, utf8, black);
    }
    const int16_t tx = static_cast<int16_t>(boxX + static_cast<int16_t>((boxW - w) / 2u));
    return drawText(canvas, tx, y, utf8, len, black);
}

}  // namespace gfx

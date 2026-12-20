#pragma once

#include <cstddef>
#include <cstdint>
#include "canvas.h"
#include "font_format.h"

namespace gfx {

// Renders UTF-8 text onto Canvas with a multi-level fallback font chain and crisp '□' missing box.
// Each matched glyph is scaled from its own source's native pixelSize to the renderer's target size.
class FontRenderer {
public:
    static constexpr size_t kScratchSize = 128;  // Supports up to 32x32 1-bit glyph
    static constexpr uint8_t kMaxSources = 4;

    FontRenderer(const IFontSource* primary,
                 const IFontSource* fallback1 = nullptr,
                 const IFontSource* fallback2 = nullptr,
                 const IFontSource* fallback3 = nullptr) {
        setChain(primary, fallback1, fallback2, fallback3);
    }

    void setChain(const IFontSource* s0,
                  const IFontSource* s1 = nullptr,
                  const IFontSource* s2 = nullptr,
                  const IFontSource* s3 = nullptr) {
        sources_[0] = s0;
        sources_[1] = s1;
        sources_[2] = s2;
        sources_[3] = s3;
    }

    void setPrimary(const IFontSource* primary) { sources_[0] = primary; }
    void setFallback(const IFontSource* fallback) { sources_[1] = fallback; }
    void setTargetPixelSize(uint8_t px) const { targetPixelSize_ = px; }
    uint8_t targetPixelSize() const { return targetPixelSize_; }
    uint8_t nativePixelSize() const;

    uint8_t pixelSize() const;
    uint8_t lineHeight() const;

    // Measure UTF-8 string width in pixels.
    uint16_t measureText(const char* utf8, size_t len) const;
    uint16_t measureText(const char* utf8) const;

    // Draw UTF-8 string at (x, y) where y is the top of the text cell. Returns total advance X.
    uint16_t drawText(Canvas& canvas, int16_t x, int16_t y, const char* utf8,
                      size_t len, bool black = true) const;
    uint16_t drawText(Canvas& canvas, int16_t x, int16_t y, const char* utf8,
                      bool black = true) const;

    // Draw UTF-8 string justified to targetWidth by distributing modest slack across gaps.
    // Falls back to left-aligned drawText when slack is zero or exceeds natural spacing limits.
    uint16_t drawTextJustified(Canvas& canvas, int16_t x, int16_t y, uint16_t targetWidth,
                               const char* utf8, size_t len, bool black = true) const;

    // Draw UTF-8 string clipped to maxWidth, appending "..." if truncated.
    uint16_t drawTextEllipsis(Canvas& canvas, int16_t x, int16_t y, uint16_t maxWidth,
                              const char* utf8, bool black = true) const;

private:
    uint8_t measureCodepoint(uint32_t cp) const;
    uint8_t drawCodepoint(Canvas& canvas, int16_t x, int16_t y, uint32_t cp, bool black) const;
    bool lookupGlyph(uint32_t cp, GlyphMetrics& out, uint8_t* scratch, uint8_t& outSrcPx) const;

    const IFontSource* sources_[kMaxSources]{};
    mutable uint8_t targetPixelSize_ = 0;  // 0 = use primary source native pixelSize
};

}  // namespace gfx

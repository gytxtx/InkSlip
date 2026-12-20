#pragma once

#include <cstddef>
#include <cstdint>
#include "canvas.h"
#include "font_format.h"

namespace gfx {

// Renders UTF-8 text onto Canvas with primary + fallback font chain and crisp '□' missing box.
class FontRenderer {
public:
    static constexpr size_t kScratchSize = 128;  // Supports up to 32x32 1-bit glyph

    FontRenderer(const IFontSource* primary, const IFontSource* fallback = nullptr)
        : primary_(primary), fallback_(fallback) {}

    void setPrimary(const IFontSource* primary) { primary_ = primary; }
    void setFallback(const IFontSource* fallback) { fallback_ = fallback; }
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

    // Draw UTF-8 string clipped to maxWidth, appending "..." if truncated.
    uint16_t drawTextEllipsis(Canvas& canvas, int16_t x, int16_t y, uint16_t maxWidth,
                              const char* utf8, bool black = true) const;

private:
    uint8_t measureCodepoint(uint32_t cp) const;
    uint8_t drawCodepoint(Canvas& canvas, int16_t x, int16_t y, uint32_t cp, bool black) const;
    bool lookupGlyph(uint32_t cp, GlyphMetrics& out, uint8_t* scratch) const;

    const IFontSource* primary_ = nullptr;
    const IFontSource* fallback_ = nullptr;
    mutable uint8_t targetPixelSize_ = 0;  // 0 = use native font pixelSize
};

}  // namespace gfx

#pragma once

#include "font_format.h"

namespace gfx {

// Ultra-compact built-in ASCII 8x8 bitmap font (U+0020..U+007E, ~760 bytes).
// Serves as zero-dependency fallback when external .rfnt fonts are unavailable.
class BuiltinAsciiFont : public IFontSource {
public:
    explicit BuiltinAsciiFont(uint8_t pixelSize = 12, uint8_t lineHeight = 14)
        : pixelSize_(pixelSize), lineHeight_(lineHeight) {}

    uint8_t pixelSize() const override { return pixelSize_; }
    uint8_t lineHeight() const override { return lineHeight_; }
    bool loadGlyph(uint32_t codepoint, GlyphMetrics& out,
                   uint8_t* scratchBuf, size_t scratchCap) const override;

private:
    uint8_t pixelSize_;
    uint8_t lineHeight_;
};

}  // namespace gfx

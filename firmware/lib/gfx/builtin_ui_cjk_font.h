#pragma once

#include "font_format.h"

namespace gfx {

// Compact built-in 12px 1-bit UI bitmap font (native ASCII + UI CJK; auto-generated at build
// time by tools/gen_builtin_fonts.py). Stored in Flash (PROGMEM) on ESP8266 for crisp 12px UI chrome.
class BuiltinUiCjkFont : public IFontSource {
public:
    explicit BuiltinUiCjkFont(uint8_t pixelSize = 12, uint8_t lineHeight = 14)
        : pixelSize_(pixelSize), lineHeight_(lineHeight) {}

    uint8_t pixelSize() const override { return pixelSize_; }
    uint8_t lineHeight() const override { return lineHeight_; }
    bool measureAdvance(uint32_t codepoint, uint8_t& outAdvance) const override;
    bool loadGlyph(uint32_t codepoint, GlyphMetrics& out,
                   uint8_t* scratchBuf, size_t scratchCap) const override;

    static uint16_t glyphCount();
    static bool isAvailable() { return glyphCount() > 0u; }

private:
    uint8_t pixelSize_;
    uint8_t lineHeight_;
};

}  // namespace gfx

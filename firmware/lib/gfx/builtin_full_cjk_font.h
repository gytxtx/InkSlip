#pragma once

#include "font_format.h"

namespace gfx {

// Built-in 16px 1-bit full CJK + ASCII bitmap font (GB2312 + Table of General Standard
// Chinese Characters + common symbols + native 16px ASCII).
// Data is generated at build time into builtin_full_cjk_font_data.inc and stored in
// Flash (PROGMEM) on ESP8266 with zero static RAM overhead.
class BuiltinFullCjkFont : public IFontSource {
public:
    explicit BuiltinFullCjkFont(uint8_t pixelSize = 16, uint8_t lineHeight = 18)
        : pixelSize_(pixelSize), lineHeight_(lineHeight) {}

    uint8_t pixelSize() const override { return pixelSize_; }
    uint8_t lineHeight() const override { return lineHeight_; }
    bool measureAdvance(uint32_t codepoint, uint8_t& outAdvance) const override;
    bool loadGlyph(uint32_t codepoint, GlyphMetrics& out,
                   uint8_t* scratchBuf, size_t scratchCap) const override;

    static uint16_t glyphCount();
    static bool isAvailable() { return glyphCount() > 0u; }
    static uint32_t dataHash();
    static uint32_t storageBytes();

private:
    uint8_t pixelSize_;
    uint8_t lineHeight_;
};

}  // namespace gfx

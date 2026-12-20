#pragma once

#include "font_format.h"

namespace gfx {

// One immutable font for both UI text and reading. Each renderer scales independently.
class BuiltinFusionFont final : public IFontSource {
public:
    static constexpr uint8_t kPixelSize = 12;
    uint8_t pixelSize() const override { return kPixelSize; }
    uint8_t lineHeight() const override { return 14; }
    bool measureAdvance(uint32_t codepoint, uint8_t& outAdvance) const override;
    bool loadGlyph(uint32_t codepoint, GlyphMetrics& out,
                   uint8_t* scratchBuf, size_t scratchCap) const override;

    static uint16_t glyphCount();
    static uint32_t dataHash();
    static uint32_t storageBytes();
};

}  // namespace gfx

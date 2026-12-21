#pragma once

#include "font_format.h"

namespace gfx {

// Embedded minimal Emergency Font (12px Fusion Pixel, printable ASCII + UI strings, ~14 KB Flash).
// Guarantees menus, prompts, and TransferMode onboarding remain legible even when /usr/fonts/ is empty.
class EmergencyFont final : public IFontSource {
public:
    static constexpr uint8_t kPixelSize = 12;
    static constexpr uint8_t kLineHeight = 14;

    uint8_t pixelSize() const override { return kPixelSize; }
    uint8_t lineHeight() const override { return kLineHeight; }
    bool measureAdvance(uint32_t codepoint, uint8_t& outAdvance) const override;
    bool loadGlyph(uint32_t codepoint, GlyphMetrics& out,
                   uint8_t* scratchBuf, size_t scratchCap) const override;

    static uint16_t glyphCount();
    static uint32_t dataHash();
    static uint32_t storageBytes();
};

}  // namespace gfx

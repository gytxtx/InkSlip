#include "builtin_ui_cjk_font.h"

#include <cstring>
#include "progmem.h"
#define UI_FONT_PROGMEM INKSLIP_PROGMEM
#define UI_FONT_MEMCPY(dst, src, n) INKSLIP_PGM_MEMCPY((dst), (src), (n))

namespace gfx {

namespace {

struct UiGlyphEntry {
    uint16_t codepoint;
    uint16_t bitmapOffset;
    uint8_t width;
    uint8_t height;
    uint8_t advanceX;
    int8_t offsetY;
};

#include "builtin_ui_cjk_font_data.inc"

bool findUiEntry(uint16_t target, UiGlyphEntry& out) {
    if (kUiGlyphCount == 0u) return false;
    uint16_t lo = 0;
    uint16_t hi = kUiGlyphCount;
    while (lo < hi) {
        const uint16_t mid = static_cast<uint16_t>(lo + ((hi - lo) >> 1));
        UiGlyphEntry entry{};
        UI_FONT_MEMCPY(&entry, &kUiGlyphs[mid], sizeof(UiGlyphEntry));
        if (entry.codepoint < target) {
            lo = static_cast<uint16_t>(mid + 1u);
        } else if (entry.codepoint > target) {
            hi = mid;
        } else {
            out = entry;
            return true;
        }
    }
    return false;
}

}  // namespace

uint16_t BuiltinUiCjkFont::glyphCount() {
    return kUiGlyphCount;
}

bool BuiltinUiCjkFont::measureAdvance(uint32_t codepoint, uint8_t& outAdvance) const {
    if (kUiGlyphCount == 0u || codepoint < 0x20u || codepoint > 0xFFFFu) {
        return false;
    }
    UiGlyphEntry entry{};
    if (!findUiEntry(static_cast<uint16_t>(codepoint), entry)) {
        return false;
    }
    outAdvance = entry.advanceX;
    return true;
}

bool BuiltinUiCjkFont::loadGlyph(uint32_t codepoint, GlyphMetrics& out,
                                 uint8_t* scratchBuf, size_t scratchCap) const {
    if (kUiGlyphCount == 0u || codepoint < 0x20u || codepoint > 0xFFFFu || !scratchBuf) {
        return false;
    }
    UiGlyphEntry entry{};
    if (!findUiEntry(static_cast<uint16_t>(codepoint), entry)) {
        return false;
    }
    const size_t rowBytes = (static_cast<size_t>(entry.width) + 7u) / 8u;
    const size_t bmpBytes = rowBytes * static_cast<size_t>(entry.height);
    if (bmpBytes > scratchCap) {
        return false;
    }
    if (bmpBytes > 0u) {
        UI_FONT_MEMCPY(scratchBuf, &kUiBitmaps[entry.bitmapOffset], bmpBytes);
    }
    out.width = entry.width;
    out.height = entry.height;
    out.advanceX = entry.advanceX;
    out.offsetY = entry.offsetY;
    out.bitmap = (bmpBytes > 0u) ? scratchBuf : nullptr;
    return true;
}

}  // namespace gfx

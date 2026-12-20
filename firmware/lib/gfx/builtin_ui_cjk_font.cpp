#include "builtin_ui_cjk_font.h"

#include <cstring>
#if defined(FIRMWARE_TARGET_ESP8266)
#include <pgmspace.h>
#define UI_FONT_PROGMEM PROGMEM
#define UI_FONT_MEMCPY(dst, src, n) memcpy_P((dst), (src), (n))
#else
#define UI_FONT_PROGMEM
#define UI_FONT_MEMCPY(dst, src, n) std::memcpy((dst), (src), (n))
#endif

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

}  // namespace

uint16_t BuiltinUiCjkFont::glyphCount() {
    return kUiGlyphCount;
}

bool BuiltinUiCjkFont::loadGlyph(uint32_t codepoint, GlyphMetrics& out,
                                 uint8_t* scratchBuf, size_t scratchCap) const {
    if (kUiGlyphCount == 0u || codepoint < 0x80u || codepoint > 0xFFFFu || !scratchBuf) {
        return false;
    }
    const uint16_t target = static_cast<uint16_t>(codepoint);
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
            const size_t rowBytes = (static_cast<size_t>(entry.width) + 7u) / 8u;
            const size_t bmpBytes = rowBytes * static_cast<size_t>(entry.height);
            if (bmpBytes > scratchCap) {
                return false;
            }
            if (bmpBytes > 0) {
                UI_FONT_MEMCPY(scratchBuf, &kUiBitmaps[entry.bitmapOffset], bmpBytes);
            }
            out.width = entry.width;
            out.height = entry.height;
            out.advanceX = entry.advanceX;
            out.offsetY = entry.offsetY;
            out.bitmap = (bmpBytes > 0) ? scratchBuf : nullptr;
            return true;
        }
    }
    return false;
}

}  // namespace gfx

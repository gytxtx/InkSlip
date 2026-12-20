#include "builtin_full_cjk_font.h"

#include <cstring>
#if defined(FIRMWARE_TARGET_ESP8266)
#include <pgmspace.h>
#define FULL_FONT_PROGMEM PROGMEM
#define FULL_FONT_MEMCPY(dst, src, n) memcpy_P((dst), (src), (n))
#define FULL_FONT_READ_U16(ptr) pgm_read_word((ptr))
#else
#define FULL_FONT_PROGMEM
#define FULL_FONT_MEMCPY(dst, src, n) std::memcpy((dst), (src), (n))
#define FULL_FONT_READ_U16(ptr) (*(ptr))
#endif

namespace gfx {

namespace {

struct FullPropEntry {
    uint16_t codepoint;
    uint32_t bitmapOffset;
    uint8_t width;
    uint8_t height;
    uint8_t advanceX;
    int8_t offsetY;
};

#include "builtin_full_cjk_font_data.inc"

bool findFixedIndex(uint16_t target, uint16_t& outIdx) {
    if (kFullFixedCount == 0u) return false;
    uint16_t lo = 0;
    uint16_t hi = kFullFixedCount;
    while (lo < hi) {
        const uint16_t mid = static_cast<uint16_t>(lo + ((hi - lo) >> 1));
        const uint16_t cp = FULL_FONT_READ_U16(&kFullFixedCps[mid]);
        if (cp < target) {
            lo = static_cast<uint16_t>(mid + 1u);
        } else if (cp > target) {
            hi = mid;
        } else {
            outIdx = mid;
            return true;
        }
    }
    return false;
}

bool findPropEntry(uint16_t target, FullPropEntry& out) {
    if (kFullPropCount == 0u) return false;
    uint16_t lo = 0;
    uint16_t hi = kFullPropCount;
    while (lo < hi) {
        const uint16_t mid = static_cast<uint16_t>(lo + ((hi - lo) >> 1));
        FullPropEntry entry{};
        FULL_FONT_MEMCPY(&entry, &kFullPropEntries[mid], sizeof(FullPropEntry));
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

uint16_t BuiltinFullCjkFont::glyphCount() {
    return static_cast<uint16_t>(kFullPropCount + kFullFixedCount);
}

uint32_t BuiltinFullCjkFont::dataHash() {
    return kFullDataHash;
}

uint32_t BuiltinFullCjkFont::storageBytes() {
    return kFullStorageBytes;
}

bool BuiltinFullCjkFont::measureAdvance(uint32_t codepoint, uint8_t& outAdvance) const {
    if (codepoint < 0x20u || codepoint > 0xFFFFu || !isAvailable()) {
        return false;
    }
    const uint16_t target = static_cast<uint16_t>(codepoint);
    uint16_t fixedIdx = 0;
    if (target >= 0x80u && findFixedIndex(target, fixedIdx)) {
        outAdvance = pixelSize_;
        return true;
    }
    FullPropEntry entry{};
    if (findPropEntry(target, entry)) {
        outAdvance = entry.advanceX;
        return true;
    }
    return false;
}

bool BuiltinFullCjkFont::loadGlyph(uint32_t codepoint, GlyphMetrics& out,
                                   uint8_t* scratchBuf, size_t scratchCap) const {
    if (codepoint < 0x20u || codepoint > 0xFFFFu || !scratchBuf || !isAvailable()) {
        return false;
    }
    const uint16_t target = static_cast<uint16_t>(codepoint);
    uint16_t fixedIdx = 0;
    if (target >= 0x80u && findFixedIndex(target, fixedIdx)) {
        if (scratchCap < 32u) {
            return false;
        }
        FULL_FONT_MEMCPY(scratchBuf, kFullFixedBitmaps[fixedIdx], 32u);
        out.width = 16u;
        out.height = 16u;
        out.advanceX = pixelSize_;
        out.offsetY = 0;
        out.bitmap = scratchBuf;
        return true;
    }

    FullPropEntry entry{};
    if (!findPropEntry(target, entry)) {
        return false;
    }
    const size_t rowBytes = (static_cast<size_t>(entry.width) + 7u) / 8u;
    const size_t bmpBytes = rowBytes * static_cast<size_t>(entry.height);
    if (bmpBytes > scratchCap) {
        return false;
    }
    if (bmpBytes > 0u) {
        FULL_FONT_MEMCPY(scratchBuf, &kFullPropBitmaps[entry.bitmapOffset], bmpBytes);
    }
    out.width = entry.width;
    out.height = entry.height;
    out.advanceX = entry.advanceX;
    out.offsetY = entry.offsetY;
    out.bitmap = (bmpBytes > 0u) ? scratchBuf : nullptr;
    return true;
}

}  // namespace gfx

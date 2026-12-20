#include "builtin_fusion_font.h"
#include "progmem.h"

namespace gfx {
namespace {

struct GlyphEntry {
    uint32_t codepoint;
    uint16_t offset;
    uint8_t width, height, advance;
    int8_t offsetY;
};

// Each set bit denotes one full-width glyph, in codepoint order.
struct GlyphBlock {
    uint16_t block;
    uint16_t first;
    uint32_t mask;
};

#include "builtin_ui_cjk_font_data.inc"
#include "builtin_full_cjk_font_data.inc"

static_assert(sizeof(kVariable) / sizeof(kVariable[0]) >= 95u, "The embedded Fusion Pixel font is required");

bool packedIndex(uint32_t cp, uint16_t& index) {
    if (cp < 0x80u || cp > 0x10FFFFu) return false;
    const uint32_t block = cp >> 5;
    size_t lo = 0, hi = sizeof(kBlocks) / sizeof(kBlocks[0]);
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        const uint16_t key = INKSLIP_PGM_READ_U16(&kBlocks[mid].block);
        if (key < block) {
            lo = mid + 1;
        } else if (key > block) {
            hi = mid;
        } else {
            const uint32_t mask = INKSLIP_PGM_READ_U32(&kBlocks[mid].mask);
            const uint32_t bit = 1u << (cp & 31u);
            if (!(mask & bit)) return false;
            index = INKSLIP_PGM_READ_U16(&kBlocks[mid].first);
            for (uint32_t lower = mask & (bit - 1u); lower; lower &= lower - 1u) ++index;
            return true;
        }
    }
    return false;
}

bool variableEntry(uint32_t cp, GlyphEntry& entry) {
    if (cp < 0x20u) return false;
    // Printable ASCII is always the first contiguous run.
    if (cp <= 0x7Eu) {
        INKSLIP_PGM_MEMCPY(&entry, &kVariable[cp - 0x20u], sizeof(entry));
        return true;
    }
    size_t lo = 95, hi = sizeof(kVariable) / sizeof(kVariable[0]);
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        const uint32_t key = INKSLIP_PGM_READ_U32(&kVariable[mid].codepoint);
        if (key < cp) {
            lo = mid + 1;
        } else if (key > cp) {
            hi = mid;
        } else {
            INKSLIP_PGM_MEMCPY(&entry, &kVariable[mid], sizeof(entry));
            return true;
        }
    }
    return false;
}

}  // namespace

uint16_t BuiltinFusionFont::glyphCount() { return kGlyphCount; }
uint32_t BuiltinFusionFont::dataHash() { return kFontHash; }
uint32_t BuiltinFusionFont::storageBytes() {
    return sizeof(kBlocks) + sizeof(kPackedBits) + sizeof(kVariable) + sizeof(kVariableBits);
}

bool BuiltinFusionFont::measureAdvance(uint32_t cp, uint8_t& advance) const {
    uint16_t index;
    if (packedIndex(cp, index)) {
        advance = kPixelSize;
        return true;
    }
    GlyphEntry entry;
    if (!variableEntry(cp, entry)) return false;
    advance = entry.advance;
    return true;
}

bool BuiltinFusionFont::loadGlyph(uint32_t cp, GlyphMetrics& out, uint8_t* buf, size_t cap) const {
    if (!buf) return false;
    uint16_t index;
    if (packedIndex(cp, index)) {
        if (cap < 24) return false;
        // Restore the blank top row and right column of a 12px cell. A row
        // spans up to three bytes in the continuous 11-bit stream.
        const uint32_t start = index * 121u;
        uint8_t packed[17];
        INKSLIP_PGM_MEMCPY(packed, kPackedBits + (start >> 3), sizeof(packed));
        buf[0] = buf[1] = 0;
        for (unsigned row = 0; row < 11; ++row) {
            const unsigned bit = (start & 7u) + row * 11;
            const uint8_t* p = packed + (bit >> 3);
            const uint32_t word = (uint32_t(p[0]) << 16) | (uint32_t(p[1]) << 8) | p[2];
            const uint16_t ink = (word >> (8u - (bit & 7u))) & 0xFFE0u;
            buf[2 + 2 * row] = static_cast<uint8_t>(ink >> 8);
            buf[3 + 2 * row] = static_cast<uint8_t>(ink);
        }
        out = {12, 12, 12, 0, buf};
        return true;
    }
    GlyphEntry entry;
    if (!variableEntry(cp, entry)) return false;
    const size_t bytes = ((entry.width + 7u) / 8u) * entry.height;
    if (cap < bytes) return false;
    if (bytes) INKSLIP_PGM_MEMCPY(buf, kVariableBits + entry.offset, bytes);
    out = {entry.width, entry.height, entry.advance, entry.offsetY, bytes ? buf : nullptr};
    return true;
}

}  // namespace gfx

#include "font_format.h"

#include <cstring>

namespace gfx {

bool MemoryRfntFont::open(const uint8_t* data, size_t size) {
    data_ = nullptr;
    size_ = 0;
    if (!data || size < sizeof(RfntHeader)) {
        return false;
    }
    std::memcpy(&header_, data, sizeof(RfntHeader));
    if (std::memcmp(header_.magic, "RFNT", 4) != 0 || header_.version != 1) {
        return false;
    }
    const size_t maxEntries = (size - sizeof(RfntHeader)) / sizeof(RfntGlyphEntry);
    if (header_.glyphCount > maxEntries) {
        return false;
    }
    data_ = data;
    size_ = size;
    return true;
}

bool MemoryRfntFont::loadGlyph(uint32_t codepoint, GlyphMetrics& out,
                               uint8_t* /*scratchBuf*/, size_t /*scratchCap*/) const {
    if (!data_ || header_.glyphCount == 0) {
        return false;
    }
    uint32_t lo = 0;
    uint32_t hi = header_.glyphCount;
    while (lo < hi) {
        const uint32_t mid = lo + ((hi - lo) >> 1);
        RfntGlyphEntry entry{};
        const size_t entryOff = sizeof(RfntHeader) + static_cast<size_t>(mid) * sizeof(RfntGlyphEntry);
        std::memcpy(&entry, data_ + entryOff, sizeof(RfntGlyphEntry));
        if (entry.codepoint < codepoint) {
            lo = mid + 1;
        } else if (entry.codepoint > codepoint) {
            hi = mid;
        } else {
            const size_t rowBytes = (static_cast<size_t>(entry.width) + 7u) / 8u;
            const size_t bmpBytes = rowBytes * static_cast<size_t>(entry.height);
            if (bmpBytes > size_ || static_cast<size_t>(entry.bitmapOffset) > size_ - bmpBytes) {
                return false;
            }
            out.width = entry.width;
            out.height = entry.height;
            out.advanceX = entry.advanceX;
            out.offsetY = entry.offsetY;
            out.bitmap = (bmpBytes > 0) ? (data_ + entry.bitmapOffset) : nullptr;
            return true;
        }
    }
    return false;
}

}  // namespace gfx

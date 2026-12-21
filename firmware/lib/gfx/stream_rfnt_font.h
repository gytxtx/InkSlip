#pragma once

#include <cstdint>
#include "font_format.h"
#include "interfaces.h"

namespace gfx {

// Streaming external .rfnt font backed by IReadStream (SD / LittleFS / PC file)
// with fixed-capacity LRU glyph cache (zero heap allocation, ~3.2 KB RAM).
class StreamRfntFont : public IFontSource {
public:
    static constexpr uint16_t kCacheSlots = 36;
    static constexpr size_t   kMaxGlyphBytes = 72;  // Supports up to 24x24 1-bit CJK glyphs (72 B)
    static constexpr uint8_t  kPunctCacheCount = 26;

    bool open(const core::IReadStream* stream);
    void close();
    bool isOpen() const { return stream_ != nullptr; }

    uint8_t pixelSize() const override { return header_.pixelSize; }
    uint8_t lineHeight() const override { return header_.lineHeight; }
    uint32_t glyphCount() const { return header_.glyphCount; }

    bool measureAdvance(uint32_t codepoint, uint8_t& outAdvance) const override;
    bool loadGlyph(uint32_t codepoint, GlyphMetrics& out,
                   uint8_t* scratchBuf, size_t scratchCap) const override;

    uint32_t cacheHits() const { return cacheHits_; }
    uint32_t cacheMisses() const { return cacheMisses_; }

private:
    struct CacheSlot {
        uint32_t codepoint = 0;
        uint16_t lastUsed = 0;
        uint8_t width = 0;
        uint8_t height = 0;
        uint8_t advanceX = 0;
        int8_t offsetY = 0;
        uint8_t bitmapLen = 0;
        bool valid = false;
        uint8_t bitmap[kMaxGlyphBytes]{};
    };

    uint16_t nextTick() const;
    bool lowerBound(uint32_t codepoint, uint32_t& loOut, RfntGlyphEntry& entryOut,
                    uint32_t loStart = 0) const;
    bool findEntry(uint32_t codepoint, RfntGlyphEntry& out) const;

    const core::IReadStream* stream_ = nullptr;
    RfntHeader header_{};
    uint8_t asciiAdv_[95]{};                // Cached advanceX for U+0020..U+007E (0 = absent)
    uint8_t punctAdv_[kPunctCacheCount]{};  // Cached exact advanceX for common CJK punctuation
    uint8_t cjkIdeographAdv_ = 0;           // Cached CJK ideograph em-width (0 = no CJK ideographs)

    mutable CacheSlot cache_[kCacheSlots]{};
    mutable uint16_t useTick_ = 0;
    mutable uint32_t cacheHits_ = 0;
    mutable uint32_t cacheMisses_ = 0;
};

}  // namespace gfx

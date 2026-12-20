#pragma once

#include <cstddef>
#include <cstdint>

namespace gfx {

// Fixed-size monochrome bitmap font binary format (.rfnt v1).
// Little-endian layout:
//   [0..15]   RfntHeader (16 bytes)
//   [16..]    RfntGlyphEntry[glyphCount] sorted by codepoint ascending (12 bytes each)
//   [bitmap]  1-bit MSB-first row-aligned bitmaps (ceil(width/8) * height bytes per glyph)
#pragma pack(push, 1)
struct RfntHeader {
    char magic[4];       // "RFNT"
    uint8_t version;     // 1
    uint8_t pixelSize;   // e.g., 12, 16, 18, 20
    uint8_t lineHeight;  // recommended line height in px
    uint8_t ascent;      // baseline offset from top in px
    uint32_t glyphCount; // number of sorted RfntGlyphEntry records
    uint32_t reserved;   // 0
};

struct RfntGlyphEntry {
    uint32_t codepoint;    // Unicode scalar value
    uint32_t bitmapOffset; // Offset from start of file
    uint8_t width;         // Glyph bitmap width in px
    uint8_t height;        // Glyph bitmap height in px
    uint8_t advanceX;      // Horizontal advance in px
    int8_t offsetY;        // Top offset from cell top in px
};
#pragma pack(pop)

static_assert(sizeof(RfntHeader) == 16, "RfntHeader must be 16 bytes");
static_assert(sizeof(RfntGlyphEntry) == 12, "RfntGlyphEntry must be 12 bytes");

struct GlyphMetrics {
    uint8_t width = 0;
    uint8_t height = 0;
    uint8_t advanceX = 0;
    int8_t offsetY = 0;
    const uint8_t* bitmap = nullptr;  // 1-bit MSB-first
};

// Abstract font source (backed by in-memory PROGMEM, SD file, or PC file).
class IFontSource {
public:
    virtual ~IFontSource() = default;
    virtual uint8_t pixelSize() const = 0;
    virtual uint8_t lineHeight() const = 0;
    virtual bool measureAdvance(uint32_t /*codepoint*/, uint8_t& /*outAdvance*/) const {
        return false;
    }
    virtual bool loadGlyph(uint32_t codepoint, GlyphMetrics& out,
                           uint8_t* scratchBuf, size_t scratchCap) const = 0;
};

// Zero-copy font source backed by a contiguous .rfnt buffer in RAM/Flash.
class MemoryRfntFont : public IFontSource {
public:
    bool open(const uint8_t* data, size_t size);
    bool isOpen() const { return data_ != nullptr; }

    uint8_t pixelSize() const override { return header_.pixelSize; }
    uint8_t lineHeight() const override { return header_.lineHeight; }
    bool loadGlyph(uint32_t codepoint, GlyphMetrics& out,
                   uint8_t* scratchBuf, size_t scratchCap) const override;

private:
    const uint8_t* data_ = nullptr;
    size_t size_ = 0;
    RfntHeader header_{};
};

}  // namespace gfx

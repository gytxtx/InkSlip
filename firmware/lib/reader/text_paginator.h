#pragma once

#include <cstdint>
#include "font_renderer.h"
#include "stream_if.h"

namespace reader {

struct LayoutConfig {
    uint16_t maxWidthPx = 272;   // 296 - 12*2 (V1.4 Plan C)
    uint8_t maxLines = 6;        // V1.4 Plan C: 6 lines
    uint8_t lineStepPx = 18;     // V1.4 Plan C: 18px baseline step
    uint8_t fontPixelSize = 16;  // Used in layout hash
    bool kinsokuEnabled = true;  // Chinese punctuation line-start/end rules
    bool keepAsciiWords = true;  // Avoid splitting English words/numbers mid-token

    uint32_t fontIdentity = 0;
    uint32_t hash() const;
};

struct LineSpan {
    uint32_t startOffset = 0;  // Byte offset in stream
    uint16_t byteLen = 0;      // Visible UTF-8 bytes (excluding trailing CR/LF)
    uint16_t pixelWidth = 0;   // Measured width in px
    bool hardBreak = false;    // Ended by explicit newline or EOF
};

struct PageLayout {
    static constexpr uint8_t kMaxLinesCap = 24;

    uint32_t startOffset = 0;
    uint32_t nextOffset = 0;
    uint8_t lineCount = 0;
    bool reachedEof = false;
    bool readError = false;
    LineSpan lines[kMaxLinesCap]{};
};

// Streaming UTF-8 text paginator with fixed 256-byte read window (zero heap allocation).
class TextPaginator {
public:
    TextPaginator(const gfx::FontRenderer& font, LayoutConfig cfg = {});

    void setConfig(LayoutConfig cfg) { cfg_ = cfg; }
    const LayoutConfig& config() const { return cfg_; }

    // Layout a single page starting at startOffset. Guarantees nextOffset > startOffset when not EOF.
    PageLayout layoutPage(const hal::IReadStream& stream, uint32_t startOffset) const;

    static bool isForbiddenLineStart(uint32_t cp);
    static bool isForbiddenLineEnd(uint32_t cp);
    static bool isAsciiWordChar(uint32_t cp);

private:
    struct Token {
        uint16_t relOffset;  // Byte offset relative to lineStart
        uint8_t len;         // UTF-8 byte length (1..4)
        uint8_t widthPx;     // Measured advance width in px
        uint8_t flags;       // bit 0: forbiddenLineEnd, bit 1: asciiWordChar
    };

    const gfx::FontRenderer& font_;
    LayoutConfig cfg_{};
};

}  // namespace reader

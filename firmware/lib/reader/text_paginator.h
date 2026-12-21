#pragma once

#include <cstdint>
#include "font_renderer.h"
#include "text_decoder.h"

namespace reader {

struct LayoutConfig {
    static constexpr uint16_t kPaginatorAlgoVersion = 2u;

    uint16_t maxWidthPx = 272;   // 296 - 12*2
    uint8_t maxLines = 7;
    uint8_t lineStepPx = 14;
    uint8_t fontPixelSize = 12;  // Font size in px
    uint16_t viewportW = 296;    // Viewport width
    uint16_t viewportH = 128;    // Viewport height
    uint8_t marginX = 8;         // Horizontal page margin
    uint8_t marginTop = 18;      // Top margin (incl. SystemBar)
    uint8_t marginBottom = 16;   // Bottom margin (incl. footer)
    bool portrait = false;       // Screen orientation
    bool kinsokuEnabled = true;  // Chinese punctuation line-start/end rules
    bool keepAsciiWords = true;  // Avoid splitting English words/numbers mid-token
    uint16_t algoVersion = kPaginatorAlgoVersion;

    uint32_t fontIdentity = 0;
    uint32_t hash() const;
};

struct LineSpan {
    uint32_t startOffset = 0;  // Byte offset in stream
    uint16_t byteLen = 0;      // Visible source bytes (excluding trailing CR/LF)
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
    bool decodeError = false;
    LineSpan lines[kMaxLinesCap]{};
};

// Streaming Unicode text paginator with fixed 256-byte read window (zero heap allocation).
class TextPaginator {
public:
    static constexpr uint16_t kMaxLineTokens = 80;
    static constexpr size_t kMaxLineBytes = 4u * kMaxLineTokens;

    TextPaginator(const gfx::FontRenderer& font, LayoutConfig cfg = {});

    void setEncoding(TextEncoding encoding) { encoding_ = encoding; }
    TextEncoding encoding() const { return encoding_; }
    uint32_t indexHash() const;

    void setConfig(LayoutConfig cfg) { cfg_ = cfg; }
    const LayoutConfig& config() const { return cfg_; }

    // Layout a single page starting at startOffset. Guarantees nextOffset > startOffset when not EOF.
    PageLayout layoutPage(const core::IReadStream& stream, uint32_t startOffset) const;
    PageLayout layoutPage(StreamWindow& win, uint32_t startOffset) const;

    static bool isForbiddenLineStart(uint32_t cp);
    static bool isForbiddenLineEnd(uint32_t cp);
    static bool isAsciiWordChar(uint32_t cp);

private:
    struct Token {
        uint16_t relOffset;  // Byte offset relative to lineStart
        uint8_t len;         // Source byte length (1..4)
        uint8_t widthPx;     // Measured advance width in px
        uint8_t flags;       // bit 0: forbiddenLineEnd, bit 1: asciiWordChar
    };

    const gfx::FontRenderer& font_;
    LayoutConfig cfg_{};
    TextEncoding encoding_ = TextEncoding::kUtf8;
};

}  // namespace reader

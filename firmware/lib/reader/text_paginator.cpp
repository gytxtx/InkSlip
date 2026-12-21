#include "text_paginator.h"

#include <algorithm>
#include "utf8.h"

namespace reader {

namespace {

constexpr uint8_t kTokFlagForbiddenEnd = 0x01u;
constexpr uint8_t kTokFlagInvalid      = 0x04u;
constexpr uint8_t kTokFlagAsciiWord    = 0x02u;

inline void fnv1aStepU16(uint32_t& h, uint32_t v) {
    h ^= static_cast<uint8_t>(v & 0xFFu);
    h *= 16777619u;
    h ^= static_cast<uint8_t>((v >> 8) & 0xFFu);
    h *= 16777619u;
}

}  // namespace

uint32_t LayoutConfig::hash() const {
    uint32_t h = 2166136261u;
    fnv1aStepU16(h, algoVersion);
    fnv1aStepU16(h, maxWidthPx);
    fnv1aStepU16(h, maxLines);
    fnv1aStepU16(h, lineStepPx);
    fnv1aStepU16(h, fontPixelSize);
    fnv1aStepU16(h, viewportW);
    fnv1aStepU16(h, viewportH);
    fnv1aStepU16(h, static_cast<uint16_t>(marginX | (static_cast<uint16_t>(marginTop) << 8)));
    fnv1aStepU16(h, marginBottom);
    fnv1aStepU16(h, (kinsokuEnabled ? 1u : 0u) | (keepAsciiWords ? 2u : 0u) | (portrait ? 4u : 0u));
    fnv1aStepU16(h, static_cast<uint16_t>(fontIdentity & 0xFFFFu));
    fnv1aStepU16(h, static_cast<uint16_t>((fontIdentity >> 16) & 0xFFFFu));
    return h;
}

bool TextPaginator::isForbiddenLineStart(uint32_t cp) {
    switch (cp) {
        case '.': case ',': case ';': case ':': case '?': case '!':
        case ')': case ']': case '}': case '>': case '%':
        case 0x3002u: // 。
        case 0xFF0Cu: // ，
        case 0x3001u: // 、
        case 0xFF1Bu: // ；
        case 0xFF1Au: // ：
        case 0xFF1Fu: // ？
        case 0xFF01u: // ！
        case 0x300Bu: // 》
        case 0x300Du: // 」
        case 0x300Fu: // 』
        case 0xFF09u: // ）
        case 0x3011u: // 】
        case 0x3009u: // 〉
        case 0x201Du: // ”
        case 0x2019u: // ’
        case 0x2026u: // …
        case 0x2014u: // —
            return true;
        default:
            return false;
    }
}

bool TextPaginator::isForbiddenLineEnd(uint32_t cp) {
    switch (cp) {
        case '(': case '[': case '{':
        case 0x300Au: // 《
        case 0x300Cu: // 「
        case 0x300Eu: // 『
        case 0xFF08u: // （
        case 0x3010u: // 【
        case 0x3008u: // 〈
        case 0x201Cu: // “
        case 0x2018u: // ‘
            return true;
        default:
            return false;
    }
}

bool TextPaginator::isAsciiWordChar(uint32_t cp) {
    return gfx::isAsciiWordChar(cp);
}

TextPaginator::TextPaginator(const gfx::FontRenderer& font, LayoutConfig cfg)
    : font_(font), cfg_(cfg) {}

uint32_t TextPaginator::indexHash() const {
    // Preserve existing UTF-8 indexes while isolating different byte layouts.
    const uint32_t salt = encoding_ == TextEncoding::kUtf8 ? 0 : static_cast<uint32_t>(encoding_);
    return cfg_.hash() ^ salt;
}

PageLayout TextPaginator::layoutPage(const core::IReadStream& stream, uint32_t startOffset) const {
    StreamWindow win(stream);
    return layoutPage(win, startOffset);
}

PageLayout TextPaginator::layoutPage(StreamWindow& win, uint32_t startOffset) const {
    PageLayout page{};
    const uint32_t total = win.totalSize();

    TextDecoder decoder(win, encoding_, startOffset);
    if (decoder.readError()) {
        page.readError = true;
        return page;
    }
    uint32_t pos = decoder.offset();
    page.startOffset = pos;
    if (pos >= total) {
        page.nextOffset = total;
        page.reachedEof = true;
        return page;
    }

    const uint8_t maxLines = std::min<uint8_t>(cfg_.maxLines, PageLayout::kMaxLinesCap);
    const uint8_t effPx = font_.pixelSize();
    Token tokens[kMaxLineTokens];

    while (page.lineCount < maxLines && pos < total) {
        const uint32_t lineStart = pos;
        uint16_t tokCount = 0;
        uint16_t lineWidth = 0;
        bool hardBreak = false;
        uint32_t nextLineStart = pos;

        decoder.seek(pos);
        while (pos < total && tokCount < kMaxLineTokens) {
            DecodedChar r;
            if (!decoder.next(r)) {
                page.readError = decoder.readError();
                break;
            }
            if (r.codepoint == '\n') {
                hardBreak = true;
                nextLineStart = r.end;
                break;
            }

            const uint8_t w8 = font_.measureCodepoint(r.codepoint, effPx);

            if (tokCount > 0 && static_cast<uint16_t>(lineWidth + w8) > cfg_.maxWidthPx) {
                // Soft wrap! Apply ASCII word preservation and Chinese kinsoku rules.
                uint16_t cut = tokCount;

                // 1) If current char is forbidden at line start (e.g., '。', '，'),
                //    pull back 1 char so it doesn't strand alone on next line.
                if (cfg_.kinsokuEnabled && isForbiddenLineStart(r.codepoint) && cut >= 2) {
                    --cut;
                }

                // 2) Avoid leaving an opening bracket/quote dangling at line end.
                if (cfg_.kinsokuEnabled && cut >= 2 && (tokens[cut - 1].flags & kTokFlagForbiddenEnd) != 0) {
                    --cut;
                }

                // 3) Avoid splitting ASCII words mid-token if word is shorter than the line.
                if (cfg_.keepAsciiWords && cut == tokCount &&
                    isAsciiWordChar(r.codepoint) && (tokens[cut - 1].flags & kTokFlagAsciiWord) != 0) {
                    uint16_t wordStart = cut;
                    while (wordStart > 0 && (tokens[wordStart - 1].flags & kTokFlagAsciiWord) != 0) {
                        --wordStart;
                    }
                    if (wordStart > 0) {
                        cut = wordStart;
                    }
                }

                // Guarantee forward progress (>= 1 token on line).
                if (cut == 0) cut = 1;
                tokCount = cut;
                lineWidth = 0;
                for (uint16_t i = 0; i < tokCount; ++i) {
                    lineWidth = static_cast<uint16_t>(lineWidth + tokens[i].widthPx);
                }
                nextLineStart = lineStart + tokens[cut - 1].relOffset + tokens[cut - 1].len;
                break;
            }

            const uint8_t tokFlags = static_cast<uint8_t>(
                (!r.valid ? kTokFlagInvalid : 0u) |
                (isForbiddenLineEnd(r.codepoint) ? kTokFlagForbiddenEnd : 0u) |
                (isAsciiWordChar(r.codepoint) ? kTokFlagAsciiWord : 0u));
            tokens[tokCount++] = {static_cast<uint16_t>(r.start - lineStart),
                                  static_cast<uint8_t>(r.end - r.start), w8, tokFlags};
            lineWidth = static_cast<uint16_t>(lineWidth + w8);
            pos = r.end;
            nextLineStart = pos;
        }

        if (page.readError && tokCount == 0) {
            break;
        }

        // Recompute exact byte length & pixel width after any wrap pullback
        LineSpan& span = page.lines[page.lineCount++];
        span.startOffset = lineStart;
        span.hardBreak = hardBreak || (!page.readError && nextLineStart >= total);
        if (tokCount > 0) {
            for (uint16_t i = 0; i < tokCount; ++i) {
                if (tokens[i].flags & kTokFlagInvalid) page.decodeError = true;
            }
            const Token& last = tokens[tokCount - 1];
            span.byteLen = static_cast<uint16_t>(last.relOffset + last.len);
            span.pixelWidth = lineWidth;
        } else {
            span.byteLen = 0;
            span.pixelWidth = 0;
        }

        pos = nextLineStart;
        if (page.readError) {
            break;
        }
    }

    page.nextOffset = pos;
    page.reachedEof = (!page.readError && pos >= total);
    return page;
}

}  // namespace reader

#include "text_paginator.h"

#include <algorithm>
#include "utf8.h"

namespace reader {

namespace {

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
    layoutInto(win, startOffset, page);
    return page;
}

void TextPaginator::layoutInto(StreamWindow& win, uint32_t startOffset, PageLayout& page) const {
    page = {};
    const uint32_t total = win.totalSize();

    TextDecoder decoder(win, encoding_, startOffset);
    if (decoder.readError()) {
        page.readError = true;
        return;
    }
    uint32_t pos = decoder.offset();
    page.startOffset = pos;
    if (pos >= total) {
        page.nextOffset = total;
        page.reachedEof = true;
        return;
    }

    const uint8_t maxLines = std::min<uint8_t>(cfg_.maxLines, PageLayout::kMaxLinesCap);
    const uint8_t effPx = font_.pixelSize();
    // Only two characters and the beginning of the current ASCII word can
    // be rolled back. Keep prefix snapshots instead of an 80-token stack array.
    struct Prefix {
        uint32_t end;
        uint16_t width;
        bool forbiddenEnd;
        bool invalid;
    };

    while (page.lineCount < maxLines && pos < total) {
        const uint32_t lineStart = pos;
        uint16_t tokCount = 0;
        Prefix line{pos, 0u, false, false};
        Prefix previous = line, beforePrevious = line, word = line;
        bool inWord = false;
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

            const bool ascii = isAsciiWordChar(r.codepoint);
            if (tokCount && line.width + w8 > cfg_.maxWidthPx) {
                if (cfg_.kinsokuEnabled && tokCount >= 2 && isForbiddenLineStart(r.codepoint)) {
                    line = previous;
                    if (tokCount >= 3 && line.forbiddenEnd) line = beforePrevious;
                } else if (cfg_.kinsokuEnabled && tokCount >= 2 && line.forbiddenEnd) {
                    line = previous;
                } else if (cfg_.keepAsciiWords && ascii && inWord && word.end > lineStart) {
                    line = word;
                }
                nextLineStart = line.end;
                break;
            }
            if (ascii && !inWord) word = line;
            inWord = ascii;
            beforePrevious = previous;
            previous = line;
            line = {r.end, static_cast<uint16_t>(line.width + w8),
                    isForbiddenLineEnd(r.codepoint), line.invalid || !r.valid};
            ++tokCount;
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
        page.decodeError |= line.invalid;
        span.byteLen = static_cast<uint16_t>(line.end - lineStart);
        span.pixelWidth = line.width;

        pos = nextLineStart;
        if (page.readError) {
            break;
        }
    }

    page.nextOffset = pos;
    page.reachedEof = (!page.readError && pos >= total);
}

}  // namespace reader

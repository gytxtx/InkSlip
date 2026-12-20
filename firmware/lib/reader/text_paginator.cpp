#include "text_paginator.h"

#include <algorithm>
#include "utf8.h"

namespace reader {

namespace {

constexpr size_t kWindowBytes = 256;
constexpr uint16_t kMaxLineTokens = 80;
constexpr uint8_t kTokFlagForbiddenEnd = 0x01u;
constexpr uint8_t kTokFlagAsciiWord    = 0x02u;

uint32_t fnv1aStep(uint32_t h, uint32_t v) {
    h ^= (v & 0xFFu);
    h *= 16777619u;
    h ^= ((v >> 8) & 0xFFu);
    h *= 16777619u;
    return h;
}

class StreamWindow {
public:
    explicit StreamWindow(const hal::IReadStream& s) : stream_(s), total_(s.size()) {}

    uint32_t totalSize() const { return total_; }
    bool readError() const { return readError_; }

    // Ensure at least minBytes are buffered starting at offset (or until EOF).
    size_t view(uint32_t offset, const char*& ptr) {
        if (offset >= total_) {
            ptr = nullptr;
            return 0;
        }
        if (offset < winStart_ || offset >= winStart_ + winLen_ ||
            (winStart_ + winLen_ < total_ && (winStart_ + winLen_ - offset) < 16)) {
            winStart_ = offset;
            winLen_ = stream_.readAt(winStart_, buf_, kWindowBytes);
            if (winLen_ == 0) {
                readError_ = true;
                ptr = nullptr;
                return 0;
            }
        }
        ptr = reinterpret_cast<const char*>(buf_ + (offset - winStart_));
        return winLen_ - static_cast<size_t>(offset - winStart_);
    }

private:
    const hal::IReadStream& stream_;
    uint32_t total_ = 0;
    uint32_t winStart_ = 0;
    size_t winLen_ = 0;
    bool readError_ = false;
    uint8_t buf_[kWindowBytes]{};
};

}  // namespace

uint32_t LayoutConfig::hash() const {
    uint32_t h = 2166136261u;
    h = fnv1aStep(h, maxWidthPx);
    h = fnv1aStep(h, maxLines);
    h = fnv1aStep(h, lineStepPx);
    h = fnv1aStep(h, fontPixelSize);
    h = fnv1aStep(h, (kinsokuEnabled ? 1u : 0u) | (keepAsciiWords ? 2u : 0u));
    return h ^ fontIdentity;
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
    return (cp >= 'A' && cp <= 'Z') ||
           (cp >= 'a' && cp <= 'z') ||
           (cp >= '0' && cp <= '9') ||
           cp == '_' || cp == '-';
}

TextPaginator::TextPaginator(const gfx::FontRenderer& font, LayoutConfig cfg)
    : font_(font), cfg_(cfg) {}

PageLayout TextPaginator::layoutPage(const hal::IReadStream& stream, uint32_t startOffset) const {
    PageLayout page{};
    const uint32_t total = stream.size();
    StreamWindow win(stream);

    uint32_t pos = startOffset;
    // Skip UTF-8 BOM at offset 0
    if (pos == 0 && total >= 3) {
        const char* p = nullptr;
        const size_t avail = win.view(0, p);
        if (avail >= 3 &&
            static_cast<uint8_t>(p[0]) == 0xEFu &&
            static_cast<uint8_t>(p[1]) == 0xBBu &&
            static_cast<uint8_t>(p[2]) == 0xBFu) {
            pos = 3;
        }
    }

    page.startOffset = pos;
    if (pos >= total) {
        page.nextOffset = total;
        page.reachedEof = true;
        return page;
    }

    const uint8_t maxLines = std::min<uint8_t>(cfg_.maxLines, PageLayout::kMaxLinesCap);
    Token tokens[kMaxLineTokens];

    while (page.lineCount < maxLines && pos < total) {
        const uint32_t lineStart = pos;
        uint16_t tokCount = 0;
        uint16_t lineWidth = 0;
        bool hardBreak = false;
        uint32_t nextLineStart = pos;

        while (pos < total && tokCount < kMaxLineTokens) {
            const char* p = nullptr;
            const size_t avail = win.view(pos, p);
            if (avail == 0) {
                if (win.readError()) {
                    page.readError = true;
                }
                break;
            }

            // Handle explicit line breaks: CRLF, LF, CR
            if (p[0] == '\r') {
                hardBreak = true;
                nextLineStart = pos + 1;
                if (avail >= 2 && p[1] == '\n') {
                    nextLineStart = pos + 2;
                } else if (pos + 1 < total) {
                    const char* p2 = nullptr;
                    if (win.view(pos + 1, p2) >= 1 && p2[0] == '\n') {
                        nextLineStart = pos + 2;
                    }
                }
                break;
            }
            if (p[0] == '\n') {
                hardBreak = true;
                nextLineStart = pos + 1;
                break;
            }

            const gfx::Utf8Result r = gfx::decodeUtf8(p, avail);
            if (r.bytesConsumed == 0) break;

            const uint16_t cw = font_.measureText(p, r.bytesConsumed);
            const uint8_t w8 = (cw > 255u) ? 255u : static_cast<uint8_t>(cw);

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
                nextLineStart = lineStart + tokens[cut - 1].relOffset + tokens[cut - 1].len;
                break;
            }

            const uint8_t tokFlags = static_cast<uint8_t>(
                (isForbiddenLineEnd(r.codepoint) ? kTokFlagForbiddenEnd : 0u) |
                (isAsciiWordChar(r.codepoint) ? kTokFlagAsciiWord : 0u));
            tokens[tokCount++] = {static_cast<uint16_t>(pos - lineStart), r.bytesConsumed, w8, tokFlags};
            lineWidth = static_cast<uint16_t>(lineWidth + w8);
            pos += r.bytesConsumed;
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
            const Token& last = tokens[tokCount - 1];
            span.byteLen = static_cast<uint16_t>(last.relOffset + last.len);
            uint16_t wSum = 0;
            for (uint16_t i = 0; i < tokCount; ++i) {
                wSum = static_cast<uint16_t>(wSum + tokens[i].widthPx);
            }
            span.pixelWidth = wSum;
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

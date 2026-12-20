#include "chapter_scanner.h"

#include <algorithm>
#include <cstring>

namespace reader {

namespace {

bool startsWith(const char* s, size_t len, const char* prefix) {
    const size_t plen = std::strlen(prefix);
    return len >= plen && std::memcmp(s, prefix, plen) == 0;
}

bool endsWith(const char* s, size_t len, const char* suffix) {
    const size_t slen = std::strlen(suffix);
    return len >= slen && std::memcmp(s + len - slen, suffix, slen) == 0;
}

bool containsToken(const char* s, size_t len, const char* token) {
    const size_t tlen = std::strlen(token);
    if (tlen == 0 || tlen > len) return false;
    for (size_t i = 0; i + tlen <= len; ++i) {
        if (std::memcmp(s + i, token, tlen) == 0) {
            return true;
        }
    }
    return false;
}

bool containsAny(const char* s, size_t len, const char* const* tokens, size_t tokenCount) {
    for (size_t t = 0; t < tokenCount; ++t) {
        if (containsToken(s, len, tokens[t])) {
            return true;
        }
    }
    return false;
}

void trimSpaces(const char*& line, size_t& len) {
    // Trim leading ASCII spaces/tabs and UTF-8 full-width space (E3 80 80)
    while (len > 0) {
        if (line[0] == ' ' || line[0] == '\t') {
            ++line;
            --len;
        } else if (len >= 3 &&
                   static_cast<uint8_t>(line[0]) == 0xE3u &&
                   static_cast<uint8_t>(line[1]) == 0x80u &&
                   static_cast<uint8_t>(line[2]) == 0x80u) {
            line += 3;
            len -= 3;
        } else {
            break;
        }
    }
    // Trim trailing ASCII spaces/tabs and UTF-8 full-width space
    while (len > 0) {
        if (line[len - 1] == ' ' || line[len - 1] == '\t') {
            --len;
        } else if (len >= 3 &&
                   static_cast<uint8_t>(line[len - 3]) == 0xE3u &&
                   static_cast<uint8_t>(line[len - 2]) == 0x80u &&
                   static_cast<uint8_t>(line[len - 1]) == 0x80u) {
            len -= 3;
        } else {
            break;
        }
    }
}

// Safely copy UTF-8 bytes into dst without splitting a multi-byte character.
// When truncated, appends "..." so callers and UI always indicate long titles cleanly.
void copyUtf8Ellipsis(char* dst, size_t dstCap, const char* src, size_t srcLen) {
    if (!dst || dstCap == 0) return;
    if (srcLen <= dstCap - 1) {
        std::memcpy(dst, src, srcLen);
        dst[srcLen] = '\0';
        return;
    }
    if (dstCap <= 4) {
        size_t n = dstCap - 1;
        while (n > 0 && (static_cast<uint8_t>(src[n]) & 0xC0u) == 0x80u) {
            --n;
        }
        std::memcpy(dst, src, n);
        dst[n] = '\0';
        return;
    }
    size_t n = dstCap - 4;  // Reserve 3 bytes for "..." + 1 byte for NUL
    // Walk back past any incomplete trailing UTF-8 multi-byte sequence
    while (n > 0 && (static_cast<uint8_t>(src[n]) & 0xC0u) == 0x80u) {
        --n;
    }
    // Trim trailing spaces or dots right before "..." to avoid " ..." or "...."
    while (n > 0 && (src[n - 1] == ' ' || src[n - 1] == '\t' || src[n - 1] == '.')) {
        --n;
    }
    std::memcpy(dst, src, n);
    dst[n] = '.';
    dst[n + 1] = '.';
    dst[n + 2] = '.';
    dst[n + 3] = '\0';
}

bool isValidHeadingBoundary(const char* rest, size_t restLen) {
    if (restLen == 0) return true;
    if (rest[0] == ' ' || rest[0] == '\t' || rest[0] == ':' || rest[0] == '-') return true;
    // Full-width space (E3 80 80), full-width colon (EF BC 9A), em-dash (E2 80 94), "之" (E4 B9 8B)
    return startsWith(rest, restLen, "\xE3\x80\x80") ||
           startsWith(rest, restLen, "\xEF\xBC\x9A") ||
           startsWith(rest, restLen, "\xE2\x80\x94") ||
           startsWith(rest, restLen, "\xE4\xB9\x8B");
}

}  // namespace

void ChapterScanner::reset() {
    count_ = 0;
    cursor_ = 0;
    complete_ = false;
    lineLen_ = 0;
    lineStart_ = 0;
    lineTruncated_ = false;
}

bool ChapterScanner::isChapterHeading(const char* line, size_t len) {
    trimSpaces(line, len);
    if (len < 2 || len > 96) {
        return false;
    }

    // English: "Chapter ", "CHAPTER ", "Part ", "PART ", "Prologue", "Epilogue"
    if (startsWith(line, len, "Chapter ") || startsWith(line, len, "CHAPTER ") ||
        startsWith(line, len, "Part ") || startsWith(line, len, "PART ")) {
        return true;
    }
    if (startsWith(line, len, "Prologue") && isValidHeadingBoundary(line + 8, len - 8)) {
        return true;
    }
    if (startsWith(line, len, "Epilogue") && isValidHeadingBoundary(line + 8, len - 8)) {
        return true;
    }

    // Chinese: starts with "第" (E7 AC AC) and contains 章/节/回/卷/篇/部/集 within first 36 bytes
    if (startsWith(line, len, "\xE7\xAC\xAC")) {
        static const char* const kUnitTokens[] = {
            "\xE7\xAB\xA0", // 章
            "\xE8\x8A\x82", // 节
            "\xE5\x9B\x9E", // 回
            "\xE5\x8D\xB7", // 卷
            "\xE7\xAF\x87", // 篇
            "\xE9\x83\xA8", // 部
            "\xE9\x9B\x86", // 集
        };
        const size_t searchLen = std::min<size_t>(len, 36);
        if (containsAny(line + 3, searchLen - 3, kUnitTokens, 7)) {
            return true;
        }
    }

    // Special Chinese structural headings (exact match or followed by heading separator, not narrative sentence)
    if (!endsWith(line, len, "\xE3\x80\x82")) {  // Exclude lines ending with '。'
        static const char* const kSpecialPrefixes[] = {
            "\xE5\xBA\x8F\xE7\xAB\xA0", // 序章
            "\xE5\xBA\x8F\xE8\xA8\x80", // 序言
            "\xE5\x89\x8D\xE8\xA8\x80", // 前言
            "\xE5\xBC\x95\xE5\xAD\x90", // 引子
            "\xE6\xA5\x94\xE5\xAD\x90", // 楔子
            "\xE7\x95\xAA\xE5\xA4\x96", // 番外
            "\xE5\x90\x8E\xE8\xAE\xB0", // 后记
            "\xE5\xB0\xBE\xE5\xA3\xB0", // 尾声
            "\xE8\xA1\xA5\xE8\xAE\xB0", // 补记
            "\xE7\xBB\x88\xE7\xAB\xA0", // 终章
            "\xE9\x99\x84\xE5\xBD\x95", // 附录
        };
        for (const char* p : kSpecialPrefixes) {
            const size_t plen = std::strlen(p);
            if (startsWith(line, len, p) && isValidHeadingBoundary(line + plen, len - plen)) {
                return true;
            }
        }

        // Exact standalone part headings: 上部/中部/下部/上篇/中篇/下篇/上卷/中卷/下卷
        static const char* const kExactParts[] = {
            "\xE4\xB8\x8A\xE9\x83\xA8", // 上部
            "\xE4\xB8\xAD\xE9\x83\xA8", // 中部
            "\xE4\xB8\x8B\xE9\x83\xA8", // 下部
            "\xE4\xB8\x8A\xE7\xAF\x87", // 上篇
            "\xE4\xB8\xAD\xE7\xAF\x87", // 中篇
            "\xE4\xB8\x8B\xE7\xAF\x87", // 下篇
            "\xE4\xB8\x8A\xE5\x8D\xB7", // 上卷
            "\xE4\xB8\xAD\xE5\x8D\xB7", // 中卷
            "\xE4\xB8\x8B\xE5\x8D\xB7", // 下卷
        };
        for (const char* p : kExactParts) {
            const size_t plen = std::strlen(p);
            if (len == plen && std::memcmp(line, p, plen) == 0) {
                return true;
            }
        }
    }

    // Bracketed scene/era headings: "【...】" containing time/era/chapter markers (avoiding dialogue in 【】)
    if (len >= 12 &&
        startsWith(line, len, "\xE3\x80\x90") &&  // 【
        endsWith(line, len, "\xE3\x80\x91")) {    // 】
        const char* inner = line + 3;
        const size_t innerLen = len - 6;
        // Reject dialogue-like ellipses or sentence-final punctuation inside brackets
        static const char* const kDialogueRejects[] = {
            "\xE2\x80\xA6", // …
            "\xE3\x80\x82", // 。
            "\xEF\xBC\x9F", // ？
            "\xEF\xBC\x81", // ！
        };
        if (!containsAny(inner, innerLen, kDialogueRejects, 4)) {
            static const char* const kSceneTokens[] = {
                "\xE5\xB9\xB4",             // 年
                "\xE7\xBA\xAA\xE5\x85\x83", // 纪元
                "\xE6\x97\xB6\xE9\x97\xB4", // 时间
                "\xE6\x9C\xAB\xE6\x97\xA5", // 末日
            };
            if (containsAny(inner, innerLen, kSceneTokens, 4)) {
                return true;
            }
            if (startsWith(inner, innerLen, "\xE7\xAC\xAC")) {
                static const char* const kInnerUnits[] = {
                    "\xE7\xAB\xA0", "\xE8\x8A\x82", "\xE5\x9B\x9E",
                    "\xE5\x8D\xB7", "\xE7\xAF\x87", "\xE9\x83\xA8",
                };
                if (containsAny(inner + 3, std::min<size_t>(innerLen - 3, 33), kInnerUnits, 6)) {
                    return true;
                }
            }
        }
    }

    return false;
}

void ChapterScanner::flushCurrentLine() {
    if (lineLen_ > 0 && !lineTruncated_ && count_ < kMaxChapters &&
        isChapterHeading(lineBuf_, lineLen_)) {
        ChapterEntry& e = entries_[count_++];
        e.byteOffset = lineStart_;
        const char* clean = lineBuf_;
        size_t cleanLen = lineLen_;
        trimSpaces(clean, cleanLen);
        copyUtf8Ellipsis(e.title, sizeof(e.title), clean, cleanLen);
    }
    lineLen_ = 0;
    lineTruncated_ = false;
}

bool ChapterScanner::scanStep(const hal::IReadStream& stream, uint32_t maxBytes) {
    if (complete_) return true;
    const uint32_t total = stream.size();
    if (cursor_ == 0 && total >= 3) {
        uint8_t bom[3]{};
        if (stream.readAt(0, bom, 3) == 3 && bom[0] == 0xEF && bom[1] == 0xBB && bom[2] == 0xBF) {
            cursor_ = 3;
            lineStart_ = 3;
        }
    }

    const uint32_t stopAt = (total - cursor_ > maxBytes) ? (cursor_ + maxBytes) : total;
    uint8_t buf[512];

    while (cursor_ < stopAt && count_ < kMaxChapters) {
        const size_t toRead = std::min<size_t>(sizeof(buf), static_cast<size_t>(stopAt - cursor_));
        const size_t n = stream.readAt(cursor_, buf, toRead);
        if (n == 0) break;

        for (size_t i = 0; i < n; ++i) {
            const uint8_t ch = buf[i];
            if (ch == '\n' || ch == '\r') {
                if (lineLen_ > 0 || lineTruncated_) {
                    flushCurrentLine();
                }
                lineStart_ = cursor_ + static_cast<uint32_t>(i) + 1;
            } else {
                if (lineLen_ == 0 && !lineTruncated_) {
                    lineStart_ = cursor_ + static_cast<uint32_t>(i);
                }
                if (lineLen_ < sizeof(lineBuf_) - 1) {
                    lineBuf_[lineLen_++] = static_cast<char>(ch);
                } else {
                    lineTruncated_ = true;
                }
            }
        }
        cursor_ += static_cast<uint32_t>(n);
    }

    if (cursor_ >= total || count_ >= kMaxChapters) {
        if ((lineLen_ > 0 || lineTruncated_) && count_ < kMaxChapters) {
            flushCurrentLine();
        }
        complete_ = true;
    }
    return complete_;
}

void ChapterScanner::scanAll(const hal::IReadStream& stream) {
    reset();
    while (!scanStep(stream, 32768)) {
    }
}

}  // namespace reader

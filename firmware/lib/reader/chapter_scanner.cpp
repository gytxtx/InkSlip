#include "chapter_scanner.h"

#include <algorithm>
#include <cstring>
#include "progmem.h"
#include "utf8.h"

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

size_t pgmStrLen(const char* p) {
    size_t n = 0;
    while (INKSLIP_PGM_READ_U8(p + n) != 0) ++n;
    return n;
}

bool matchMemP(const char* s, const char* pgmTok, size_t tlen) {
    for (size_t i = 0; i < tlen; ++i) {
        if (static_cast<uint8_t>(s[i]) != INKSLIP_PGM_READ_U8(pgmTok + i)) {
            return false;
        }
    }
    return true;
}

bool containsTokenP(const char* s, size_t len, const char* pgmTok, size_t tlen) {
    if (tlen == 0 || tlen > len) return false;
    for (size_t i = 0; i + tlen <= len; ++i) {
        if (matchMemP(s + i, pgmTok, tlen)) {
            return true;
        }
    }
    return false;
}

// Check if [s, s+len) contains any token from a double-NUL-terminated PROGMEM token list.
// maxCount == 0 checks all entries.
bool containsAnyP(const char* s, size_t len, const char* pgmList, size_t maxCount = 0) {
    const char* p = pgmList;
    size_t idx = 0;
    while (INKSLIP_PGM_READ_U8(p) != 0) {
        if (maxCount > 0 && idx >= maxCount) break;
        const size_t tlen = pgmStrLen(p);
        if (containsTokenP(s, len, p, tlen)) return true;
        p += tlen + 1;
        ++idx;
    }
    return false;
}

// Double-NUL-terminated PROGMEM heading token tables (zero DRAM footprint on ESP8266).
static const char kUnitTokensP[] INKSLIP_PROGMEM =
    "\xE7\xAB\xA0\0"  // 章
    "\xE8\x8A\x82\0"  // 节
    "\xE5\x9B\x9E\0"  // 回
    "\xE5\x8D\xB7\0"  // 卷
    "\xE7\xAF\x87\0"  // 篇
    "\xE9\x83\xA8\0"  // 部
    "\xE9\x9B\x86\0"  // 集 (index 6; inner bracket match uses first 6)
    "\0";

static const char kSpecialPrefixesP[] INKSLIP_PROGMEM =
    "\xE5\xBA\x8F\xE7\xAB\xA0\0"  // 序章
    "\xE5\xBA\x8F\xE8\xA8\x80\0"  // 序言
    "\xE5\x89\x8D\xE8\xA8\x80\0"  // 前言
    "\xE5\xBC\x95\xE5\xAD\x90\0"  // 引子
    "\xE6\xA5\x94\xE5\xAD\x90\0"  // 楔子
    "\xE7\x95\xAA\xE5\xA4\x96\0"  // 番外
    "\xE5\x90\x8E\xE8\xAE\xB0\0"  // 后记
    "\xE5\xB0\xBE\xE5\xA3\xB0\0"  // 尾声
    "\xE8\xA1\xA5\xE8\xAE\xB0\0"  // 补记
    "\xE7\xBB\x88\xE7\xAB\xA0\0"  // 终章
    "\xE9\x99\x84\xE5\xBD\x95\0"  // 附录
    "\0";

static const char kExactPartsP[] INKSLIP_PROGMEM =
    "\xE4\xB8\x8A\xE9\x83\xA8\0"  // 上部
    "\xE4\xB8\xAD\xE9\x83\xA8\0"  // 中部
    "\xE4\xB8\x8B\xE9\x83\xA8\0"  // 下部
    "\xE4\xB8\x8A\xE7\xAF\x87\0"  // 上篇
    "\xE4\xB8\xAD\xE7\xAF\x87\0"  // 中篇
    "\xE4\xB8\x8B\xE7\xAF\x87\0"  // 下篇
    "\xE4\xB8\x8A\xE5\x8D\xB7\0"  // 上卷
    "\xE4\xB8\xAD\xE5\x8D\xB7\0"  // 中卷
    "\xE4\xB8\x8B\xE5\x8D\xB7\0"  // 下卷
    "\0";

static const char kDialogueRejectsP[] INKSLIP_PROGMEM =
    "\xE2\x80\xA6\0"  // …
    "\xE3\x80\x82\0"  // 。
    "\xEF\xBC\x9F\0"  // ？
    "\xEF\xBC\x81\0"  // ！
    "\0";

static const char kSceneTokensP[] INKSLIP_PROGMEM =
    "\xE5\xB9\xB4\0"              // 年
    "\xE7\xBA\xAA\xE5\x85\x83\0"  // 纪元
    "\xE6\x97\xB6\xE9\x97\xB4\0"  // 时间
    "\xE6\x9C\xAB\xE6\x97\xA5\0"  // 末日
    "\0";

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

bool isChapterHeadingTrimmed(const char* line, size_t len) {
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
        const size_t searchLen = std::min<size_t>(len, 36);
        if (containsAnyP(line + 3, searchLen - 3, kUnitTokensP)) {
            return true;
        }
    }

    // Special Chinese structural headings (exact match or followed by heading separator, not narrative sentence)
    if (!endsWith(line, len, "\xE3\x80\x82")) {  // Exclude lines ending with '。'
        for (const char* p = kSpecialPrefixesP; INKSLIP_PGM_READ_U8(p) != 0;) {
            const size_t plen = pgmStrLen(p);
            if (len >= plen && matchMemP(line, p, plen) &&
                isValidHeadingBoundary(line + plen, len - plen)) {
                return true;
            }
            p += plen + 1;
        }

        // Exact standalone part headings: 上部/中部/下部/上篇/中篇/下篇/上卷/中卷/下卷
        for (const char* p = kExactPartsP; INKSLIP_PGM_READ_U8(p) != 0;) {
            const size_t plen = pgmStrLen(p);
            if (len == plen && matchMemP(line, p, plen)) {
                return true;
            }
            p += plen + 1;
        }
    }

    // Bracketed scene/era headings: "【...】" containing time/era/chapter markers (avoiding dialogue in 【】)
    if (len >= 12 &&
        startsWith(line, len, "\xE3\x80\x90") &&  // 【
        endsWith(line, len, "\xE3\x80\x91")) {    // 】
        const char* inner = line + 3;
        const size_t innerLen = len - 6;
        if (!containsAnyP(inner, innerLen, kDialogueRejectsP)) {
            if (containsAnyP(inner, innerLen, kSceneTokensP)) {
                return true;
            }
            if (startsWith(inner, innerLen, "\xE7\xAC\xAC") &&
                containsAnyP(inner + 3, std::min<size_t>(innerLen - 3, 33), kUnitTokensP, 6)) {
                return true;
            }
        }
    }

    return false;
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
    return isChapterHeadingTrimmed(line, len);
}

void ChapterScanner::flushCurrentLine() {
    if (lineLen_ > 0 && !lineTruncated_ && count_ < kMaxChapters) {
        const char* clean = lineBuf_;
        size_t cleanLen = lineLen_;
        trimSpaces(clean, cleanLen);
        if (isChapterHeadingTrimmed(clean, cleanLen)) {
            ChapterEntry& e = entries_[count_++];
            e.byteOffset = lineStart_;
            copyUtf8Ellipsis(e.title, sizeof(e.title), clean, cleanLen);
        }
    }
    lineLen_ = 0;
    lineTruncated_ = false;
}

bool ChapterScanner::scanStep(const hal::IReadStream& stream, uint32_t maxBytes) {
    if (complete_) return true;
    const uint32_t total = stream.size();
    if (cursor_ == 0 && total >= 3) {
        uint8_t bom[3]{};
        if (!stream.readExact(0, bom, sizeof(bom))) return false;
        if (gfx::hasUtf8Bom(bom, sizeof(bom))) {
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
    uint32_t before;
    do {
        before = cursor_;
    } while (!scanStep(stream, 32768) && cursor_ > before);
}

}  // namespace reader

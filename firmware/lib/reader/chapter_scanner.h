#pragma once

#include <cstdint>
#include "text_encoding.h"

namespace reader {

struct ChapterEntry {
    uint32_t byteOffset = 0;
    char title[48] = {0};
};

// Streaming chapter/TOC detector (zero heap allocation, supports Chinese & English headings).
class ChapterScanner {
public:
    static constexpr uint16_t kMaxChapters = 64;

    void reset(TextEncoding encoding = TextEncoding::kUtf8);

    // Scan a byte budget, finishing the final scalar or CRLF (up to 3 extra bytes).
    // Preserves partial lines across calls so chunk boundaries never split or fabricate headings.
    // Returns true when scan has reached EOF or kMaxChapters.
    bool scanStep(const core::IReadStream& stream, uint32_t maxBytes = 16384);

    // Convenience full scan (suitable for small/medium books or tests).
    void scanAll(const core::IReadStream& stream, TextEncoding encoding = TextEncoding::kUtf8);

    uint16_t count() const { return count_; }
    uint32_t cursor() const { return cursor_; }
    bool isComplete() const { return complete_; }
    const ChapterEntry& entry(uint16_t idx) const { return entries_[idx]; }

    static bool isChapterHeading(const char* line, size_t len);

private:
    void flushCurrentLine();

    ChapterEntry entries_[kMaxChapters]{};
    uint16_t count_ = 0;
    uint32_t cursor_ = 0;
    bool complete_ = false;
    TextEncoding encoding_ = TextEncoding::kUtf8;

    // Persistent line state across incremental scanStep() calls
    char lineBuf_[128]{};
    size_t lineLen_ = 0;
    uint32_t lineStart_ = 0;
    bool lineTruncated_ = false;
};

}  // namespace reader

#pragma once

#include <cstdint>
#include "stream_if.h"

namespace reader {

struct ChapterEntry {
    uint32_t byteOffset = 0;
    char title[48] = {0};
};

// Streaming chapter/TOC detector (zero heap allocation, supports Chinese & English headings).
class ChapterScanner {
public:
    static constexpr uint16_t kMaxChapters = 64;

    void reset();

    // Scan up to maxBytes of stream starting from current scan cursor.
    // Preserves partial lines across calls so chunk boundaries never split or fabricate headings.
    // Returns true when scan has reached EOF or kMaxChapters.
    bool scanStep(const hal::IReadStream& stream, uint32_t maxBytes = 16384);

    // Convenience full scan (suitable for small/medium books or tests).
    void scanAll(const hal::IReadStream& stream);

    uint16_t count() const { return count_; }
    bool isComplete() const { return complete_; }
    const ChapterEntry& entry(uint16_t idx) const { return entries_[idx]; }

    static bool isChapterHeading(const char* line, size_t len);

private:
    void flushCurrentLine();

    ChapterEntry entries_[kMaxChapters]{};
    uint16_t count_ = 0;
    uint32_t cursor_ = 0;
    bool complete_ = false;

    // Persistent line state across incremental scanStep() calls
    char lineBuf_[128]{};
    size_t lineLen_ = 0;
    uint32_t lineStart_ = 0;
    bool lineTruncated_ = false;
};

}  // namespace reader

#pragma once

#include <cstdint>
#include "text_encoding.h"

namespace reader {

// Compact per-book bookmark list (max 16 bookmarks, sorted by byteOffset, zero heap allocation).
class BookmarkStore {
public:
    static constexpr uint8_t kMaxBookmarks = 16;

    bool load(const hal::IIndexStore& store, uint32_t fileSize);
    bool save(hal::IIndexStore& store, uint32_t fileSize) const;

    void clear() { count_ = 0; resume_ = 0; hasResume_ = false; preference_ = EncodingPreference::kAuto; }
    EncodingPreference preference() const { return preference_; }
    void setPreference(EncodingPreference value) { preference_ = value; }
    bool hasResume() const { return hasResume_; }
    uint32_t resumeOffset() const { return resume_; }
    void setResume(uint32_t offset) { resume_ = offset; hasResume_ = true; }
    bool toggle(uint32_t byteOffset);
    bool contains(uint32_t byteOffset) const;

    uint8_t count() const { return count_; }
    uint32_t offsetAt(uint8_t idx) const { return (idx < count_) ? offsets_[idx] : 0u; }

private:
    #pragma pack(push, 1)
    struct Header {
        char magic[4];       // "RBMK"
        uint8_t version;     // 1..3
        uint8_t count;       // 0..16
        uint16_t preference; // Reserved in v1/v2
        uint32_t fileSize;
    };
    struct Record {
        Header header;
        uint32_t offsets[kMaxBookmarks];
        uint32_t resume;
        uint32_t checksum;
    };
    #pragma pack(pop)
    bool decode(const Record& record, size_t n, uint32_t fileSize);
    uint32_t resume_ = 0;
    bool hasResume_ = false;
    EncodingPreference preference_ = EncodingPreference::kAuto;

    uint32_t offsets_[kMaxBookmarks]{};
    uint8_t count_ = 0;
};

}  // namespace reader

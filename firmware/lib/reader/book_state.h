#pragma once

#include <cstdint>
#include "interfaces.h"
#include "text_encoding.h"

namespace reader {

// Per-book durable reading state stored at /var/state/books/<hash>.state (GLOSSARY: BookState).
// Holds resume byte offset, encoding preference, and up to 16 sorted bookmarks.
class BookState {
public:
    static constexpr uint8_t kMaxBookmarks = 16;

    bool load(const core::IRecordStore& store, uint32_t fileSize);
    bool save(core::IRecordStore& store, uint32_t fileSize) const;

    void clear() {
        count_ = 0;
        resume_ = 0;
        hasResume_ = false;
        preference_ = EncodingPreference::kAuto;
    }

    EncodingPreference preference() const { return preference_; }
    void setPreference(EncodingPreference value) { preference_ = value; }

    bool hasResume() const { return hasResume_; }
    uint32_t resumeOffset() const { return resume_; }
    void setResume(uint32_t offset) {
        resume_ = offset;
        hasResume_ = true;
    }

    bool toggleBookmark(uint32_t byteOffset);
    bool containsBookmark(uint32_t byteOffset) const;
    uint8_t bookmarkCount() const { return count_; }
    uint32_t bookmarkAt(uint8_t idx) const { return idx < count_ ? offsets_[idx] : 0u; }

private:
#pragma pack(push, 1)
    struct Header {
        char magic[4];       // "BKST"
        uint8_t version;     // 2
        uint8_t count;       // 0..16
        uint16_t preference; // EncodingPreference
        uint32_t fileSize;
    };
    struct Record {
        Header header;
        uint32_t offsets[kMaxBookmarks];
        uint32_t resume;
        uint32_t checksum;
    };
#pragma pack(pop)

    bool decode(const Record& record, size_t got, uint32_t fileSize);

    uint32_t resume_ = 0;
    bool hasResume_ = false;
    EncodingPreference preference_ = EncodingPreference::kAuto;
    uint32_t offsets_[kMaxBookmarks]{};
    uint8_t count_ = 0;
};

}  // namespace reader

#pragma once

#include <cstdint>
#include "interfaces.h"
#include "text_encoding.h"

namespace reader {

// Bounded sampling (ADR-0021). Changes outside the samples can go undetected.
struct BookIdentity {
    uint32_t fileSize = 0u;
    uint32_t headHash = 0u;  // FNV-1a over first <= 256 bytes
    uint32_t tailHash = 0u;  // FNV-1a over last <= 256 bytes
    uint32_t middleHash = 0u;
    uint32_t pathHash = 0u;  // FNV-1a over normalized VFS path (informational / fallback)

    uint32_t contentKey() const {
        return headHash ^ (tailHash * 16777619u) ^ (middleHash * 2654435761u) ^ fileSize;
    }

    bool matchesContent(const BookIdentity& other) const {
        return fileSize == other.fileSize &&
               headHash == other.headHash &&
               tailHash == other.tailHash && middleHash == other.middleHash;
    }
};

// Compute BookIdentity using at most three 256-byte reads (ESP8266 stack safe).
bool computeBookIdentity(const core::IReadStream& stream, const char* path, BookIdentity& result);

// Align a raw byte offset to a valid UTF-8 scalar or UTF-16 codepoint / surrogate-pair boundary.
uint32_t alignOffsetToCharBoundary(const core::IReadStream& stream, TextEncoding encoding,
                                   uint32_t offset, uint8_t bomBytes = 0u);

// Per-book durable reading state stored at /var/state/books/ (GLOSSARY: BookState, ADR-0017).
// Holds canonical source byte offset, encoding preference, and up to 16 sorted bookmarks.
class BookState {
public:
    static constexpr uint8_t kMaxBookmarks = 16;
    static constexpr uint8_t kFormatVersion = 4;

    bool load(const core::IRecordStore& store, const BookIdentity& identity);
    bool save(core::IRecordStore& store, const BookIdentity& identity) const;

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

    void alignAllOffsets(const core::IReadStream& stream, TextEncoding encoding, uint8_t bomBytes);

    bool toggleBookmark(uint32_t byteOffset);
    bool containsBookmark(uint32_t byteOffset) const;
    uint8_t bookmarkCount() const { return count_; }
    uint32_t bookmarkAt(uint8_t idx) const { return idx < count_ ? offsets_[idx] : 0u; }

private:
#pragma pack(push, 1)
    struct Header {
        char magic[4];       // "BKST"
        uint8_t version;     // kFormatVersion
        uint8_t count;       // 0..16
        uint16_t preference; // EncodingPreference
        uint32_t fileSize;
        uint32_t headHash;
        uint32_t tailHash;
        uint32_t middleHash;
    };
    struct Record {
        Header header;
        uint32_t offsets[kMaxBookmarks];
        uint32_t resume;
        uint32_t checksum;
    };
#pragma pack(pop)

    bool decode(const Record& record, size_t got, const BookIdentity& identity);

    uint32_t resume_ = 0;
    bool hasResume_ = false;
    EncodingPreference preference_ = EncodingPreference::kAuto;
    uint32_t offsets_[kMaxBookmarks]{};
    uint8_t count_ = 0;
};

}  // namespace reader

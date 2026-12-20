#pragma once

#include <cstdint>
#include "stream_if.h"
#include "text_paginator.h"

namespace reader {

// Compact binary page index format (.ridx v1).
// Layout:
//   [0..27]   RidxHeader (28 bytes)
//   [28..]    uint32_t pageStartOffsets[indexedPages] (4 bytes/page, supports up to 4 GiB TXT)
#pragma pack(push, 1)
struct RidxHeader {
    char magic[4];         // "RIDX"
    uint8_t version;       // 1
    uint8_t flags;         // bit 0: indexing complete
    uint16_t reserved;     // 0
    uint32_t fileSize;     // Source TXT size in bytes
    uint32_t layoutHash;   // LayoutConfig::hash()
    uint32_t indexedPages; // Number of page start offsets written
    uint32_t nextOffset;   // Byte offset where next incremental index step should resume
    uint32_t headerCrc;    // Simple FNV-1a checksum of first 24 bytes
};
#pragma pack(pop)

static_assert(sizeof(RidxHeader) == 28, "RidxHeader must be 28 bytes");

// Incremental, resumable 32-bit page index backed by IIndexStore (or small fallback RAM cache).
class PageIndex {
public:
    static constexpr uint32_t kNotFound = UINT32_MAX;
    void setYieldHook(void (*hook)()) { yieldHook_ = hook; }
    bool persistent() const { return store_ != nullptr; }
    static constexpr uint8_t kFlagComplete = 0x01u;
    static constexpr uint16_t kFallbackCap = 64;

    // Bind to a TXT stream + layout hash + optional persistent store.
    // Returns true if an existing valid index was resumed; false if a fresh index was started.
    bool open(uint32_t fileSize, uint32_t layoutHash, hal::IIndexStore* store = nullptr);

    // Advance indexing by at most maxPages pages (safe for cooperative background indexing).
    // Returns number of newly indexed pages.
    uint16_t stepIndex(const hal::IReadStream& stream, const TextPaginator& paginator,
                       uint16_t maxPages = 8, bool deferHeaderFlush = false);

    // Ensure at least targetPageIndex (0-based) is indexed if possible.
    bool ensureIndexedThrough(const hal::IReadStream& stream, const TextPaginator& paginator,
                              uint32_t targetPageIndex);

    // Ensure byteOffset is covered by the index, then return its 0-based page index.
    uint32_t locatePageByOffset(const hal::IReadStream& stream, const TextPaginator& paginator,
                                uint32_t byteOffset);

    bool getPageOffset(uint32_t pageIndex, uint32_t& outOffset) const;

    uint32_t indexedPages() const { return header_.indexedPages; }
    bool isComplete() const { return (header_.flags & kFlagComplete) != 0; }
    uint32_t fileSize() const { return header_.fileSize; }

private:
    uint32_t firstCachedPage() const {
        return !store_ && header_.indexedPages > kFallbackCap ? header_.indexedPages - kFallbackCap : 0;
    }
    void (*yieldHook_)() = nullptr;
    static uint32_t computeHeaderCrc(const RidxHeader& h);
    bool loadExistingHeader(uint32_t fileSize, uint32_t layoutHash);
    bool flushHeader();

    hal::IIndexStore* store_ = nullptr;
    RidxHeader header_{};
    uint32_t fallbackOffsets_[kFallbackCap]{};
};

}  // namespace reader

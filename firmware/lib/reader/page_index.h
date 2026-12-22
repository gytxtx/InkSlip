#pragma once

#include <cstdint>
#include "book_state.h"
#include "mount_table.h"
#include "text_paginator.h"

namespace reader {

// Rebuildable page start-offset cache stored under /var/cache/idx/ (GLOSSARY: PageIndex, ADR-0017).
// Zero heap allocation; invalidated on any file identity, font, layout, viewport, orientation,
// pagination algorithm, or index format version change. Corrupt indexes are discarded safely
// without affecting durable BookState.
class PageIndex {
public:
    static constexpr uint16_t kFormatVersion = 4u;
    static constexpr uint32_t kFlagComplete = 1u;
    static constexpr uint32_t kCacheCap = 128u;  // 512 B in-memory page offset window

#pragma pack(push, 1)
    struct Header {
        char magic[4];        // "RIDX"
        uint16_t version;     // kFormatVersion (4)
        uint16_t flags;       // kFlagComplete
        uint32_t fileSize;
        uint32_t headHash;
        uint32_t tailHash;
        uint32_t middleHash;
        uint32_t offsetsCrc;
        uint32_t layoutHash;
        uint32_t indexedPages;
        uint32_t nextOffset;
        uint32_t headerCrc;
    };
#pragma pack(pop)

    bool open(vfs::MountTable* vfs, const char* cachePath,
              const BookIdentity& identity, uint32_t layoutHash, uint32_t startOffset = 0u);
    void close();
    void rewind(uint32_t startOffset);
    bool beforeWindow(uint32_t offset) const {
        return basePage_ != 0 && offset < offsets_[0];
    }

    uint16_t stepIndex(const core::IReadStream& stream, const TextPaginator& paginator,
                       uint16_t maxPages = 8u);
    void appendPage(const PageLayout& layout);
    uint32_t nextOffset() const { return header_.nextOffset; }
    bool ensureIndexedThrough(const core::IReadStream& stream, const TextPaginator& paginator,
                              uint32_t targetPageIndex);
    uint32_t locatePageByOffset(const core::IReadStream& stream, const TextPaginator& paginator,
                                uint32_t byteOffset);

    bool getPageOffset(uint32_t pageIndex, uint32_t& outOffset) const;

    uint32_t indexedPages() const { return header_.indexedPages; }
    bool isComplete() const { return (header_.flags & kFlagComplete) != 0u; }
    uint32_t fileSize() const { return header_.fileSize; }
    uint32_t layoutHash() const { return header_.layoutHash; }
    bool loadedFromCache() const { return loadedFromCache_; }
    bool persist();

private:
    static uint32_t computeHeaderCrc(const Header& h);
    bool tryLoadFromVfs();

    vfs::MountTable* vfs_ = nullptr;
    char cachePath_[64]{};
    Header header_{};
    uint32_t offsets_[kCacheCap]{};
    uint32_t basePage_ = 0u;
    bool dirty_ = false;
    bool loadedFromCache_ = false;
};

}  // namespace reader

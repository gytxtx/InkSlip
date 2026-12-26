#include "page_index.h"
#include "types.h"

#include <cstdio>
#include <cstring>

namespace reader {

uint32_t PageIndex::computeHeaderCrc(const Header& h) {
    return core::checksum32(reinterpret_cast<const uint8_t*>(&h), offsetof(Header, headerCrc));
}

bool PageIndex::tryLoadFromVfs() {
    if (!vfs_ || !cachePath_[0]) return false;
    const core::VfsStat st = vfs_->stat(cachePath_);
    if (!st.exists || st.isDir) return false;

    auto discardCorrupt = [&]() {
        (void)vfs_->remove(cachePath_);
        return false;
    };

    if (st.size < sizeof(Header)) return discardCorrupt();

    Header disk{};
    if (vfs_->readAt(cachePath_, 0u, reinterpret_cast<uint8_t*>(&disk), sizeof(disk)) != sizeof(disk)) {
        return discardCorrupt();
    }
    if (std::memcmp(disk.magic, "RIDX", 4) != 0 || disk.version != kFormatVersion) {
        return discardCorrupt();
    }
    if (disk.headerCrc != computeHeaderCrc(disk)) {
        return discardCorrupt();
    }
    if (disk.fileSize != header_.fileSize ||
        disk.headHash != header_.headHash ||
        disk.tailHash != header_.tailHash ||
        disk.middleHash != header_.middleHash ||
        disk.layoutHash != header_.layoutHash) {
        // Stale cache for different content/layout/version: safely discard and rebuild.
        return discardCorrupt();
    }
    // persist() only publishes a single contiguous window. Bound before multiplying.
    if (!disk.indexedPages || disk.indexedPages > kCacheCap || disk.nextOffset > disk.fileSize)
        return discardCorrupt();
    const uint32_t expectedBytes = sizeof(Header) + disk.indexedPages * sizeof(uint32_t);
    if (st.size != expectedBytes) {
        return discardCorrupt();
    }

    const uint32_t count = disk.indexedPages;
    if (vfs_->readAt(cachePath_, sizeof(Header), reinterpret_cast<uint8_t*>(offsets_),
                     count * sizeof(uint32_t)) != count * sizeof(uint32_t)) {
        return discardCorrupt();
    }
    if (disk.offsetsCrc != core::checksum32(reinterpret_cast<const uint8_t*>(offsets_),
                                             count * sizeof(uint32_t))) return discardCorrupt();
    for (uint32_t i = 0; i < count; ++i) {
        if (offsets_[i] > disk.fileSize || (i && offsets_[i] <= offsets_[i - 1u]))
            return discardCorrupt();
    }
    header_ = disk;
    basePage_ = 0u;
    dirty_ = false;
    loadedFromCache_ = true;
    return true;
}

bool PageIndex::open(vfs::MountTable* vfs, const char* cachePath,
                     const BookIdentity& identity, uint32_t layoutHash, uint32_t startOffset) {
    close();
    vfs_ = vfs;
    if (cachePath && cachePath[0]) {
        std::snprintf(cachePath_, sizeof(cachePath_), "%s", cachePath);
    }
    std::memcpy(header_.magic, "RIDX", 4);
    header_.version = kFormatVersion;
    header_.flags = 0u;
    header_.fileSize = identity.fileSize;
    header_.headHash = identity.headHash;
    header_.tailHash = identity.tailHash;
    header_.middleHash = identity.middleHash;
    header_.layoutHash = layoutHash;
    header_.indexedPages = 0u;
    header_.nextOffset = startOffset <= identity.fileSize ? startOffset : 0u;
    header_.headerCrc = computeHeaderCrc(header_);

    if (tryLoadFromVfs()) {
        return true;
    }
    // Reset header to fresh state if tryLoadFromVfs failed partway.
    std::memcpy(header_.magic, "RIDX", 4);
    header_.version = kFormatVersion;
    header_.flags = 0u;
    header_.fileSize = identity.fileSize;
    header_.headHash = identity.headHash;
    header_.tailHash = identity.tailHash;
    header_.middleHash = identity.middleHash;
    header_.layoutHash = layoutHash;
    header_.indexedPages = 0u;
    header_.nextOffset = startOffset <= identity.fileSize ? startOffset : 0u;
    header_.headerCrc = computeHeaderCrc(header_);

    if (identity.fileSize == 0u) {
        header_.indexedPages = 1u;
        header_.flags = kFlagComplete;
        offsets_[0] = 0u;
        basePage_ = 0u;
    }
    return true;
}

void PageIndex::rewind(uint32_t startOffset) {
    header_.flags = 0;
    header_.indexedPages = 0;
    header_.nextOffset = startOffset;
    basePage_ = 0;
    dirty_ = false;
    loadedFromCache_ = false;
}

void PageIndex::close() {
    vfs_ = nullptr;
    cachePath_[0] = '\0';
    header_ = {};
    basePage_ = 0u;
    dirty_ = false;
    loadedFromCache_ = false;
}

uint16_t PageIndex::stepIndex(const core::IReadStream& stream, const TextPaginator& paginator,
                              uint16_t maxPages) {
    if (isComplete() || maxPages == 0u) return 0u;
    uint16_t added = 0u;
    while (added < maxPages && !isComplete()) {
        const uint32_t pageStart = header_.nextOffset;
        const PageLayout layout = paginator.layoutPage(stream, pageStart);
        if (layout.readError) break;

        if (layout.startOffset != pageStart) header_.nextOffset = layout.startOffset; // BOM
        appendPage(layout);
        ++added;
    }
    header_.headerCrc = computeHeaderCrc(header_);
    return added;
}

void PageIndex::appendPage(const PageLayout& layout) {
    const uint32_t pageStart = header_.nextOffset;
    if (isComplete() || layout.readError || layout.startOffset != pageStart) return;
    const uint32_t idx = header_.indexedPages;
    if (idx >= basePage_ + kCacheCap) {
        // Slide RAM window forward if file exceeds kCacheCap pages.
        const uint32_t shift = kCacheCap / 2u;
        std::memmove(offsets_, offsets_ + shift, (kCacheCap - shift) * sizeof(uint32_t));
        basePage_ += shift;
    }
    offsets_[idx - basePage_] = pageStart;
    ++header_.indexedPages;
    header_.nextOffset = layout.nextOffset;
    dirty_ = true;

    if (layout.reachedEof || layout.nextOffset >= header_.fileSize || layout.nextOffset <= pageStart) {
        header_.flags |= kFlagComplete;
    }
}

bool PageIndex::ensureIndexedThrough(const core::IReadStream& stream, const TextPaginator& paginator,
                                     uint32_t targetPageIndex) {
    while (header_.indexedPages <= targetPageIndex && !isComplete()) {
        if (stepIndex(stream, paginator, 8u) == 0u) break;
    }
    return targetPageIndex < header_.indexedPages;
}

uint32_t PageIndex::locatePageByOffset(const core::IReadStream& stream, const TextPaginator& paginator,
                                       uint32_t byteOffset) {
    while (!isComplete() && header_.nextOffset <= byteOffset) {
        if (stepIndex(stream, paginator, 8u) == 0u) break;
    }
    if (header_.indexedPages == 0u) return 0u;
    uint32_t best = basePage_;
    for (uint32_t p = basePage_; p < header_.indexedPages; ++p) {
        if (offsets_[p - basePage_] <= byteOffset) {
            best = p;
        } else {
            break;
        }
    }
    return best;
}

bool PageIndex::getPageOffset(uint32_t pageIndex, uint32_t& outOffset) const {
    if (pageIndex >= header_.indexedPages) return false;
    if (pageIndex >= basePage_ && pageIndex < basePage_ + kCacheCap) {
        outOffset = offsets_[pageIndex - basePage_];
        return true;
    }
    // The disk format never holds more than one window. Never use offsets from
    // an older, unverified file after this window slides forward.
    return false;
}

bool PageIndex::persist() {
    if (!dirty_ || !vfs_ || !cachePath_[0]) return false;
    // Only persist contiguous indexes starting from page 0 that fit in our RAM window.
    if (basePage_ != 0u || header_.indexedPages == 0u) return false;
    core::IStreamWriter* w = vfs_->openWriteStream(cachePath_);
    if (!w) return false;
    header_.offsetsCrc = core::checksum32(reinterpret_cast<const uint8_t*>(offsets_),
                                          header_.indexedPages * sizeof(uint32_t));
    header_.headerCrc = computeHeaderCrc(header_);
    const bool ok = w->write(reinterpret_cast<const uint8_t*>(&header_), sizeof(header_)) &&
                    w->write(reinterpret_cast<const uint8_t*>(offsets_),
                             header_.indexedPages * sizeof(uint32_t)) &&
                    w->commit();
    if (!ok) {
        w->abort();
        return false;
    }
    dirty_ = false;
    return true;
}

}  // namespace reader

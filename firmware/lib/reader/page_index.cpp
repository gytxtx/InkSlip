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
    if (!st.exists || st.isDir || st.size < sizeof(Header)) return false;

    Header disk{};
    if (vfs_->readAt(cachePath_, 0u, reinterpret_cast<uint8_t*>(&disk), sizeof(disk)) != sizeof(disk)) {
        return false;
    }
    if (std::memcmp(disk.magic, "RIDX", 4) != 0 || disk.version != 2u) return false;
    if (disk.headerCrc != computeHeaderCrc(disk)) return false;
    if (disk.fileSize != header_.fileSize || disk.layoutHash != header_.layoutHash) return false;
    const uint32_t expectedBytes = sizeof(Header) + disk.indexedPages * sizeof(uint32_t);
    if (st.size < expectedBytes) return false;

    header_ = disk;
    const uint32_t windowStart = disk.indexedPages > kCacheCap ? (disk.indexedPages - kCacheCap) : 0u;
    const uint32_t count = disk.indexedPages - windowStart;
    if (count > 0u) {
        const uint32_t off = sizeof(Header) + windowStart * sizeof(uint32_t);
        if (vfs_->readAt(cachePath_, off, reinterpret_cast<uint8_t*>(offsets_),
                         count * sizeof(uint32_t)) != count * sizeof(uint32_t)) {
            return false;
        }
    }
    basePage_ = windowStart;
    dirty_ = false;
    return true;
}

bool PageIndex::open(vfs::MountTable* vfs, const char* cachePath,
                     uint32_t fileSize, uint32_t layoutHash, uint32_t startOffset) {
    close();
    vfs_ = vfs;
    if (cachePath && cachePath[0]) {
        std::snprintf(cachePath_, sizeof(cachePath_), "%s", cachePath);
    }
    std::memcpy(header_.magic, "RIDX", 4);
    header_.version = 2u;
    header_.flags = 0u;
    header_.fileSize = fileSize;
    header_.layoutHash = layoutHash;
    header_.indexedPages = 0u;
    header_.nextOffset = startOffset <= fileSize ? startOffset : 0u;
    header_.headerCrc = computeHeaderCrc(header_);

    if (tryLoadFromVfs()) {
        return true;
    }
    if (fileSize == 0u) {
        header_.indexedPages = 1u;
        header_.flags = kFlagComplete;
        offsets_[0] = 0u;
        basePage_ = 0u;
    }
    return true;
}

void PageIndex::close() {
    vfs_ = nullptr;
    cachePath_[0] = '\0';
    header_ = {};
    basePage_ = 0u;
    dirty_ = false;
}

uint16_t PageIndex::stepIndex(const core::IReadStream& stream, const TextPaginator& paginator,
                              uint16_t maxPages) {
    if (isComplete() || maxPages == 0u) return 0u;
    uint16_t added = 0u;
    while (added < maxPages && !isComplete()) {
        const uint32_t pageStart = header_.nextOffset;
        const PageLayout layout = paginator.layoutPage(stream, pageStart);
        if (layout.readError) break;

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
        ++added;
        dirty_ = true;

        if (layout.reachedEof || layout.nextOffset >= header_.fileSize || layout.nextOffset <= pageStart) {
            header_.flags |= kFlagComplete;
            break;
        }
    }
    header_.headerCrc = computeHeaderCrc(header_);
    return added;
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
    uint32_t best = 0u;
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
    if (vfs_ && cachePath_[0]) {
        const uint32_t fileOff = sizeof(Header) + pageIndex * sizeof(uint32_t);
        uint32_t val = 0u;
        if (vfs_->readAt(cachePath_, fileOff, reinterpret_cast<uint8_t*>(&val), sizeof(val)) == sizeof(val)) {
            outOffset = val;
            return true;
        }
    }
    return false;
}

bool PageIndex::persist() {
    if (!dirty_ || !vfs_ || !cachePath_[0]) return false;
    // Only persist contiguous indexes starting from page 0 that fit in our RAM window.
    if (basePage_ != 0u || header_.indexedPages == 0u) return false;
    core::IStreamWriter* w = vfs_->openWriteStream(cachePath_);
    if (!w) return false;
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

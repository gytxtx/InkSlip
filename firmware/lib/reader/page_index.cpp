#include "page_index.h"

#include <cstring>

namespace reader {

uint32_t PageIndex::computeHeaderCrc(const RidxHeader& h) {
    return hal::checksum32(&h, offsetof(RidxHeader, headerCrc));
}

bool PageIndex::loadExistingHeader(uint32_t fileSize, uint32_t layoutHash) {
    const uint32_t len = store_ ? store_->size() : 0;
    if (len < sizeof(RidxHeader)) return false;
    RidxHeader h{};
    if (store_->readAt(0, reinterpret_cast<uint8_t*>(&h), sizeof(h)) != sizeof(h)) {
        return false;
    }
    if (std::memcmp(h.magic, "RIDX", 4) != 0 || h.version != 1) {
        return false;
    }
    if (h.headerCrc != computeHeaderCrc(h)) {
        return false;
    }
    if (h.fileSize != fileSize || h.layoutHash != layoutHash) {
        return false;
    }
    if (h.indexedPages > (len - sizeof(RidxHeader)) / sizeof(uint32_t) ||
        h.nextOffset > fileSize || h.indexedPages > h.nextOffset ||
        (h.indexedPages == 0 && h.nextOffset != 0) ||
        ((h.flags & kFlagComplete) != 0) != (h.nextOffset == fileSize)) return false;
    header_ = h;
    return true;
}

bool PageIndex::flushHeader() {
    header_.headerCrc = computeHeaderCrc(header_);
    if (!store_) return true;
    return store_->writeAt(0, reinterpret_cast<const uint8_t*>(&header_), sizeof(header_));
}

bool PageIndex::open(uint32_t fileSize, uint32_t layoutHash, hal::IIndexStore* store) {
    store_ = store;
    if (loadExistingHeader(fileSize, layoutHash)) {
        return true;
    }

    std::memset(&header_, 0, sizeof(header_));
    std::memcpy(header_.magic, "RIDX", 4);
    header_.version = 1;
    header_.fileSize = fileSize;
    header_.layoutHash = layoutHash;
    header_.indexedPages = 0;
    header_.nextOffset = 0;
    header_.flags = (fileSize == 0) ? kFlagComplete : 0;

    if (store_ && (!store_->truncate(0) || !flushHeader())) store_ = nullptr;
    return false;
}

uint16_t PageIndex::stepIndex(const hal::IReadStream& stream, const TextPaginator& paginator,
                              uint16_t maxPages, bool deferHeaderFlush) {
    // Only advance the live cursor after the corresponding offsets are durable.
    constexpr uint16_t kBatchSize = 32;
    uint16_t added = 0;
    StreamWindow win(stream);
    while (!isComplete() && added < maxPages) {
        uint32_t batch[kBatchSize];
        uint16_t n = 0;
        auto next = header_;
        while (n < kBatchSize && added + n < maxPages && next.nextOffset < next.fileSize) {
            const auto page = paginator.layoutPage(win, next.nextOffset);
            if (page.readError || page.nextOffset <= next.nextOffset || page.startOffset == next.fileSize) break;
            batch[n++] = page.startOffset;
            next.nextOffset = page.nextOffset;
        }
        if (!n) break;
        if (store_) {
            const uint32_t pos = sizeof(RidxHeader) + header_.indexedPages * sizeof(uint32_t);
            if (!store_->writeAt(pos, reinterpret_cast<const uint8_t*>(batch), n * sizeof(uint32_t))) break;
        } else {
            for (uint16_t i = 0; i < n; ++i)
                fallbackOffsets_[(header_.indexedPages + i) % kFallbackCap] = batch[i];
        }
        next.indexedPages += n;
        if (next.nextOffset == next.fileSize) next.flags |= kFlagComplete;
        header_ = next;
        added += n;
        if (n < kBatchSize) break;
        if (yieldHook_) yieldHook_();
    }
    if (!deferHeaderFlush && added) flushHeader();
    return added;
}

bool PageIndex::ensureIndexedThrough(const hal::IReadStream& stream, const TextPaginator& paginator,
                                     uint32_t targetPageIndex) {
    if (targetPageIndex < firstCachedPage()) open(header_.fileSize, header_.layoutHash);
    bool changed = false;
    while (header_.indexedPages <= targetPageIndex && !isComplete()) {
        if (yieldHook_) yieldHook_();
        if (stepIndex(stream, paginator, targetPageIndex - header_.indexedPages >= 63 ? 64 :
                      static_cast<uint16_t>(targetPageIndex - header_.indexedPages + 1), true) == 0) {
            break;
        }
        changed = true;
    }
    if (changed) {
        flushHeader();
    }
    return targetPageIndex < header_.indexedPages;
}

bool PageIndex::getPageOffset(uint32_t pageIndex, uint32_t& outOffset) const {
    if (pageIndex >= header_.indexedPages) {
        return false;
    }
    if (store_) {
        const uint32_t pos =
            static_cast<uint32_t>(sizeof(RidxHeader)) +
            pageIndex * static_cast<uint32_t>(sizeof(uint32_t));
        return store_->readAt(pos, reinterpret_cast<uint8_t*>(&outOffset), sizeof(outOffset)) ==
               sizeof(outOffset) && outOffset < header_.nextOffset;
    }
    if (pageIndex < firstCachedPage()) return false;
    outOffset = fallbackOffsets_[pageIndex % kFallbackCap];
    return true;
}

uint32_t PageIndex::locatePageByOffset(const hal::IReadStream& stream, const TextPaginator& paginator,
                                       uint32_t byteOffset) {
    if (header_.fileSize == 0) return 0;
    if (byteOffset >= header_.fileSize) {
        byteOffset = header_.fileSize - 1;
    }

    if (firstCachedPage() && byteOffset < fallbackOffsets_[firstCachedPage() % kFallbackCap]) {
        open(header_.fileSize, header_.layoutHash);
    }
    // Advance index until nextOffset passes byteOffset (or EOF)
    bool changed = false;
    while (header_.nextOffset <= byteOffset && !isComplete()) {
        if (yieldHook_) yieldHook_();
        // A fresh book needs only the first page. Leave read-ahead to the idle loop.
        const uint16_t batch = byteOffset == 0 ? 1 : (store_ ? 64 : 16);
        if (stepIndex(stream, paginator, batch, true) == 0) {
            break;
        }
        changed = true;
    }
    if (changed) {
        flushHeader();
    }

    if (!header_.indexedPages || header_.nextOffset <= byteOffset) return kNotFound;

    // Binary search for largest pageIndex with offset <= byteOffset
    uint32_t lo = firstCachedPage();
    uint32_t hi = header_.indexedPages;
    while (lo + 1 < hi) {
        const uint32_t mid = lo + ((hi - lo) >> 1);
        uint32_t midOff = 0;
        if (!getPageOffset(mid, midOff)) return kNotFound;
        if (midOff <= byteOffset) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return lo;
}

}  // namespace reader

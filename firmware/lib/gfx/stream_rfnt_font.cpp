#include "stream_rfnt_font.h"

#include <cstring>
#include "progmem.h"

namespace gfx {

namespace {

// Sorted ascending: 26 most frequent CJK punctuation/quote codepoints whose advanceX may be
// either full-width or proportional depending on the source typeface (e.g. quotes in YaHei/WenKai).
static const uint16_t kCommonPunctCps[StreamRfntFont::kPunctCacheCount] INKSLIP_PROGMEM = {
    0x2014u,  // —
    0x2018u,  // ‘
    0x2019u,  // ’
    0x201Cu,  // “
    0x201Du,  // ”
    0x2026u,  // …
    0x3000u,  // 　 (ideographic space)
    0x3001u,  // 、
    0x3002u,  // 。
    0x3008u,  // 〈
    0x3009u,  // 〉
    0x300Au,  // 《
    0x300Bu,  // 》
    0x300Cu,  // 「
    0x300Du,  // 」
    0x300Eu,  // 『
    0x300Fu,  // 』
    0x3010u,  // 【
    0x3011u,  // 】
    0xFF01u,  // ！
    0xFF08u,  // （
    0xFF09u,  // ）
    0xFF0Cu,  // ，
    0xFF1Au,  // ：
    0xFF1Bu,  // ；
    0xFF1Fu,  // ？
};

int findCommonPunctSlot(uint32_t cp) {
    if (cp < 0x2014u || cp > 0xFF1Fu) return -1;
    int lo = 0;
    int hi = StreamRfntFont::kPunctCacheCount;
    while (lo < hi) {
        const int mid = lo + ((hi - lo) >> 1);
        const uint32_t v = INKSLIP_PGM_READ_U16(&kCommonPunctCps[mid]);
        if (v < cp) {
            lo = mid + 1;
        } else if (v > cp) {
            hi = mid;
        } else {
            return mid;
        }
    }
    return -1;
}

}  // namespace

template <uint16_t CacheSlots, size_t MaxGlyphBytes>
uint16_t BasicStreamRfntFont<CacheSlots, MaxGlyphBytes>::nextTick() const {
    if (useTick_ == 0xFFFFu) {
        // Halve ages on wrap so relative LRU ordering stays intact in 16 bits.
        for (uint16_t i = 0; i < kCacheSlots; ++i) {
            cache_[i].lastUsed = static_cast<uint16_t>(cache_[i].lastUsed >> 1);
        }
        useTick_ = 0x7FFFu;
    }
    return ++useTick_;
}

template <uint16_t CacheSlots, size_t MaxGlyphBytes>
bool BasicStreamRfntFont<CacheSlots, MaxGlyphBytes>::open(const core::IReadStream* stream) {
    close();
    if (!stream || stream->size() < sizeof(RfntHeader)) {
        return false;
    }
    RfntHeader h{};
    if (stream->readAt(0, reinterpret_cast<uint8_t*>(&h), sizeof(h)) != sizeof(h)) {
        return false;
    }
    if (std::memcmp(h.magic, "RFNT", 4) != 0 || h.version != 1) {
        return false;
    }
    const uint32_t streamSize = stream->size();
    const uint32_t maxEntries =
        (streamSize - static_cast<uint32_t>(sizeof(RfntHeader))) /
        static_cast<uint32_t>(sizeof(RfntGlyphEntry));
    if (h.glyphCount > maxEntries) {
        return false;
    }
    header_ = h;
    stream_ = stream;

    // Pre-cache ASCII advanceX (U+0020..U+007E) from the head of the sorted glyph table
    // so pagination never needs per-character Flash seeks for ASCII.
    std::memset(asciiAdv_, 0, sizeof(asciiAdv_));
    RfntGlyphEntry batch[16]{};
    uint32_t idx = 0;
    uint32_t searchLo = 0;
    while (idx < header_.glyphCount) {
        const uint32_t take = ((header_.glyphCount - idx) < 16u) ? (header_.glyphCount - idx) : 16u;
        const uint32_t off = static_cast<uint32_t>(sizeof(RfntHeader)) +
                             idx * static_cast<uint32_t>(sizeof(RfntGlyphEntry));
        const size_t want = take * sizeof(RfntGlyphEntry);
        if (stream_->readAt(off, reinterpret_cast<uint8_t*>(batch), want) != want) {
            break;
        }
        bool pastAscii = false;
        for (uint32_t i = 0; i < take; ++i) {
            const uint32_t cp = batch[i].codepoint;
            if (cp > 0x7Eu) {
                searchLo = idx + i;
                pastAscii = true;
                break;
            }
            if (cp >= 0x20u) {
                asciiAdv_[cp - 0x20u] = batch[i].advanceX;
            }
        }
        if (pastAscii) break;
        idx += take;
        searchLo = idx;
    }

    // Pre-cache exact advanceX for common CJK punctuation using monotonically advancing lower bound.
    std::memset(punctAdv_, 0, sizeof(punctAdv_));
    uint32_t cjkProbeLo = searchLo;
    for (uint8_t i = 0; i < kPunctCacheCount; ++i) {
        const uint16_t target = INKSLIP_PGM_READ_U16(&kCommonPunctCps[i]);
        uint32_t foundIdx = searchLo;
        RfntGlyphEntry e{};
        if (lowerBound(target, foundIdx, e, searchLo)) {
            if (e.codepoint == target) {
                punctAdv_[i] = e.advanceX;
            }
            searchLo = foundIdx;
            if (target < 0x4E00u) {
                cjkProbeLo = foundIdx;
            }
        } else {
            break;
        }
    }

    // Probe whether this font covers CJK Unified Ideographs (U+4E00..U+9FFF) and record their
    // actual em-width via lower-bound search (so ASCII-only .rfnt files do not report false CJK hits).
    cjkIdeographAdv_ = 0;
    uint32_t cjkIdx = cjkProbeLo;
    RfntGlyphEntry cjkEntry{};
    if (lowerBound(0x4E00u, cjkIdx, cjkEntry, cjkProbeLo) &&
        cjkEntry.codepoint >= 0x4E00u && cjkEntry.codepoint <= 0x9FFFu) {
        cjkIdeographAdv_ = (cjkEntry.advanceX > 0u) ? cjkEntry.advanceX : header_.pixelSize;
    }
    return true;
}

template <uint16_t CacheSlots, size_t MaxGlyphBytes>
void BasicStreamRfntFont<CacheSlots, MaxGlyphBytes>::close() {
    stream_ = nullptr;
    header_ = {};
    std::memset(asciiAdv_, 0, sizeof(asciiAdv_));
    std::memset(punctAdv_, 0, sizeof(punctAdv_));
    cjkIdeographAdv_ = 0;
    for (uint16_t i = 0; i < kCacheSlots; ++i) {
        cache_[i].valid = false;
    }
    useTick_ = 0;
    cacheHits_ = 0;
    cacheMisses_ = 0;
}

template <uint16_t CacheSlots, size_t MaxGlyphBytes>
bool BasicStreamRfntFont<CacheSlots, MaxGlyphBytes>::lowerBound(uint32_t codepoint, uint32_t& loOut,
                                RfntGlyphEntry& entryOut, uint32_t loStart) const {
    if (!stream_ || loStart >= header_.glyphCount) {
        loOut = header_.glyphCount;
        return false;
    }
    auto readEntry = [&](uint32_t index, RfntGlyphEntry& out) -> bool {
        const uint32_t off = static_cast<uint32_t>(sizeof(RfntHeader)) +
                             index * static_cast<uint32_t>(sizeof(RfntGlyphEntry));
        return stream_->readAt(off, reinterpret_cast<uint8_t*>(&out), sizeof(out)) == sizeof(out);
    };

    uint32_t lo = loStart;
    uint32_t hi = header_.glyphCount;
    bool haveHiEntry = false;
    RfntGlyphEntry hiEntry{};
    if (loStart > 0u) {
        // Monotonic callers (font open punctuation probe) advance the lower bound across
        // nearby sorted targets. Gallop forward first so tightly clustered codepoints take
        // a few reads instead of a full binary search over the remaining glyph table.
        RfntGlyphEntry first{};
        if (!readEntry(loStart, first)) {
            loOut = header_.glyphCount;
            return false;
        }
        if (first.codepoint >= codepoint) {
            loOut = loStart;
            entryOut = first;
            return true;
        }
        uint32_t known = loStart;
        uint32_t step = 1u;
        while (true) {
            if (step >= header_.glyphCount - known) {
                lo = known + 1u;
                hi = header_.glyphCount;
                break;
            }
            const uint32_t probe = known + step;
            RfntGlyphEntry e{};
            if (!readEntry(probe, e)) {
                loOut = header_.glyphCount;
                return false;
            }
            if (e.codepoint >= codepoint) {
                lo = known + 1u;
                hi = probe;
                hiEntry = e;
                haveHiEntry = true;
                break;
            }
            known = probe;
            step <<= 1u;
        }
        if (lo >= header_.glyphCount) {
            loOut = header_.glyphCount;
            return false;
        }
    }
    while (lo < hi) {
        const uint32_t mid = lo + ((hi - lo) >> 1);
        RfntGlyphEntry e{};
        if (!readEntry(mid, e)) {
            loOut = header_.glyphCount;
            return false;
        }
        if (e.codepoint < codepoint) {
            lo = mid + 1u;
        } else {
            hi = mid;
            hiEntry = e;
            haveHiEntry = true;
        }
    }
    loOut = lo;
    if (lo >= header_.glyphCount) {
        return false;
    }
    if (haveHiEntry) {
        entryOut = hiEntry;
        return true;
    }
    return readEntry(lo, entryOut);
}

template <uint16_t CacheSlots, size_t MaxGlyphBytes>
bool BasicStreamRfntFont<CacheSlots, MaxGlyphBytes>::findEntry(uint32_t codepoint,
                                                               RfntGlyphEntry& out) const {
    uint32_t idx = 0;
    return lowerBound(codepoint, idx, out, 0) && out.codepoint == codepoint;
}

template <uint16_t CacheSlots, size_t MaxGlyphBytes>
bool BasicStreamRfntFont<CacheSlots, MaxGlyphBytes>::measureAdvance(
    uint32_t codepoint, uint8_t& outAdvance) const {
    if (!stream_) return false;
    if (codepoint >= 0x20u && codepoint <= 0x7Eu) {
        const uint8_t adv = asciiAdv_[codepoint - 0x20u];
        if (adv != 0u) {
            outAdvance = adv;
            return true;
        }
        return false;
    }
    // CJK Unified Ideographs share a consistent em-width when present in this .rfnt.
    if (codepoint >= 0x4E00u && codepoint <= 0x9FFFu) {
        if (cjkIdeographAdv_ != 0u) {
            outAdvance = cjkIdeographAdv_;
            return true;
        }
        return false;
    }
    const int punctSlot = findCommonPunctSlot(codepoint);
    if (punctSlot >= 0) {
        const uint8_t adv = punctAdv_[punctSlot];
        if (adv != 0u) {
            outAdvance = adv;
            return true;
        }
        return false;
    }
    for (uint16_t i = 0; i < kCacheSlots; ++i) {
        if (cache_[i].valid && cache_[i].codepoint == codepoint) {
            outAdvance = cache_[i].advanceX;
            return true;
        }
    }
    RfntGlyphEntry e{};
    if (findEntry(codepoint, e)) {
        outAdvance = e.advanceX;
        return true;
    }
    return false;
}

template <uint16_t CacheSlots, size_t MaxGlyphBytes>
bool BasicStreamRfntFont<CacheSlots, MaxGlyphBytes>::loadGlyph(
    uint32_t codepoint, GlyphMetrics& out, uint8_t* scratchBuf, size_t scratchCap) const {
    if (!stream_) return false;

    // 1) Check fixed-capacity LRU cache
    uint16_t victim = 0;
    uint16_t oldestTick = 0xFFFFu;
    for (uint16_t i = 0; i < kCacheSlots; ++i) {
        if (cache_[i].valid && cache_[i].codepoint == codepoint) {
            cache_[i].lastUsed = nextTick();
            ++cacheHits_;
            out.width = cache_[i].width;
            out.height = cache_[i].height;
            out.advanceX = cache_[i].advanceX;
            out.offsetY = cache_[i].offsetY;
            out.bitmap = (cache_[i].bitmapLen > 0) ? cache_[i].bitmap : nullptr;
            return true;
        }
        if (!cache_[i].valid) {
            victim = i;
            oldestTick = 0;
        } else if (oldestTick > 0 && cache_[i].lastUsed < oldestTick) {
            oldestTick = cache_[i].lastUsed;
            victim = i;
        }
    }

    // 2) Cache miss: binary search in stream
    ++cacheMisses_;
    RfntGlyphEntry e{};
    if (!findEntry(codepoint, e)) {
        return false;
    }

    const size_t rowBytes = (static_cast<size_t>(e.width) + 7u) / 8u;
    const size_t bmpBytes = rowBytes * static_cast<size_t>(e.height);
    const uint32_t streamSize = stream_->size();
    if (bmpBytes > streamSize || e.bitmapOffset > streamSize - bmpBytes) {
        return false;
    }

    // Store in LRU slot if it fits; otherwise read directly into caller scratch buffer
    if (bmpBytes <= kMaxGlyphBytes) {
        CacheSlot& slot = cache_[victim];
        // A short read may already have overwritten part of the victim bitmap.
        // Invalidate it first so a failed miss cannot return corrupted old data.
        slot.valid = false;
        if (bmpBytes > 0 && stream_->readAt(e.bitmapOffset, slot.bitmap, bmpBytes) != bmpBytes) {
            return false;
        }
        slot.codepoint = codepoint;
        slot.lastUsed = nextTick();
        slot.width = e.width;
        slot.height = e.height;
        slot.advanceX = e.advanceX;
        slot.offsetY = e.offsetY;
        slot.bitmapLen = static_cast<uint8_t>(bmpBytes);
        slot.valid = true;

        out.width = slot.width;
        out.height = slot.height;
        out.advanceX = slot.advanceX;
        out.offsetY = slot.offsetY;
        out.bitmap = (bmpBytes > 0) ? slot.bitmap : nullptr;
        return true;
    }

    if (!scratchBuf || bmpBytes > scratchCap) {
        return false;
    }
    if (bmpBytes > 0 && stream_->readAt(e.bitmapOffset, scratchBuf, bmpBytes) != bmpBytes) {
        return false;
    }
    out.width = e.width;
    out.height = e.height;
    out.advanceX = e.advanceX;
    out.offsetY = e.offsetY;
    out.bitmap = (bmpBytes > 0) ? scratchBuf : nullptr;
    return true;
}

template class BasicStreamRfntFont<36u, 72u>;
template class BasicStreamRfntFont<8u, 72u>;

}  // namespace gfx

#include "stream_rfnt_font.h"

#include <cstring>

namespace gfx {

bool StreamRfntFont::open(const hal::IReadStream* stream) {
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
    const uint32_t tableBytes = h.glyphCount * static_cast<uint32_t>(sizeof(RfntGlyphEntry));
    if (sizeof(RfntHeader) + tableBytes > stream->size()) {
        return false;
    }
    header_ = h;
    stream_ = stream;

    // Pre-cache ASCII advanceX (U+0020..U+007E) from the head of the sorted glyph table
    // so pagination never needs per-character Flash seeks for ASCII.
    std::memset(asciiAdv_, 0, sizeof(asciiAdv_));
    RfntGlyphEntry batch[16]{};
    uint32_t idx = 0;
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
                pastAscii = true;
                break;
            }
            if (cp >= 0x20u) {
                asciiAdv_[cp - 0x20u] = batch[i].advanceX;
            }
        }
        if (pastAscii) break;
        idx += take;
    }
    return true;
}

void StreamRfntFont::close() {
    stream_ = nullptr;
    header_ = {};
    std::memset(asciiAdv_, 0, sizeof(asciiAdv_));
    for (uint16_t i = 0; i < kCacheSlots; ++i) {
        cache_[i].valid = false;
    }
    useTick_ = 0;
    cacheHits_ = 0;
    cacheMisses_ = 0;
}

bool StreamRfntFont::findEntry(uint32_t codepoint, RfntGlyphEntry& out) const {
    if (!stream_ || header_.glyphCount == 0) {
        return false;
    }
    uint32_t lo = 0;
    uint32_t hi = header_.glyphCount;
    while (lo < hi) {
        const uint32_t mid = lo + ((hi - lo) >> 1);
        const uint32_t off = static_cast<uint32_t>(sizeof(RfntHeader)) +
                             mid * static_cast<uint32_t>(sizeof(RfntGlyphEntry));
        RfntGlyphEntry e{};
        if (stream_->readAt(off, reinterpret_cast<uint8_t*>(&e), sizeof(e)) != sizeof(e)) {
            return false;
        }
        if (e.codepoint < codepoint) {
            lo = mid + 1;
        } else if (e.codepoint > codepoint) {
            hi = mid;
        } else {
            out = e;
            return true;
        }
    }
    return false;
}

bool StreamRfntFont::measureAdvance(uint32_t codepoint, uint8_t& outAdvance) const {
    if (!stream_) return false;
    if (codepoint >= 0x20u && codepoint <= 0x7Eu) {
        const uint8_t adv = asciiAdv_[codepoint - 0x20u];
        if (adv != 0u) {
            outAdvance = adv;
            return true;
        }
        return false;
    }
    // Standard CJK ideographs and full-width punctuation share fixed em-width advanceX == pixelSize.
    if ((codepoint >= 0x4E00u && codepoint <= 0x9FFFu) ||
        (codepoint >= 0x3000u && codepoint <= 0x303Fu) ||
        (codepoint >= 0xFF01u && codepoint <= 0xFF5Eu) ||
        codepoint == 0x2014u || codepoint == 0x2018u || codepoint == 0x2019u ||
        codepoint == 0x201Cu || codepoint == 0x201Du || codepoint == 0x2026u) {
        outAdvance = header_.pixelSize;
        return true;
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

bool StreamRfntFont::loadGlyph(uint32_t codepoint, GlyphMetrics& out,
                               uint8_t* scratchBuf, size_t scratchCap) const {
    if (!stream_) return false;

    // 1) Check fixed-capacity LRU cache
    uint16_t victim = 0;
    uint32_t oldestTick = 0xFFFFFFFFu;
    for (uint16_t i = 0; i < kCacheSlots; ++i) {
        if (cache_[i].valid && cache_[i].codepoint == codepoint) {
            cache_[i].lastUsed = ++useTick_;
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
    if (e.bitmapOffset + bmpBytes > stream_->size()) {
        return false;
    }

    // Store in LRU slot if it fits; otherwise read directly into caller scratch buffer
    if (bmpBytes <= kMaxGlyphBytes) {
        CacheSlot& slot = cache_[victim];
        if (bmpBytes > 0 && stream_->readAt(e.bitmapOffset, slot.bitmap, bmpBytes) != bmpBytes) {
            return false;
        }
        slot.codepoint = codepoint;
        slot.lastUsed = ++useTick_;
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

}  // namespace gfx

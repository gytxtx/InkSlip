#include "book_state.h"
#include "record_store.h"
#include "types.h"

#include <cstring>

namespace reader {

namespace {
bool checksumWindow(const core::IReadStream& stream, uint32_t offset, size_t len, uint32_t& outHash) {
    uint32_t hash = 2166136261u;
    uint8_t chunk[64];
    size_t done = 0;
    while (done < len) {
        const size_t take = (len - done) < sizeof(chunk) ? (len - done) : sizeof(chunk);
        if (!stream.readExact(offset + static_cast<uint32_t>(done), chunk, take)) return false;
        hash = core::checksum32Update(hash, chunk, take);
        done += take;
    }
    outHash = hash;
    return true;
}
}  // namespace

bool computeBookIdentity(const core::IReadStream& stream, const char* path, BookIdentity& result) {
    BookIdentity id{};
    id.fileSize = stream.size();
    id.pathHash = path ? core::fnv1a32(path) : 0u;
    constexpr size_t kSampleBytes = 256u;
    const size_t n = id.fileSize < kSampleBytes ? id.fileSize : kSampleBytes;
    if (!checksumWindow(stream, 0u, n, id.headHash)) return false;
    id.tailHash = id.headHash;
    if (id.fileSize > n) {
        const uint32_t tail = id.fileSize - static_cast<uint32_t>(n);
        if (!checksumWindow(stream, tail, n, id.tailHash)) return false;
        if (tail > n) {
            if (!checksumWindow(stream, tail / 2u, n, id.middleHash)) return false;
        }
    }
    result = id;
    return true;
}

uint32_t alignOffsetToCharBoundary(const core::IReadStream& stream, TextEncoding encoding,
                                   uint32_t offset, uint8_t bomBytes) {
    const uint32_t total = stream.size();
    const uint32_t minOff = bomBytes <= total ? static_cast<uint32_t>(bomBytes) : total;
    if (offset <= minOff) return minOff;
    if (offset >= total) return total;

    if (isUtf16(encoding)) {
        // Align to 2-byte code-unit boundary relative to BOM.
        uint32_t aligned = minOff + (((offset - minOff) / 2u) * 2u);
        if (aligned + 2u > total) {
            return aligned >= minOff + 2u ? aligned - 2u : minOff;
        }
        uint8_t unitBytes[2]{};
        if (stream.readAt(aligned, unitBytes, 2u) == 2u) {
            const uint16_t unit = (encoding == TextEncoding::kUtf16LE)
                                      ? static_cast<uint16_t>(unitBytes[0] | (unitBytes[1] << 8))
                                      : static_cast<uint16_t>((unitBytes[0] << 8) | unitBytes[1]);
            // Never resume on a trailing low surrogate (U+DC00..U+DFFF); step back to high surrogate.
            if (unit >= 0xDC00u && unit <= 0xDFFFu && aligned >= minOff + 2u) {
                uint8_t prevBytes[2]{};
                if (stream.readAt(aligned - 2u, prevBytes, 2u) == 2u) {
                    const uint16_t prev = (encoding == TextEncoding::kUtf16LE)
                                              ? static_cast<uint16_t>(prevBytes[0] | (prevBytes[1] << 8))
                                              : static_cast<uint16_t>((prevBytes[0] << 8) | prevBytes[1]);
                    if (prev >= 0xD800u && prev <= 0xDBFFu) {
                        aligned -= 2u;
                    }
                }
            }
        }
        return aligned;
    }

    // UTF-8: if offset lands on a continuation byte (10xxxxxx), walk back at most 3 bytes.
    uint32_t cur = offset;
    for (uint8_t back = 0u; back < 3u && cur > minOff; ++back) {
        uint8_t b = 0u;
        if (stream.readAt(cur, &b, 1u) != 1u) break;
        if ((b & 0xC0u) != 0x80u) break;
        --cur;
    }
    return cur;
}

void BookState::alignAllOffsets(const core::IReadStream& stream, TextEncoding encoding, uint8_t bomBytes) {
    if (hasResume_) {
        resume_ = alignOffsetToCharBoundary(stream, encoding, resume_, bomBytes);
    }
    for (uint8_t i = 0; i < count_; ++i) {
        offsets_[i] = alignOffsetToCharBoundary(stream, encoding, offsets_[i], bomBytes);
    }
}

bool BookState::toggleBookmark(uint32_t byteOffset) {
    for (uint8_t i = 0; i < count_; ++i) {
        if (offsets_[i] == byteOffset) {
            for (uint8_t j = i; j + 1u < count_; ++j) {
                offsets_[j] = offsets_[j + 1u];
            }
            --count_;
            return false;  // Removed
        }
    }
    if (count_ >= kMaxBookmarks) return false;
    uint8_t pos = count_;
    while (pos > 0u && offsets_[pos - 1u] > byteOffset) {
        offsets_[pos] = offsets_[pos - 1u];
        --pos;
    }
    offsets_[pos] = byteOffset;
    ++count_;
    return true;  // Added
}

bool BookState::containsBookmark(uint32_t byteOffset) const {
    for (uint8_t i = 0; i < count_; ++i) {
        if (offsets_[i] == byteOffset) return true;
    }
    return false;
}

bool BookState::decode(const Record& record, size_t got, const BookIdentity& identity) {
    if (got != sizeof(Record)) return false;
    if (std::memcmp(record.header.magic, "BKST", 4) != 0) return false;
    if (record.header.version != kFormatVersion || record.header.count > kMaxBookmarks) return false;
    if (record.header.fileSize != identity.fileSize ||
        record.header.headHash != identity.headHash ||
        record.header.tailHash != identity.tailHash ||
        record.header.middleHash != identity.middleHash) {
        return false;
    }
    if (record.header.preference > static_cast<uint16_t>(EncodingPreference::kUtf16BE)) return false;

    const uint32_t expected = core::checksum32(
        reinterpret_cast<const uint8_t*>(&record), sizeof(Record) - sizeof(record.checksum));
    if (record.checksum != expected) return false;

    count_ = record.header.count;
    for (uint8_t i = 0; i < count_; ++i) {
        if (record.offsets[i] > identity.fileSize) return false;
        offsets_[i] = record.offsets[i];
    }
    resume_ = record.resume <= identity.fileSize ? record.resume : 0u;
    hasResume_ = true;
    preference_ = static_cast<EncodingPreference>(record.header.preference);
    return true;
}

bool BookState::load(const core::IRecordStore& store, const BookIdentity& identity) {
    clear();
    Record rec{};
    auto validator = [&](size_t got) { return decode(rec, got, identity); };
    return vfs::loadWithBackup(store, reinterpret_cast<uint8_t*>(&rec), sizeof(rec), validator);
}

bool BookState::save(core::IRecordStore& store, const BookIdentity& identity) const {
    Record rec{};
    std::memcpy(rec.header.magic, "BKST", 4);
    rec.header.version = kFormatVersion;
    rec.header.count = count_;
    rec.header.preference = static_cast<uint16_t>(preference_);
    rec.header.fileSize = identity.fileSize;
    rec.header.headHash = identity.headHash;
    rec.header.tailHash = identity.tailHash;
    rec.header.middleHash = identity.middleHash;
    for (uint8_t i = 0; i < count_; ++i) {
        rec.offsets[i] = offsets_[i];
    }
    rec.resume = resume_;
    rec.checksum = core::checksum32(
        reinterpret_cast<const uint8_t*>(&rec), sizeof(Record) - sizeof(rec.checksum));
    return store.replace(reinterpret_cast<const uint8_t*>(&rec), sizeof(rec));
}

}  // namespace reader

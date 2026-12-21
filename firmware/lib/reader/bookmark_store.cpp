#include "bookmark_store.h"

#include <cstring>

namespace reader {

bool BookmarkStore::load(const hal::IIndexStore& store, uint32_t fileSize) {
    clear();
    Record record{};
    return hal::loadWithBackup(
        store, reinterpret_cast<uint8_t*>(&record), sizeof(record),
        [&](size_t n) { return decode(record, n, fileSize); });
}

bool BookmarkStore::decode(const Record& r, size_t n, uint32_t fileSize) {
    const Header& h = r.header;
    if (n < sizeof(Header) || std::memcmp(h.magic, "RBMK", 4) ||
        h.fileSize != fileSize || h.count > kMaxBookmarks) return false;
    if (h.version == 1) {
        if (n != sizeof(Header) + h.count * sizeof(uint32_t)) return false;
    } else if (h.version == 2 || h.version == 3) {
        if (h.version == 3 && h.preference > static_cast<uint16_t>(EncodingPreference::kUtf16BE))
            return false;
        if (n != sizeof(Record) || r.checksum != hal::checksum32(&r, offsetof(Record, checksum)) ||
            (r.resume && r.resume >= fileSize)) return false;
    } else return false;
    for (uint8_t i = 0; i < h.count; ++i) {
        if (r.offsets[i] >= fileSize || (i && r.offsets[i] <= r.offsets[i-1])) return false;
    }
    std::memcpy(offsets_, r.offsets, h.count * sizeof(uint32_t));
    count_ = h.count;
    if (h.version >= 2) setResume(r.resume);
    if (h.version == 3) preference_ = static_cast<EncodingPreference>(h.preference);
    return true;
}

bool BookmarkStore::save(hal::IIndexStore& store, uint32_t fileSize) const {
    Record r{};
    std::memcpy(r.header.magic, "RBMK", 4);
    r.header.version = 3;
    r.header.preference = static_cast<uint16_t>(preference_);
    r.header.count = count_;
    r.header.fileSize = fileSize;
    std::memcpy(r.offsets, offsets_, count_ * sizeof(uint32_t));
    r.resume = resume_;
    r.checksum = hal::checksum32(&r, offsetof(Record, checksum));
    return store.replace(reinterpret_cast<const uint8_t*>(&r), sizeof(r));
}

bool BookmarkStore::contains(uint32_t byteOffset) const {
    for (uint8_t i = 0; i < count_; ++i) {
        if (offsets_[i] == byteOffset) return true;
    }
    return false;
}

bool BookmarkStore::toggle(uint32_t byteOffset) {
    for (uint8_t i = 0; i < count_; ++i) {
        if (offsets_[i] == byteOffset) {
            for (uint8_t j = i; j + 1 < count_; ++j) {
                offsets_[j] = offsets_[j + 1];
            }
            --count_;
            return false;  // Removed
        }
    }
    if (count_ >= kMaxBookmarks) {
        return false;
    }
    // Insert sorted
    uint8_t pos = count_;
    while (pos > 0 && offsets_[pos - 1] > byteOffset) {
        offsets_[pos] = offsets_[pos - 1];
        --pos;
    }
    offsets_[pos] = byteOffset;
    ++count_;
    return true;  // Added
}

}  // namespace reader

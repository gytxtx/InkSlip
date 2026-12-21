#include "book_state.h"
#include "record_store.h"
#include "types.h"

#include <cstring>

namespace reader {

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

bool BookState::decode(const Record& record, size_t got, uint32_t fileSize) {
    if (got != sizeof(Record)) return false;
    if (std::memcmp(record.header.magic, "BKST", 4) != 0) return false;
    if (record.header.version != 2u || record.header.count > kMaxBookmarks) return false;
    if (record.header.fileSize != fileSize) return false;
    if (record.header.preference > static_cast<uint16_t>(EncodingPreference::kUtf16BE)) return false;

    const uint32_t expected = core::checksum32(
        reinterpret_cast<const uint8_t*>(&record), sizeof(Record) - sizeof(record.checksum));
    if (record.checksum != expected) return false;

    count_ = record.header.count;
    for (uint8_t i = 0; i < count_; ++i) {
        if (record.offsets[i] > fileSize) return false;
        offsets_[i] = record.offsets[i];
    }
    resume_ = record.resume <= fileSize ? record.resume : 0u;
    hasResume_ = true;
    preference_ = static_cast<EncodingPreference>(record.header.preference);
    return true;
}

bool BookState::load(const core::IRecordStore& store, uint32_t fileSize) {
    clear();
    Record rec{};
    auto validator = [&](size_t got) { return decode(rec, got, fileSize); };
    return vfs::loadWithBackup(store, reinterpret_cast<uint8_t*>(&rec), sizeof(rec), validator);
}

bool BookState::save(core::IRecordStore& store, uint32_t fileSize) const {
    Record rec{};
    std::memcpy(rec.header.magic, "BKST", 4);
    rec.header.version = 2u;
    rec.header.count = count_;
    rec.header.preference = static_cast<uint16_t>(preference_);
    rec.header.fileSize = fileSize;
    for (uint8_t i = 0; i < count_; ++i) {
        rec.offsets[i] = offsets_[i];
    }
    rec.resume = resume_;
    rec.checksum = core::checksum32(
        reinterpret_cast<const uint8_t*>(&rec), sizeof(Record) - sizeof(rec.checksum));
    return store.replace(reinterpret_cast<const uint8_t*>(&rec), sizeof(rec));
}

}  // namespace reader

#pragma once

#include <cstdint>
#include <cstring>
#include "stream_if.h"

namespace services {

// Offline bistable "InkSlip" memo/business card displayed during zero-power deep sleep.
struct SleepNote {
    static constexpr uint32_t kMagic = 0x534C4950u;  // "SLIP"
    static constexpr uint16_t kVersion = 1u;

    char title[40] = {};
    char body[240] = {};
    char qrPayload[96] = {};

    bool hasData() const {
        return title[0] != '\0' || body[0] != '\0' || qrPayload[0] != '\0';
    }

    void clear() {
        title[0] = '\0';
        body[0] = '\0';
        qrPayload[0] = '\0';
    }
};

class SleepNoteStore {
public:
#pragma pack(push, 1)
    struct Record {
        uint32_t magic;
        uint16_t version;
        uint16_t reserved;
        SleepNote note;
        uint32_t checksum;
    };
#pragma pack(pop)

    static bool load(const hal::IIndexStore& store, SleepNote& out) {
        Record rec{};
        auto decode = [&](size_t got) {
            if (got != sizeof(rec) || rec.magic != SleepNote::kMagic ||
                rec.version != SleepNote::kVersion) {
                return false;
            }
            const uint32_t expected = hal::checksum32(
                reinterpret_cast<const uint8_t*>(&rec), sizeof(rec) - sizeof(rec.checksum));
            return rec.checksum == expected;
        };
        if (!hal::loadWithBackup(store, reinterpret_cast<uint8_t*>(&rec), sizeof(rec), decode)) {
            out.clear();
            return false;
        }
        rec.note.title[sizeof(rec.note.title) - 1] = '\0';
        rec.note.body[sizeof(rec.note.body) - 1] = '\0';
        rec.note.qrPayload[sizeof(rec.note.qrPayload) - 1] = '\0';
        out = rec.note;
        return true;
    }

    static bool save(hal::IIndexStore& store, const SleepNote& note) {
        Record rec{};
        rec.magic = SleepNote::kMagic;
        rec.version = SleepNote::kVersion;
        rec.reserved = 0u;
        rec.note = note;
        rec.note.title[sizeof(rec.note.title) - 1] = '\0';
        rec.note.body[sizeof(rec.note.body) - 1] = '\0';
        rec.note.qrPayload[sizeof(rec.note.qrPayload) - 1] = '\0';
        rec.checksum = hal::checksum32(
            reinterpret_cast<const uint8_t*>(&rec), sizeof(rec) - sizeof(rec.checksum));
        return store.replace(reinterpret_cast<const uint8_t*>(&rec), sizeof(rec));
    }
};

}  // namespace services

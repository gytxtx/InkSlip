#pragma once

#include <cstdint>
#include <cstring>
#include "interfaces.h"
#include "record_store.h"

namespace services {

// Offline bistable MemoSlip displayed on StandbyScreen during zero-power deep sleep (GLOSSARY: MemoSlip).
// Stored at /var/state/memo.bin via dual-copy VfsRecordStore.
struct MemoSlip {
    static constexpr uint32_t kMagic = 0x4D454D4Fu;  // "MEMO"
    static constexpr uint16_t kVersion = 2u;

    char title[40];
    char body[240];
    char qrPayload[96];

    bool hasData() const {
        return title[0] != '\0' || body[0] != '\0' || qrPayload[0] != '\0';
    }

    void clear() {
        std::memset(this, 0, sizeof(*this));
    }
};

class MemoSlipStore {
public:
#pragma pack(push, 1)
    struct Record {
        uint32_t magic;
        uint16_t version;
        uint16_t reserved;
        MemoSlip slip;
        uint32_t checksum;
    };
#pragma pack(pop)

    static bool load(const core::IRecordStore& store, MemoSlip& out) {
        Record rec{};
        auto decode = [&](size_t got) {
            if (got != sizeof(rec) || rec.magic != MemoSlip::kMagic ||
                rec.version != MemoSlip::kVersion) {
                return false;
            }
            const uint32_t expected = core::checksum32(
                reinterpret_cast<const uint8_t*>(&rec), sizeof(rec) - sizeof(rec.checksum));
            return rec.checksum == expected;
        };
        if (!vfs::loadWithBackup(store, reinterpret_cast<uint8_t*>(&rec), sizeof(rec), decode)) {
            out.clear();
            return false;
        }
        rec.slip.title[sizeof(rec.slip.title) - 1] = '\0';
        rec.slip.body[sizeof(rec.slip.body) - 1] = '\0';
        rec.slip.qrPayload[sizeof(rec.slip.qrPayload) - 1] = '\0';
        out = rec.slip;
        return true;
    }

    static bool save(core::IRecordStore& store, const MemoSlip& slip) {
        Record rec{};
        rec.magic = MemoSlip::kMagic;
        rec.version = MemoSlip::kVersion;
        rec.reserved = 0u;
        rec.slip = slip;
        rec.slip.title[sizeof(rec.slip.title) - 1] = '\0';
        rec.slip.body[sizeof(rec.slip.body) - 1] = '\0';
        rec.slip.qrPayload[sizeof(rec.slip.qrPayload) - 1] = '\0';
        rec.checksum = core::checksum32(
            reinterpret_cast<const uint8_t*>(&rec), sizeof(rec) - sizeof(rec.checksum));
        return store.replace(reinterpret_cast<const uint8_t*>(&rec), sizeof(rec));
    }
};

}  // namespace services

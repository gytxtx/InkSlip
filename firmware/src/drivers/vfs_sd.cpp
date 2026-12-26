#include "vfs_sd.h"

#include "boards/board_select.h"
#include "fhs_paths.h"
#include "platform/platform_hal.h"

#if INKSLIP_TARGET_EMBEDDED
#include <Arduino.h>
#include <SPI.h>
#if defined(FIRMWARE_TARGET_ESP8266)
#include <SdFat.h>
#else
#include <SD.h>
#endif
#include <cstdio>
#include <cstring>
#include <new>

#include "partition_table.h"

namespace drivers {

#if defined(FIRMWARE_TARGET_ESP8266)

namespace {

constexpr uint8_t kVolumeCacheSlots = 2u;

uint8_t probeSdCmd0(int8_t csPin) {
    if (csPin < 0) return 0xFFu;
    SPI.beginTransaction(SPISettings(400000, MSBFIRST, SPI_MODE0));
    for (uint8_t i = 0; i < 10; ++i) SPI.transfer(0xFF);
    uint8_t r1 = 0xFF;
    for (uint8_t attempt = 0; attempt < 8; ++attempt) {
        digitalWrite(csPin, LOW);
        SPI.transfer(0xFF);
        SPI.transfer(0x40);
        SPI.transfer(0x00);
        SPI.transfer(0x00);
        SPI.transfer(0x00);
        SPI.transfer(0x00);
        SPI.transfer(0x95);
        r1 = 0xFF;
        for (uint8_t i = 0; i < 16; ++i) {
            r1 = SPI.transfer(0xFF);
            if ((r1 & 0x80u) == 0u) break;
        }
        digitalWrite(csPin, HIGH);
        SPI.transfer(0xFF);
        if (r1 == 0x01u) break;
        delay(5);
    }
    SPI.endTransaction();
    return r1;
}

bool probeSdCmd13(int8_t csPin) {
    if (csPin < 0) return false;
    SPI.beginTransaction(SPISettings(400000u, MSBFIRST, SPI_MODE0));
    digitalWrite(csPin, LOW);
    SPI.transfer(0xFFu);
    SPI.transfer(0x40u | 13u);
    SPI.transfer(0x00u);
    SPI.transfer(0x00u);
    SPI.transfer(0x00u);
    SPI.transfer(0x00u);
    SPI.transfer(0xFFu);
    uint8_t r1 = 0xFFu;
    for (uint8_t i = 0; i < 16u; ++i) {
        r1 = SPI.transfer(0xFFu);
        if ((r1 & 0x80u) == 0u) break;
    }
    if ((r1 & 0x80u) == 0u) (void)SPI.transfer(0xFFu);
    digitalWrite(csPin, HIGH);
    SPI.transfer(0xFFu);
    SPI.endTransaction();
    return (r1 & 0x80u) == 0u;
}

void sendCmd16BlockLen512(uint8_t csPin) {
    SPI.beginTransaction(SPISettings(400000u, MSBFIRST, SPI_MODE0));
    digitalWrite(csPin, LOW);
    SPI.transfer(0xFFu);
    SPI.transfer(0x40u | 16u);
    SPI.transfer(0x00u);
    SPI.transfer(0x00u);
    SPI.transfer(0x02u);
    SPI.transfer(0x00u);
    SPI.transfer(0xFFu);
    for (uint8_t i = 0; i < 16u; ++i) {
        if ((SPI.transfer(0xFFu) & 0x80u) == 0u) break;
    }
    digitalWrite(csPin, HIGH);
    SPI.transfer(0xFFu);
    SPI.endTransaction();
}

bool isFatKind(vfs::PartitionFsKind fs) {
    return fs == vfs::PartitionFsKind::kFat12 || fs == vfs::PartitionFsKind::kFat16 ||
           fs == vfs::PartitionFsKind::kFat32;
}

}  // namespace

struct VfsSd::Impl {
    struct LbaBlockDevice final : public BlockDeviceInterface {
        SdSpiCard* card = nullptr;
        uint32_t startLba = 0u;
        uint32_t count = 0u;

        bool isBusy() override { return card ? card->isBusy() : true; }
        bool readSector(uint32_t sector, uint8_t* dst) override {
            if (!card || sector >= count) return false;
            return card->readSector(startLba + sector, dst);
        }
        bool readSectors(uint32_t sector, uint8_t* dst, size_t ns) override {
            if (!card || sector >= count || ns > count - sector) return false;
            return card->readSectors(startLba + sector, dst, ns);
        }
        uint32_t sectorCount() override { return count; }
        bool syncDevice() override { return card ? card->syncDevice() : false; }
        bool writeSector(uint32_t sector, const uint8_t* src) override {
            if (!card || sector >= count) return false;
            return card->writeSector(startLba + sector, src);
        }
        bool writeSectors(uint32_t sector, const uint8_t* src, size_t ns) override {
            if (!card || sector >= count || ns > count - sector) return false;
            return card->writeSectors(startLba + sector, src, ns);
        }
    };

    struct ScanReader final : public vfs::ISectorReader {
        explicit ScanReader(const LbaBlockDevice* d) : dev(d) {}
        const LbaBlockDevice* dev = nullptr;
        uint32_t sectorCount() const override { return dev ? dev->count : 0u; }
        bool readSector(uint32_t lba, uint8_t* dst) const override {
            if (!dev || !dev->card || lba >= dev->count) return false;
            return dev->card->readSector(dev->startLba + lba, dst);
        }
    };

    struct Backend final : public core::IVfsBackend {
        Impl* owner = nullptr;
        uint8_t number = 0u;

        bool isMounted() const override;
        bool isReadOnly() const override;
        core::VfsStat stat(const char* relPath) const override;
        size_t readAt(const char* relPath, uint32_t offset, uint8_t* dst, size_t len) const override;
        bool writeAll(const char* relPath, const uint8_t* data, size_t len) override;
        core::IStreamWriter* openWriteStream(const char* relPath) override;
        bool mkdir(const char* relPath) override;
        bool remove(const char* relPath) override;
        bool rename(const char* oldRelPath, const char* newRelPath) override;
        size_t listDir(const char* relPath, core::VfsDirEntry* out, size_t maxEntries) const override;
        core::StorageStats storageStats() const override;
    };

    struct VolumeSlot {
        FatVolume* vol = nullptr;
        LbaBlockDevice dev{};
        uint8_t number = 0u;
        uint32_t lastUse = 0u;
    };

    class StreamWriter final : public core::IStreamWriter {
    public:
        bool open(Impl* owner, uint8_t partNumber, const char* relPath);
        bool write(const uint8_t* data, size_t len) override;
        bool commit() override;
        void abort() override;
        bool pendingAbort() const { return state_ == State::kAborting; }
        bool idle() const { return state_ == State::kIdle; }
        uint8_t number() const { return number_; }

    private:
        enum class State : uint8_t { kIdle, kWriting, kAborting };
        bool publishLocked(FatVolume* vol);
        void discardLocked(FatVolume* vol);

        Impl* owner_ = nullptr;
        int8_t slot_ = -1;
        uint8_t number_ = 0u;
        FatFile file_{};
        char path_[160]{};
        char part_[168]{};
        uint32_t bytes_ = 0u;
        State state_ = State::kIdle;
        uint8_t removeRetries_ = 0u;
    };

    explicit Impl(BusManager& b) : bus(b) {}

    BusManager& bus;
    vfs::MountTable* vfs = nullptr;
    bool configured = false;
    bool enabled = true;
    uint32_t maxFreqHz = board::kSdFreqHighHz;
    uint32_t mountHz = 0u;
    bool readOnly = true;
    bool cardReady = false;
    bool cardLost = false;
    bool tableReady = false;
    uint32_t tableSig = 0u;
    mutable uint32_t maxReadUs = 0u;
    uint32_t useCounter = 0u;

    SdSpiCard card_{};
    VolumeSlot slots[kVolumeCacheSlots]{};
    int8_t activeWriterSlot_ = -1;
    StreamWriter writer_{};

    core::PartitionInfo info[vfs::kMaxPartitionDescriptors]{};
    bool freeStatsValid[vfs::kMaxPartitionDescriptors]{};
    uint8_t infoCount = 0u;
    Backend backends[vfs::kMaxPartitionDescriptors]{};
    uint8_t sector[512]{};
    FatFile readFile_{};
    FatFile dirFile_{};
    FatFile entFile_{};

    int findInfoByNumber(uint8_t number) const {
        for (uint8_t i = 0u; i < infoCount; ++i) {
            if (info[i].number == number) return static_cast<int>(i);
        }
        return -1;
    }

    bool probeCardAliveLocked() {
        if (!cardReady) return false;
        if (probeSdCmd13(board::kPinSdCs)) return true;
        cardLost = true;
        cardReady = false;
        tableReady = false;
        return false;
    }

    void unmountSlotLocked(uint8_t idx) {
        if (idx >= kVolumeCacheSlots) return;
        if (slots[idx].vol) {
            delete slots[idx].vol;
            slots[idx].vol = nullptr;
        }
        slots[idx].number = 0u;
        slots[idx].lastUse = 0u;
        slots[idx].dev = {};
    }

    void unmountVolumesLocked() {
        for (uint8_t i = 0u; i < kVolumeCacheSlots; ++i) unmountSlotLocked(i);
        activeWriterSlot_ = -1;
    }

    void unmountVfsMountsLocked() {
        if (!vfs) return;
        for (uint8_t i = 0u; i < infoCount; ++i) {
            if (info[i].state == core::PartitionState::kMounted || info[i].path[0]) {
                if (info[i].path[0]) (void)vfs->unmount(info[i].path);
            }
        }
    }

    void clearAllLocked() {
        unmountVolumesLocked();
        unmountVfsMountsLocked();
        for (uint8_t i = 0u; i < vfs::kMaxPartitionDescriptors; ++i) {
            info[i] = {};
            freeStatsValid[i] = false;
            backends[i].owner = this;
            backends[i].number = 0u;
        }
        infoCount = 0u;
        tableSig = 0u;
        tableReady = false;
    }

    bool initCardLocked() {
        if constexpr (!board::kHasSdSlot || board::kPinSdCs < 0) return false;
        const uint32_t ladder[3] = {board::kSdFreqHighHz, board::kSdFreqMidHz, board::kSdFreqLowHz};
        for (uint32_t hz : ladder) {
            if (hz > maxFreqHz) continue;
            if (probeSdCmd0(board::kPinSdCs) != 0x01u) return false;
            SdSpiConfig cfg(board::kPinSdCs, SHARED_SPI, hz);
            if (card_.begin(cfg)) {
                mountHz = hz;
                cardReady = true;
                cardLost = false;
                return true;
            }
            sendCmd16BlockLen512(static_cast<uint8_t>(board::kPinSdCs));
        }
        return false;
    }

    int8_t ensureSlotLocked(uint8_t number, bool allowEvict) {
        if (!tableReady || cardLost) return -1;
        for (uint8_t i = 0u; i < kVolumeCacheSlots; ++i) {
            if (slots[i].vol && slots[i].number == number) {
                slots[i].lastUse = ++useCounter;
                return static_cast<int8_t>(i);
            }
        }
        const int infoIdx = findInfoByNumber(number);
        if (infoIdx < 0 || info[infoIdx].state != core::PartitionState::kMounted) return -1;
        int8_t chosen = -1;
        for (uint8_t i = 0u; i < kVolumeCacheSlots; ++i) {
            if (!slots[i].vol) {
                chosen = static_cast<int8_t>(i);
                break;
            }
        }
        if (chosen < 0 && allowEvict) {
            uint32_t oldest = UINT32_MAX;
            for (uint8_t i = 0u; i < kVolumeCacheSlots; ++i) {
                if (activeWriterSlot_ == static_cast<int8_t>(i)) continue;
                if (slots[i].lastUse < oldest) {
                    oldest = slots[i].lastUse;
                    chosen = static_cast<int8_t>(i);
                }
            }
        }
        if (chosen < 0) return -1;
        unmountSlotLocked(static_cast<uint8_t>(chosen));
        FatVolume* vol = new (std::nothrow) FatVolume();
        if (!vol) return -1;
        slots[chosen].dev.card = &card_;
        slots[chosen].dev.startLba = info[infoIdx].startLba;
        slots[chosen].dev.count = info[infoIdx].sectorCount;
        if (!vol->begin(&slots[chosen].dev, false, 0u)) {
            delete vol;
            slots[chosen] = {};
            return -1;
        }
        slots[chosen].vol = vol;
        slots[chosen].number = number;
        slots[chosen].lastUse = ++useCounter;
        return chosen;
    }

    void updateCapacityLocked(uint8_t infoIdx, FatVolume* vol) {
        if (infoIdx >= infoCount || !vol) return;
        core::PartitionInfo& p = info[infoIdx];
        p.totalBytes = static_cast<uint64_t>(vol->clusterCount()) * vol->bytesPerCluster();
        p.readOnly = readOnly;
    }

    // freeClusterCount() scans the entire FAT table on SdFat without
    // MAINTAIN_FREE_CLUSTER_COUNT, so only call this from explicit stats queries.
    bool updateFreeStatsLocked(uint8_t infoIdx, FatVolume* vol) {
        if (infoIdx >= infoCount || !vol) return false;
        updateCapacityLocked(infoIdx, vol);
        if (freeStatsValid[infoIdx]) return true;
        const int32_t freeClusters = vol->freeClusterCount();
        if (freeClusters < 0) {
            info[infoIdx].freeBytes = 0u;
            return false;
        }
        info[infoIdx].freeBytes =
            static_cast<uint64_t>(static_cast<uint32_t>(freeClusters)) * vol->bytesPerCluster();
        freeStatsValid[infoIdx] = true;
        return true;
    }

    void invalidateFreeStatsLocked(uint8_t number) {
        const int idx = findInfoByNumber(number);
        if (idx >= 0) freeStatsValid[idx] = false;
    }

    uint32_t computeTableSignature(const vfs::PartitionScan& scan, const cid_t& cid) const {
        uint32_t hash = 2166136261u;
        const auto* cidBytes = reinterpret_cast<const uint8_t*>(&cid);
        for (size_t i = 0u; i < sizeof(cid_t); ++i) {
            hash ^= cidBytes[i];
            hash *= 16777619u;
        }
        const auto mix = [&](uint8_t v) {
            hash ^= v;
            hash *= 16777619u;
        };
        mix(static_cast<uint8_t>(scan.table));
        mix(scan.count);
        for (uint8_t i = 0u; i < scan.count; ++i) {
            const auto& d = scan.parts[i];
            mix(d.number);
            mix(d.mbrType);
            mix(static_cast<uint8_t>(d.logical));
            for (uint8_t b = 0u; b < 4u; ++b) mix(static_cast<uint8_t>(d.startLba >> (b * 8u)));
            for (uint8_t b = 0u; b < 4u; ++b) mix(static_cast<uint8_t>(d.sectorCount >> (b * 8u)));
            mix(static_cast<uint8_t>(d.fs));
        }
        return hash;
    }

    bool mountInfoValidatedLocked(uint8_t infoIdx, vfs::PartitionFsKind fs) {
        if (infoIdx >= infoCount) return false;
        core::PartitionInfo& p = info[infoIdx];
        if (!isFatKind(fs)) {
            p.state = core::PartitionState::kUnsupportedFs;
            return false;
        }
        p.state = core::PartitionState::kMounted;  // temporary to allow ensureSlot
        const int8_t slot = ensureSlotLocked(p.number, true);
        if (slot < 0) {
            p.state = core::PartitionState::kMountFailed;
            return false;
        }
        updateCapacityLocked(infoIdx, slots[slot].vol);
        p.state = core::PartitionState::kMounted;
        return true;
    }

    void rebuildFromScanLocked(const vfs::PartitionScan& scan) {
        clearAllLocked();
        tableReady = true;
        infoCount = scan.count;
        for (uint8_t i = 0u; i < scan.count; ++i) {
            const auto& d = scan.parts[i];
            core::PartitionInfo& p = info[i];
            p = {};
            p.number = d.number;
            p.startLba = d.startLba;
            p.sectorCount = d.sectorCount;
            p.state = core::PartitionState::kMountFailed;
            p.readOnly = readOnly;
            (void)vfs::formatSdPartitionPath(d.number, p.path, sizeof(p.path));
            std::snprintf(p.label, sizeof(p.label), "%s", d.label);
            backends[i].owner = this;
            backends[i].number = d.number;
        }
        for (uint8_t i = 0u; i < scan.count; ++i) {
            if (i >= vfs::kMaxSupportedPartitions) {
                info[i].state = core::PartitionState::kLimitExceeded;
                continue;
            }
            if (mountInfoValidatedLocked(i, scan.parts[i].fs) && vfs) {
                (void)vfs->mount(info[i].path, &backends[i], false);
            }
        }
        // Mount-time validation may have evicted older cached volumes via LRU; keep <=2 cached.
    }

    bool scanAndRefreshLocked(bool initial) {
        if (!enabled) {
            clearAllLocked();
            tableReady = false;
            cardReady = false;
            return false;
        }
        if (!writer_.idle()) return tableReady;  // never remount during active upload
        if (!cardReady) {
            if (!initCardLocked()) {
                clearAllLocked();
                cardReady = false;
                tableReady = false;
                return false;
            }
        }
        LbaBlockDevice whole{};
        whole.card = &card_;
        whole.startLba = 0u;
        whole.count = card_.sectorCount();
        if (whole.count == 0u) {
            clearAllLocked();
            cardReady = false;
            return false;
        }
        vfs::PartitionScan scan{};
        ScanReader scanReader(&whole);
        if (!vfs::scanPartitionTable(scanReader, sector, scan)) {
            // Distinguish removed card vs unreadable/unsupported partition table on refresh.
            if (probeSdCmd13(board::kPinSdCs) == false) {
                clearAllLocked();
                cardReady = false;
                cardLost = true;
                return false;
            }
            clearAllLocked();
            return false;
        }
        if (scan.table == vfs::PartitionTableKind::kGptUnsupported ||
            scan.table == vfs::PartitionTableKind::kNone || scan.count == 0u) {
            clearAllLocked();
            tableReady = false;
            return false;
        }
        cardLost = false;
        cid_t cid{};
        const bool haveCid = card_.readCID(&cid);
        const uint32_t sig = haveCid ? computeTableSignature(scan, cid)
                                     : (2166136261u ^ static_cast<uint32_t>(scan.count));
        if (!initial && tableReady && sig == tableSig && infoCount == scan.count) {
            for (uint8_t i = 0u; i < infoCount; ++i) {
                std::snprintf(info[i].label, sizeof(info[i].label), "%s", scan.parts[i].label);
            }
            return true;
        }
        rebuildFromScanLocked(scan);
        tableSig = sig;
        return tableReady;
    }

    bool hasPartition(uint8_t number) const {
        return findInfoByNumber(number) >= 0;
    }

    bool anyMounted() const {
        if (!tableReady || cardLost || !enabled) return false;
        for (uint8_t i = 0u; i < infoCount; ++i) {
            if (info[i].state == core::PartitionState::kMounted) return true;
        }
        return false;
    }

    bool isPartitionAvailable(uint8_t number) const {
        if (!tableReady || cardLost || !enabled) return false;
        const int idx = findInfoByNumber(number);
        return idx >= 0 && info[idx].state == core::PartitionState::kMounted;
    }

    // ---- backend operations ----

    core::VfsStat stat(uint8_t number, const char* relPath) {
        if (!relPath || !isPartitionAvailable(number)) return {};
        BusGuard guard(bus, BusMode::kSpiSd);
        if (!guard.acquired()) return {};
        const int8_t slot = ensureSlotLocked(number, true);
        if (slot < 0) return {};
        FatVolume* vol = slots[slot].vol;
        readFile_.close();
        if (!readFile_.open(vol, relPath, O_RDONLY)) {
            (void)probeCardAliveLocked();
            return {};
        }
        const bool isDir = readFile_.isDir();
        const uint32_t size = isDir ? 0u : static_cast<uint32_t>(readFile_.fileSize());
        readFile_.close();
        return {size, true, isDir, readOnly};
    }

    size_t readAt(uint8_t number, const char* relPath, uint32_t offset, uint8_t* dst, size_t len) {
        if (!relPath || !dst || len == 0u || !isPartitionAvailable(number)) return 0u;
        const uint32_t start = micros();
        BusGuard guard(bus, BusMode::kSpiSd);
        if (!guard.acquired()) return 0u;
        const int8_t slot = ensureSlotLocked(number, true);
        if (slot < 0) return 0u;
        FatVolume* vol = slots[slot].vol;
        readFile_.close();
        if (!readFile_.open(vol, relPath, O_RDONLY) || readFile_.isDir()) {
            readFile_.close();
            (void)probeCardAliveLocked();
            return 0u;
        }
        const uint32_t fileSize = static_cast<uint32_t>(readFile_.fileSize());
        if (offset > 0u && !readFile_.seekSet(offset)) {
            readFile_.close();
            (void)probeCardAliveLocked();
            return 0u;
        }
        const int result = readFile_.read(dst, len);
        readFile_.close();
        const size_t got = result > 0 && static_cast<size_t>(result) <= len
                               ? static_cast<size_t>(result) : 0u;
        if (got == 0u && offset < fileSize) (void)probeCardAliveLocked();
        platform::yieldCpu();
        const uint32_t elapsed = micros() - start;
        if (elapsed > maxReadUs) maxReadUs = elapsed;
        return got;
    }

    bool writeAll(uint8_t number, const char* relPath, const uint8_t* data, size_t len) {
        auto* w = openWrite(number, relPath);
        if (!w) return false;
        if (!w->write(data, len)) {
            w->abort();
            return false;
        }
        return w->commit();
    }

    core::IStreamWriter* openWrite(uint8_t number, const char* relPath) {
        if (!relPath || readOnly || !isPartitionAvailable(number)) return nullptr;
        return writer_.open(this, number, relPath) ? &writer_ : nullptr;
    }

    bool mkdir(uint8_t number, const char* relPath) {
        if (!relPath || readOnly || !isPartitionAvailable(number)) return false;
        BusGuard guard(bus, BusMode::kSpiSd);
        if (!guard.acquired()) return false;
        const int8_t slot = ensureSlotLocked(number, true);
        if (slot < 0) return false;
        FatVolume* vol = slots[slot].vol;
        const bool ok = vol->exists(relPath) || vol->mkdir(relPath);
        if (ok) invalidateFreeStatsLocked(number);
        return ok;
    }

    bool remove(uint8_t number, const char* relPath) {
        if (!relPath || readOnly || !isPartitionAvailable(number)) return false;
        BusGuard guard(bus, BusMode::kSpiSd);
        if (!guard.acquired()) return false;
        const int8_t slot = ensureSlotLocked(number, true);
        if (slot < 0) return false;
        FatVolume* vol = slots[slot].vol;
        const bool ok = vol->remove(relPath) || vol->rmdir(relPath);
        if (ok) invalidateFreeStatsLocked(number);
        return ok;
    }

    bool rename(uint8_t number, const char* oldRel, const char* newRel) {
        if (!oldRel || !newRel || readOnly || !isPartitionAvailable(number)) return false;
        BusGuard guard(bus, BusMode::kSpiSd);
        if (!guard.acquired()) return false;
        const int8_t slot = ensureSlotLocked(number, true);
        if (slot < 0) return false;
        const bool ok = slots[slot].vol->rename(oldRel, newRel);
        if (ok) invalidateFreeStatsLocked(number);
        return ok;
    }

    size_t listDir(uint8_t number, const char* relPath, core::VfsDirEntry* out, size_t maxEntries) {
        if (!relPath || !out || maxEntries == 0u || !isPartitionAvailable(number)) return 0u;
        BusGuard guard(bus, BusMode::kSpiSd);
        if (!guard.acquired()) return 0u;
        const int8_t slot = ensureSlotLocked(number, true);
        if (slot < 0) return 0u;
        FatVolume* vol = slots[slot].vol;
        dirFile_.close();
        if (!dirFile_.open(vol, relPath, O_RDONLY) || !dirFile_.isDir()) {
            dirFile_.close();
            (void)probeCardAliveLocked();
            return 0u;
        }
        size_t count = 0u;
        while (count < maxEntries) {
            entFile_.close();
            if (!entFile_.openNext(&dirFile_, O_RDONLY)) break;
            out[count] = {};
            char full[192]{};
            entFile_.getName(full, sizeof(full));
            std::snprintf(out[count].name, sizeof(out[count].name), "%.63s", vfs::baseName(full));
            out[count].isDir = entFile_.isDir();
            out[count].isHidden = entFile_.isSystem() || entFile_.isHidden();
            out[count].size = out[count].isDir ? 0u : static_cast<uint32_t>(entFile_.fileSize());
            entFile_.close();
            ++count;
        }
        dirFile_.close();
        if (count == 0u) (void)probeCardAliveLocked();
        platform::yieldCpu();
        return count;
    }

    core::StorageStats storageStats(uint8_t number) {
        if (!isPartitionAvailable(number)) return {};
        const int idx = findInfoByNumber(number);
        if (idx < 0) return {};
        if (!freeStatsValid[idx]) {
            BusGuard guard(bus, BusMode::kSpiSd);
            if (!guard.acquired()) return {0u, 0u, true, readOnly};
            const int8_t slot = ensureSlotLocked(number, true);
            if (slot >= 0) (void)updateFreeStatsLocked(static_cast<uint8_t>(idx), slots[slot].vol);
        }
        const core::PartitionInfo& p = info[idx];
        const uint64_t used = p.totalBytes >= p.freeBytes ? p.totalBytes - p.freeBytes : 0u;
        return {p.totalBytes, used, true, readOnly};
    }

    void refreshStorageStats() {
        if (!configured || !enabled || !tableReady || cardLost || !writer_.idle()) return;
        bool anyMissing = false;
        for (uint8_t i = 0u; i < infoCount; ++i) {
            if (info[i].state == core::PartitionState::kMounted && !freeStatsValid[i]) {
                anyMissing = true;
                break;
            }
        }
        if (!anyMissing) return;
        BusGuard guard(bus, BusMode::kSpiSd);
        if (!guard.acquired()) return;
        for (uint8_t i = 0u; i < infoCount; ++i) {
            if (info[i].state != core::PartitionState::kMounted || freeStatsValid[i]) continue;
            const int8_t slot = ensureSlotLocked(info[i].number, true);
            if (slot >= 0) (void)updateFreeStatsLocked(i, slots[slot].vol);
        }
    }

    void setReadOnlyPolicy(bool ro) {
        if (ro && !readOnly) {
            writer_.abort();
            if (writer_.pendingAbort() && bus.waitSharedKeysReleased(1500u)) writer_.abort();
        }
        readOnly = ro;
        for (uint8_t i = 0u; i < infoCount; ++i) info[i].readOnly = ro;
    }

    void refreshWithGuard() {
        if (!configured) return;
        if (!writer_.idle()) {
            if (writer_.pendingAbort() && !readOnly && bus.waitSharedKeysReleased(1500u)) {
                writer_.abort();
            }
            if (!writer_.idle()) return;
        }
        BusGuard guard(bus, BusMode::kSpiSd);
        if (!guard.acquired()) return;
        (void)scanAndRefreshLocked(false);
    }
};

// ---- StreamWriter ----

bool VfsSd::Impl::StreamWriter::open(Impl* owner, uint8_t partNumber, const char* relPath) {
    if (pendingAbort()) abort();
    if (state_ != State::kIdle || !owner || owner->readOnly || !relPath || !relPath[0] ||
        std::strlen(relPath) >= sizeof(path_)) return false;
    BusGuard guard(owner->bus, BusMode::kSpiSd);
    if (!guard.acquired()) return false;
    if (!owner->isPartitionAvailable(partNumber)) return false;
    const int8_t slot = owner->ensureSlotLocked(partNumber, true);
    if (slot < 0) return false;
    FatVolume* vol = owner->slots[slot].vol;
    std::strcpy(path_, relPath);
    std::snprintf(part_, sizeof(part_), "%s.part", path_);
    if (vol->exists(part_)) return false;
    if (!file_.open(vol, part_, O_WRONLY | O_CREAT | O_EXCL)) {
        (void)owner->probeCardAliveLocked();
        return false;
    }
    owner_ = owner;
    slot_ = slot;
    number_ = partNumber;
    owner_->activeWriterSlot_ = slot;
    owner_->invalidateFreeStatsLocked(partNumber);
    bytes_ = 0u;
    removeRetries_ = 2u;
    state_ = State::kWriting;
    return true;
}

bool VfsSd::Impl::StreamWriter::write(const uint8_t* data, size_t len) {
    if (state_ != State::kWriting) return false;
    if (!owner_ || owner_->readOnly || (!data && len) || len > UINT32_MAX - bytes_) {
        abort();
        return false;
    }
    if (!len) return true;
    BusGuard guard(owner_->bus, BusMode::kSpiSd);
    if (!guard.acquired()) {
        state_ = State::kAborting;
        return false;
    }
    if (slot_ < 0 || !owner_->slots[slot_].vol) {
        state_ = State::kAborting;
        return false;
    }
    if (file_.write(data, len) != len) {
        discardLocked(owner_->slots[slot_].vol);
        return false;
    }
    bytes_ += static_cast<uint32_t>(len);
    platform::yieldCpu();
    return true;
}

bool VfsSd::Impl::StreamWriter::publishLocked(FatVolume* vol) {
    if (!vol) return false;
    owner_->readFile_.close();
    if (!owner_->readFile_.open(vol, part_, O_RDONLY)) return false;
    const bool complete = !owner_->readFile_.isDir() &&
                          static_cast<uint32_t>(owner_->readFile_.fileSize()) == bytes_;
    owner_->readFile_.close();
    if (!complete) return false;
    char backup[sizeof(path_) + 4];
    std::snprintf(backup, sizeof(backup), "%s.old", path_);
    if (vol->exists(backup)) return false;
    const bool replace = vol->exists(path_);
    if (replace) {
        owner_->readFile_.close();
        if (!owner_->readFile_.open(vol, path_, O_RDONLY) || owner_->readFile_.isDir()) {
            owner_->readFile_.close();
            return false;
        }
        owner_->readFile_.close();
        if (!vol->rename(path_, backup)) return false;
    }
    if (!vol->rename(part_, path_)) {
        if (replace) (void)vol->rename(backup, path_);
        return false;
    }
    return !replace || vol->remove(backup);
}

bool VfsSd::Impl::StreamWriter::commit() {
    if (state_ != State::kWriting || !owner_ || owner_->readOnly) {
        abort();
        return false;
    }
    BusGuard guard(owner_->bus, BusMode::kSpiSd);
    if (!guard.acquired()) {
        state_ = State::kAborting;
        return false;
    }
    FatVolume* vol = (slot_ >= 0) ? owner_->slots[slot_].vol : nullptr;
    const bool synced = file_.sync();
    const bool closed = file_.close();
    if (!vol || !synced || !closed || !publishLocked(vol)) {
        if (vol) discardLocked(vol);
        else {
            state_ = State::kIdle;
            owner_->activeWriterSlot_ = -1;
            slot_ = -1;
        }
        return false;
    }
    if (slot_ >= 0) owner_->invalidateFreeStatsLocked(number_);
    state_ = State::kIdle;
    owner_->activeWriterSlot_ = -1;
    slot_ = -1;
    platform::yieldCpu();
    return true;
}

void VfsSd::Impl::StreamWriter::discardLocked(FatVolume* vol) {
    file_.close();
    if (vol && vol->exists(part_) && !vol->remove(part_)) {
        if (owner_ && !owner_->probeCardAliveLocked()) {
            state_ = State::kIdle;
            if (owner_->activeWriterSlot_ == slot_) owner_->activeWriterSlot_ = -1;
            slot_ = -1;
            return;
        }
        if (removeRetries_ && vol->exists(part_)) {
            --removeRetries_;
            state_ = State::kAborting;
            return;
        }
    }
    state_ = State::kIdle;
    if (owner_ && owner_->activeWriterSlot_ == slot_) owner_->activeWriterSlot_ = -1;
    slot_ = -1;
}

void VfsSd::Impl::StreamWriter::abort() {
    if (state_ == State::kIdle) return;
    state_ = State::kAborting;
    if (!owner_) return;
    BusGuard guard(owner_->bus, BusMode::kSpiSd);
    if (!guard.acquired()) return;
    FatVolume* vol = (slot_ >= 0) ? owner_->slots[slot_].vol : nullptr;
    discardLocked(vol);
}

// ---- Backend ----

bool VfsSd::Impl::Backend::isMounted() const {
    return owner && owner->isPartitionAvailable(number);
}
bool VfsSd::Impl::Backend::isReadOnly() const {
    return !owner || owner->readOnly;
}
core::VfsStat VfsSd::Impl::Backend::stat(const char* relPath) const {
    return owner ? owner->stat(number, relPath) : core::VfsStat{};
}
size_t VfsSd::Impl::Backend::readAt(const char* relPath, uint32_t offset, uint8_t* dst, size_t len) const {
    return owner ? owner->readAt(number, relPath, offset, dst, len) : 0u;
}
bool VfsSd::Impl::Backend::writeAll(const char* relPath, const uint8_t* data, size_t len) {
    return owner && owner->writeAll(number, relPath, data, len);
}
core::IStreamWriter* VfsSd::Impl::Backend::openWriteStream(const char* relPath) {
    return owner ? owner->openWrite(number, relPath) : nullptr;
}
bool VfsSd::Impl::Backend::mkdir(const char* relPath) {
    return owner && owner->mkdir(number, relPath);
}
bool VfsSd::Impl::Backend::remove(const char* relPath) {
    return owner && owner->remove(number, relPath);
}
bool VfsSd::Impl::Backend::rename(const char* oldRelPath, const char* newRelPath) {
    return owner && owner->rename(number, oldRelPath, newRelPath);
}
size_t VfsSd::Impl::Backend::listDir(const char* relPath, core::VfsDirEntry* out,
                                     size_t maxEntries) const {
    return owner ? owner->listDir(number, relPath, out, maxEntries) : 0u;
}
core::StorageStats VfsSd::Impl::Backend::storageStats() const {
    return owner ? owner->storageStats(number) : core::StorageStats{};
}

// ---- VfsSd facade ----

VfsSd::VfsSd(BusManager& bus) {
    impl_ = new (std::nothrow) Impl(bus);
    if (impl_) {
        for (uint8_t i = 0u; i < vfs::kMaxPartitionDescriptors; ++i) {
            impl_->backends[i].owner = impl_;
        }
    }
}

VfsSd::~VfsSd() {
    if (impl_) {
        delete impl_;
        impl_ = nullptr;
    }
}

bool VfsSd::configure(vfs::MountTable& vfs, bool enabled, uint32_t maxFreqHz, bool readOnly) {
    if (!impl_) return false;
    const bool changed = !impl_->configured || impl_->enabled != enabled ||
                         impl_->maxFreqHz != maxFreqHz || impl_->vfs != &vfs;
    if (!changed) {
        if (impl_->readOnly != readOnly) impl_->setReadOnlyPolicy(readOnly);
        return true;
    }
    if (!enabled) {
        BusGuard guard(impl_->bus, BusMode::kSpiSd);
        if (!guard.acquired()) return false;
        impl_->clearAllLocked();
        impl_->cardReady = false;
        impl_->cardLost = false;
        impl_->mountHz = 0u;
    } else {
        // Do not commit the requested settings until the bus is available. A
        // later configure() call must retry if a shared key blocked this one.
        BusGuard guard(impl_->bus, BusMode::kSpiSd);
        if (!guard.acquired()) return false;
        impl_->clearAllLocked();
        impl_->cardReady = false;
        impl_->cardLost = false;
        impl_->mountHz = 0u;
        impl_->vfs = &vfs;
        impl_->configured = true;
        impl_->enabled = true;
        impl_->maxFreqHz = maxFreqHz;
        if (impl_->readOnly != readOnly) impl_->setReadOnlyPolicy(readOnly);
        (void)impl_->scanAndRefreshLocked(true);
        return true;
    }
    impl_->vfs = &vfs;
    impl_->configured = true;
    impl_->enabled = false;
    impl_->maxFreqHz = maxFreqHz;
    if (impl_->readOnly != readOnly) impl_->setReadOnlyPolicy(readOnly);
    return true;
}

bool VfsSd::end() {
    if (!impl_) return true;
    impl_->writer_.abort();
    if (impl_->writer_.pendingAbort()) return false;
    BusGuard guard(impl_->bus, BusMode::kSpiSd);
    if (guard.acquired()) {
        impl_->clearAllLocked();
        impl_->cardReady = false;
        impl_->cardLost = false;
    }
    return true;
}

uint32_t VfsSd::maxReadUs() const { return impl_ ? impl_->maxReadUs : 0u; }
uint32_t VfsSd::mountHz() const { return impl_ ? impl_->mountHz : 0u; }
bool VfsSd::isMounted() const { return impl_ && impl_->anyMounted(); }
bool VfsSd::isReadOnly() const { return !impl_ || impl_->readOnly; }

void VfsSd::retryPendingAbort() {
    if (!impl_) return;
    if (!impl_->readOnly && impl_->writer_.pendingAbort()) impl_->writer_.abort();
}

void VfsSd::refresh() {
    if (impl_) impl_->refreshWithGuard();
}

void VfsSd::refreshStorageStats() {
    if (impl_) impl_->refreshStorageStats();
}

core::SdTableState VfsSd::tableState() const {
    if (!impl_ || !impl_->configured || !impl_->enabled) return core::SdTableState::kDisabled;
    if (impl_->cardLost) return core::SdTableState::kNoCard;
    if (impl_->tableReady) return core::SdTableState::kReady;
    if (impl_->cardReady) return core::SdTableState::kUnsupported;
    return core::SdTableState::kNoCard;
}

uint8_t VfsSd::partitionCount() const {
    return impl_ ? impl_->infoCount : 0u;
}

bool VfsSd::partitionAt(uint8_t index, core::PartitionInfo& out) const {
    if (!impl_ || index >= impl_->infoCount) return false;
    out = impl_->info[index];
    return true;
}

bool VfsSd::anyMounted() const {
    return impl_ && impl_->anyMounted();
}

void VfsSd::setReadOnly(bool readOnly) {
    if (!impl_) return;
    impl_->setReadOnlyPolicy(readOnly);
}

#else  // ESP32 generic targets (no board SD slot assigned yet)

struct VfsSd::Impl {
    explicit Impl(BusManager& b) : bus(b) {}
    BusManager& bus;
    bool enabled = false;
    bool readOnly = true;
    core::SdTableState state = core::SdTableState::kDisabled;
};

VfsSd::VfsSd(BusManager& bus) { impl_ = new (std::nothrow) Impl(bus); }
VfsSd::~VfsSd() { delete impl_; impl_ = nullptr; }
bool VfsSd::configure(vfs::MountTable&, bool enabled, uint32_t, bool readOnly) {
    if (!impl_) return false;
    impl_->enabled = enabled;
    impl_->readOnly = readOnly;
    impl_->state = enabled ? core::SdTableState::kNoCard : core::SdTableState::kDisabled;
    return false;
}
bool VfsSd::end() { return true; }
uint32_t VfsSd::maxReadUs() const { return 0u; }
uint32_t VfsSd::mountHz() const { return 0u; }
bool VfsSd::isMounted() const { return false; }
bool VfsSd::isReadOnly() const { return impl_ ? impl_->readOnly : true; }
void VfsSd::retryPendingAbort() {}
void VfsSd::refresh() {}
void VfsSd::refreshStorageStats() {}
core::SdTableState VfsSd::tableState() const { return impl_ ? impl_->state : core::SdTableState::kDisabled; }
uint8_t VfsSd::partitionCount() const { return 0u; }
bool VfsSd::partitionAt(uint8_t, core::PartitionInfo&) const { return false; }
bool VfsSd::anyMounted() const { return false; }
void VfsSd::setReadOnly(bool readOnly) { if (impl_) impl_->readOnly = readOnly; }

#endif  // FIRMWARE_TARGET_ESP8266

}  // namespace drivers

#endif  // INKSLIP_TARGET_EMBEDDED

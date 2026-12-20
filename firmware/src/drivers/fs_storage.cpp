#include "fs_storage.h"

#if INKSLIP_TARGET_EMBEDDED
#include <Arduino.h>
#include <SPI.h>
#include <cstdio>
#include <cstring>
#include "board_config.h"

namespace drivers {

namespace {

uint8_t probeSdCmd0(int8_t csPin) {
    if (csPin < 0) return 0xFFu;
    pinMode(csPin, OUTPUT);
    digitalWrite(csPin, HIGH);
    SPI.beginTransaction(SPISettings(400000, MSBFIRST, SPI_MODE0));
    for (uint8_t i = 0; i < 10; ++i) {
        SPI.transfer(0xFF);
    }
    uint8_t r1 = 0xFF;
    for (uint8_t attempt = 0; attempt < 8; ++attempt) {
        digitalWrite(csPin, LOW);
        SPI.transfer(0xFF);
        SPI.transfer(0x40);  // CMD0: GO_IDLE_STATE
        SPI.transfer(0x00);
        SPI.transfer(0x00);
        SPI.transfer(0x00);
        SPI.transfer(0x00);
        SPI.transfer(0x95);  // Valid CRC7 for CMD0
        r1 = 0xFF;
        for (uint8_t i = 0; i < 16; ++i) {
            r1 = SPI.transfer(0xFF);
            if ((r1 & 0x80u) == 0u) break;
        }
        digitalWrite(csPin, HIGH);
        SPI.transfer(0xFF);
        if (r1 == 0x01u) break;
        platform::delayMs(5);
    }
    SPI.endTransaction();
    return r1;
}

}  // namespace

StorageManager::StorageManager(BusManager& bus) : bus_(bus) {}

fs::FS& StorageManager::internalFs() {
    return platform::internalFs();
}

fs::FS& StorageManager::sdFs() {
    return platform::sdFs();
}

bool StorageManager::mountLittleFs() {
    if (lfsReady_) return true;
    lfsReady_ = platform::mountLittleFsNoFormat();
    lfsSpaceValid_ = false;
    return lfsReady_;
}

bool StorageManager::mountSd() {
    if constexpr (!board::kHasSdSlot || board::kPinSdCs < 0) {
        sdReady_ = false;
        std::snprintf(sdDiag_, sizeof(sdDiag_), "NoSlot");
        return false;
    } else {
        bus_.acquire(BusMode::kSpiSd);

        // Fast CMD0 presence probe (~40ms when no card is inserted vs long SD timeout loop).
        const uint8_t cmd0R1 = probeSdCmd0(board::kPinSdCs);
        if (cmd0R1 != 0x01u) {
            sdReady_ = false;
            std::snprintf(sdDiag_, sizeof(sdDiag_), "NoCard");
            bus_.release();
            return false;
        }

        static constexpr uint32_t kSpeeds[] = {
            board::kSdFreqHighHz,
            board::kSdFreqMidHz,
            board::kSdFreqLowHz,
        };

        platform::wdtSuspend();
        sdReady_ = platform::sdMountWithFallback(
            board::kPinSdCs, kSpeeds, sizeof(kSpeeds) / sizeof(kSpeeds[0]),
            sdDiag_, sizeof(sdDiag_));
        platform::wdtResume(8000);
        bus_.release();
        sdSpaceValid_ = false;
        return sdReady_;
    }
}

void StorageManager::unmountSd() {
    sdSpaceValid_ = false;
    if (!sdReady_) return;
    bus_.acquire(BusMode::kSpiSd);
    platform::sdUnmount();
    sdReady_ = false;
    bus_.release();
}

StorageManager::SpaceInfo StorageManager::littleFsSpace() const {
    if (!lfsReady_) return {};
    if (!lfsSpaceValid_) {
        lfsSpaceCache_ = platform::littleFsSpace();
        lfsSpaceValid_ = lfsSpaceCache_.ready;
    }
    return lfsSpaceCache_;
}

StorageManager::SpaceInfo StorageManager::sdSpace() {
    if (!sdReady_) return {};
    if (!sdSpaceValid_) {
        bus_.acquire(BusMode::kSpiSd);
        sdSpaceCache_ = platform::sdSpace();
        bus_.release();
        sdSpaceValid_ = sdSpaceCache_.ready;
    }
    return sdSpaceCache_;
}

void StorageManager::adjustSdUsedBytes(int64_t deltaBytes) {
    if (!sdSpaceValid_) return;
    if (deltaBytes >= 0) {
        const uint64_t add = static_cast<uint64_t>(deltaBytes);
        sdSpaceCache_.usedBytes =
            (add >= sdSpaceCache_.totalBytes - sdSpaceCache_.usedBytes)
                ? sdSpaceCache_.totalBytes
                : (sdSpaceCache_.usedBytes + add);
    } else {
        const uint64_t sub = static_cast<uint64_t>(-deltaBytes);
        sdSpaceCache_.usedBytes =
            (sub >= sdSpaceCache_.usedBytes) ? 0u : (sdSpaceCache_.usedBytes - sub);
    }
}

bool FsReadStream::open(fs::FS& filesystem, const char* path, BusManager* bus, bool isSd) {
    close();
    bus_ = bus;
    isSd_ = isSd;
    if (isSd_ && bus_) bus_->acquire(BusMode::kSpiSd);
    file_ = filesystem.open(path, "r");
    size_ = file_ ? static_cast<uint32_t>(file_.size()) : 0u;
    pos_ = 0u;
    if (isSd_ && bus_) bus_->release();
    return static_cast<bool>(file_);
}

void FsReadStream::close() {
    if (file_) {
        if (isSd_ && bus_) bus_->acquire(BusMode::kSpiSd);
        file_.close();
        if (isSd_ && bus_) bus_->release();
    }
    size_ = 0;
    pos_ = 0;
}

size_t FsReadStream::readAt(uint32_t offset, uint8_t* dst, size_t len) const {
    if (!file_ || !dst || offset >= size_ || len == 0) return 0;
    if (isSd_ && bus_) bus_->acquire(BusMode::kSpiSd);
    size_t n = 0;
    if (offset == pos_ || file_.seek(offset, SeekSet)) {
        n = file_.read(dst, len);
        pos_ = offset + static_cast<uint32_t>(n);
    }
    if (n == 0 && isSd_) {
        // Recover SPI clock sync at safe low frequency and retry once on transient SD read miss.
        SPI.beginTransaction(SPISettings(board::kSdFreqLowHz, MSBFIRST, SPI_MODE0));
        for (uint8_t i = 0; i < 10; ++i) SPI.transfer(0xFF);
        SPI.endTransaction();
        if (file_.seek(offset, SeekSet)) {
            n = file_.read(dst, len);
            pos_ = offset + static_cast<uint32_t>(n);
        } else {
            pos_ = UINT32_MAX;
        }
    }
    if (isSd_ && bus_) bus_->release();
    return n;
}

LittleFsIndexStore::LittleFsIndexStore(const char* path) {
    setPath(path);
}

void LittleFsIndexStore::setPath(const char* path) {
    recovered_ = false;
    dirEnsured_ = false;
    if (!path || path[0] == '\0') {
        path_[0] = '\0';
        return;
    }
    std::snprintf(path_, sizeof(path_), "%s", path);
}

uint32_t LittleFsIndexStore::size() const {
    if (path_[0] == '\0') return 0;
    File f = platform::internalFs().open(path_, "r");
    if (!f) return 0;
    const uint32_t sz = static_cast<uint32_t>(f.size());
    f.close();
    return sz;
}

size_t LittleFsIndexStore::readAt(uint32_t offset, uint8_t* dst, size_t len) const {
    if (path_[0] == '\0' || !dst || len == 0) return 0;
    File f = platform::internalFs().open(path_, "r");
    if (!f) return 0;
    size_t n = 0;
    if (f.seek(offset, SeekSet)) {
        n = f.read(dst, len);
    }
    f.close();
    return n;
}

bool LittleFsIndexStore::writeAt(uint32_t offset, const uint8_t* src, size_t len) {
    if (path_[0] == '\0') return false;
    fs::FS& fs = platform::internalFs();
    // Ensure parent directory exists once (e.g. "/config" or "/idx")
    if (!dirEnsured_) {
        const char* slash = std::strrchr(path_, '/');
        if (slash && slash > path_) {
            char dirBuf[48];
            const size_t dirLen = static_cast<size_t>(slash - path_);
            if (dirLen < sizeof(dirBuf)) {
                std::memcpy(dirBuf, path_, dirLen);
                dirBuf[dirLen] = '\0';
                if (fs.exists(dirBuf) || fs.mkdir(dirBuf)) {
                    dirEnsured_ = true;
                }
            } else {
                dirEnsured_ = true;
            }
        } else {
            dirEnsured_ = true;
        }
    }
    File f = fs.open(path_, "r+");
    if (!f) f = fs.open(path_, "w+");
    if (!f) return false;
    bool ok = false;
    if (f.seek(offset, SeekSet)) {
        ok = (len == 0) || (f.write(src, len) == len);
    }
    f.close();
    return ok;
}

size_t LittleFsIndexStore::previous(uint8_t* dst, size_t len) const {
    if (!hasPath()) return 0;
    char backup[48];
    std::snprintf(backup, sizeof(backup), "%.43s.bak", path_);
    LittleFsIndexStore prior(backup);
    recovered_ = true;  // Do not rotate a damaged primary over the last good copy.
    return prior.readAt(0, dst, len);
}

bool LittleFsIndexStore::replace(const uint8_t* src, size_t len) {
    if (!hasPath() || !src || !len || std::strlen(path_) > 43) return false;
    fs::FS& fs = platform::internalFs();
    char temp[48], backup[48];
    std::snprintf(temp, sizeof(temp), "%.43s.tmp", path_);
    std::snprintf(backup, sizeof(backup), "%.43s.bak", path_);
    LittleFsIndexStore staged(temp);
    if (!staged.truncate(0) || !staged.writeAt(0, src, len)) return false;
    // Verify staged contents and exact length through a single file handle.
    File verify = fs.open(temp, "r");
    if (!verify) return false;
    bool verified = (static_cast<size_t>(verify.size()) == len);
    uint8_t block[64];
    for (size_t pos = 0; verified && pos < len;) {
        const size_t want = len - pos < sizeof(block) ? len - pos : sizeof(block);
        const size_t n = verify.read(block, want);
        if (n != want || std::memcmp(block, src + pos, want) != 0) {
            verified = false;
            break;
        }
        pos += n;
    }
    verify.close();
    if (!verified) return false;
    // LittleFS rename replaces the destination. If power fails between renames,
    // load() can still recover the previous generation.
    if (!recovered_ && fs.exists(path_) && !fs.rename(path_, backup)) return false;
    if (!fs.rename(temp, path_)) return false;
    recovered_ = false;
    return true;
}

bool LittleFsIndexStore::truncate(uint32_t newSize) {
    return platform::fsTruncateFile(platform::internalFs(), path_, newSize);
}

}  // namespace drivers
#endif  // INKSLIP_TARGET_EMBEDDED

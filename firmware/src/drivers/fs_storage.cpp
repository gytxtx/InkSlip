#include "fs_storage.h"

#if defined(FIRMWARE_TARGET_ESP8266)
#include <Arduino.h>
#include <SPI.h>
#include <cstdio>
#include "board_config.h"

namespace drivers {

namespace {

uint8_t probeSdCmd0(uint8_t csPin) {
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
        delay(5);
    }
    SPI.endTransaction();
    return r1;
}

uint8_t sendCmd16BlockLen512(uint8_t csPin) {
    SPI.beginTransaction(SPISettings(400000, MSBFIRST, SPI_MODE0));
    digitalWrite(csPin, LOW);
    SPI.transfer(0xFF);
    SPI.transfer(0x40u | 16u);  // CMD16: SET_BLOCKLEN
    SPI.transfer(0x00);
    SPI.transfer(0x00);
    SPI.transfer(0x02);         // 512 = 0x00000200
    SPI.transfer(0x00);
    SPI.transfer(0xFF);
    uint8_t r1 = 0xFF;
    for (uint8_t i = 0; i < 16; ++i) {
        r1 = SPI.transfer(0xFF);
        if ((r1 & 0x80u) == 0) break;
    }
    digitalWrite(csPin, HIGH);
    SPI.transfer(0xFF);
    SPI.endTransaction();
    return r1;
}

class CustomSdfsImpl : public sdfs::SDFSImpl {
public:
    bool lastCardOk = false;
    uint8_t lastCardType = 0;
    uint8_t lastCmd16R1 = 0xFE;
    uint8_t lastErrCode = 0;
    uint8_t lastErrData = 0;

    bool begin() override {
        if (_mounted) return true;
        lastCardOk = false;
        lastCardType = 0;
        lastCmd16R1 = 0xFE;
        lastErrCode = 0;
        lastErrData = 0;

        if (!_fs.cardBegin(SdSpiConfig(_cfg._csPin, SHARED_SPI, _cfg._spiSettings))) {
            if (_fs.card()) {
                lastErrCode = _fs.card()->errorCode();
                lastErrData = _fs.card()->errorData();
            }
            return false;
        }
        lastCardOk = true;
        lastCardType = _fs.card()->type();

        // 2GB SDSC cards default to READ_BL_LEN=1024; explicitly set 512-byte blocks.
        if (lastCardType != SD_CARD_TYPE_SDHC) {
            lastCmd16R1 = sendCmd16BlockLen512(_cfg._csPin);
        }

        _mounted = _fs.volumeBegin();
        if (!_mounted && _fs.card()) {
            lastErrCode = _fs.card()->errorCode();
            lastErrData = _fs.card()->errorData();
        }
        FsDateTime::setCallback(dateTimeCB);
        return _mounted;
    }
};

std::shared_ptr<CustomSdfsImpl> g_customSdfsImpl = std::make_shared<CustomSdfsImpl>();
fs::FS g_customSdfs(g_customSdfsImpl);

}  // namespace

StorageManager::StorageManager(BusManager& bus) : bus_(bus) {}

fs::FS& StorageManager::sdFs() {
    return g_customSdfs;
}

bool StorageManager::mountLittleFs() {
    if (lfsReady_) return true;
    // Never auto-format on failure to protect existing filesystem contents
    LittleFSConfig cfg;
    cfg.setAutoFormat(false);
    LittleFS.setConfig(cfg);
    lfsReady_ = LittleFS.begin();
    return lfsReady_;
}

bool StorageManager::mountSd() {
    bus_.acquire(BusMode::kSpiSd);

    // Fast CMD0 presence probe (~40ms when no card is inserted vs ~9s SdFat timeout loop).
    const uint8_t cmd0R1 = probeSdCmd0(board::kPinSdCs);
    if (cmd0R1 != 0x01u) {
        sdReady_ = false;
        std::snprintf(sdDiag_, sizeof(sdDiag_), "NoCard");
        bus_.release();
        return false;
    }

    // Try progressively safer SPI clocks (board has 330R series resistors on MOSI/SCLK)
    static constexpr uint32_t kSpeeds[] = {
        SD_SCK_MHZ(4),
        SD_SCK_MHZ(1),
        SD_SCK_HZ(400000),
    };
    sdReady_ = false;
    uint32_t mountedHz = 0;

    ESP.wdtDisable();
    for (uint32_t hz : kSpeeds) {
        ESP.wdtFeed();
        g_customSdfs.end();
        SDFSConfig cfg(board::kPinSdCs, hz);
        g_customSdfs.setConfig(cfg);
        if (g_customSdfs.begin()) {
            sdReady_ = true;
            mountedHz = hz;
            break;
        }
        delay(20);
    }

    if (sdReady_) {
        std::snprintf(sdDiag_, sizeof(sdDiag_), "OK %uk",
                      static_cast<unsigned>(mountedHz / 1000u));
    } else if (g_customSdfsImpl->lastCardOk) {
        std::snprintf(sdDiag_, sizeof(sdDiag_), "T%u C%02X E%02X/%02X",
                      static_cast<unsigned>(g_customSdfsImpl->lastCardType),
                      static_cast<unsigned>(g_customSdfsImpl->lastCmd16R1),
                      static_cast<unsigned>(g_customSdfsImpl->lastErrCode),
                      static_cast<unsigned>(g_customSdfsImpl->lastErrData));
    } else {
        std::snprintf(sdDiag_, sizeof(sdDiag_), "Err %02X/%02X",
                      static_cast<unsigned>(g_customSdfsImpl->lastErrCode),
                      static_cast<unsigned>(g_customSdfsImpl->lastErrData));
    }
    ESP.wdtEnable(8000);
    bus_.release();
    return sdReady_;
}

void StorageManager::unmountSd() {
    if (!sdReady_) return;
    bus_.acquire(BusMode::kSpiSd);
    g_customSdfs.end();
    sdReady_ = false;
    bus_.release();
}

StorageManager::SpaceInfo StorageManager::littleFsSpace() const {
    SpaceInfo out{};
    if (!lfsReady_) return out;
    FSInfo info{};
    if (LittleFS.info(info)) {
        out.ready = true;
        out.totalBytes = static_cast<uint64_t>(info.totalBytes);
        out.usedBytes = static_cast<uint64_t>(info.usedBytes);
    }
    return out;
}

StorageManager::SpaceInfo StorageManager::sdSpace() {
    SpaceInfo out{};
    if (!sdReady_) return out;
    bus_.acquire(BusMode::kSpiSd);
    FSInfo64 info{};
    if (g_customSdfs.info64(info)) {
        out.ready = true;
        out.totalBytes = info.totalBytes;
        out.usedBytes = info.usedBytes;
    }
    bus_.release();
    return out;
}

bool FsReadStream::open(fs::FS& filesystem, const char* path, BusManager* bus, bool isSd) {
    close();
    bus_ = bus;
    isSd_ = isSd;
    if (isSd_ && bus_) bus_->acquire(BusMode::kSpiSd);
    file_ = filesystem.open(path, "r");
    size_ = file_ ? static_cast<uint32_t>(file_.size()) : 0u;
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
}

size_t FsReadStream::readAt(uint32_t offset, uint8_t* dst, size_t len) const {
    if (!file_ || !dst || offset >= size_ || len == 0) return 0;
    if (isSd_ && bus_) bus_->acquire(BusMode::kSpiSd);
    size_t n = 0;
    if (file_.seek(offset, SeekSet)) {
        n = file_.read(dst, len);
    }
    if (n == 0 && isSd_) {
        // Recover SPI clock sync and retry once on transient SD read miss
        SPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
        for (uint8_t i = 0; i < 10; ++i) SPI.transfer(0xFF);
        SPI.endTransaction();
        if (file_.seek(offset, SeekSet)) {
            n = file_.read(dst, len);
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
    if (!path || path[0] == '\0') {
        path_[0] = '\0';
        return;
    }
    std::snprintf(path_, sizeof(path_), "%s", path);
}

uint32_t LittleFsIndexStore::size() const {
    if (path_[0] == '\0' || !LittleFS.exists(path_)) return 0;
    File f = LittleFS.open(path_, "r");
    if (!f) return 0;
    const uint32_t sz = static_cast<uint32_t>(f.size());
    f.close();
    return sz;
}

size_t LittleFsIndexStore::readAt(uint32_t offset, uint8_t* dst, size_t len) const {
    if (path_[0] == '\0' || !dst || len == 0) return 0;
    File f = LittleFS.open(path_, "r");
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
    // Ensure parent directory exists (e.g. "/config" or "/idx")
    const char* slash = std::strrchr(path_, '/');
    if (slash && slash > path_) {
        char dirBuf[48];
        const size_t dirLen = static_cast<size_t>(slash - path_);
        if (dirLen < sizeof(dirBuf)) {
            std::memcpy(dirBuf, path_, dirLen);
            dirBuf[dirLen] = '\0';
            if (!LittleFS.exists(dirBuf)) {
                LittleFS.mkdir(dirBuf);
            }
        }
    }
    File f = LittleFS.open(path_, LittleFS.exists(path_) ? "r+" : "w+");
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
    char backup[52];
    std::snprintf(backup, sizeof(backup), "%.43s.bak", path_);
    LittleFsIndexStore prior(backup);
    recovered_ = true;  // Do not rotate a damaged primary over the last good copy.
    return prior.readAt(0, dst, len);
}

bool LittleFsIndexStore::replace(const uint8_t* src, size_t len) {
    if (!hasPath() || !src || !len || std::strlen(path_) > 43) return false;
    char temp[48], backup[48];
    std::snprintf(temp, sizeof(temp), "%.43s.tmp", path_);
    std::snprintf(backup, sizeof(backup), "%.43s.bak", path_);
    LittleFsIndexStore staged(temp);
    if (!staged.truncate(0) || !staged.writeAt(0, src, len) || staged.size() != len) return false;
    uint8_t block[64];
    for (size_t pos = 0; pos < len; pos += sizeof(block)) {
        const size_t n = len - pos < sizeof(block) ? len - pos : sizeof(block);
        if (staged.readAt(pos, block, n) != n || std::memcmp(block, src + pos, n)) return false;
    }
    // LittleFS rename replaces the destination. If power fails between renames,
    // load() can still recover the previous generation.
    if (!recovered_ && LittleFS.exists(path_) && !LittleFS.rename(path_, backup)) return false;
    if (!LittleFS.rename(temp, path_)) return false;
    recovered_ = false;
    return true;
}

bool LittleFsIndexStore::truncate(uint32_t newSize) {
    if (path_[0] == '\0') return false;
    if (newSize == 0) {
        return !LittleFS.exists(path_) || LittleFS.remove(path_);
    }
    File f = LittleFS.open(path_, "r+");
    if (!f) return false;
    const bool ok = f.truncate(newSize);
    f.close();
    return ok;
}

}  // namespace drivers
#endif

#include "platform_hal.h"

#if defined(FIRMWARE_TARGET_ESP8266)
#include <LittleFS.h>
#include <SDFS.h>
#include <SPI.h>
#include <Updater.h>
#include <Wire.h>
#include <coredecls.h>
#include <user_interface.h>
#include <cstdio>
#include <cstring>
#include "board_config.h"

namespace platform {

namespace {
void (*g_sntpCallback)() = nullptr;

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
        if ((r1 & 0x80u) == 0u) break;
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

    bool info64(fs::FSInfo64& info) override {
        if (!_mounted) return false;
        const auto* vol = _fs.vol();
        if (!vol) return false;
        const uint32_t clusters = vol->clusterCount();
        const uint32_t blockSize = vol->bytesPerCluster();
        info.maxOpenFiles = 999;
        info.blockSize = blockSize;
        info.pageSize = 0;
        info.maxPathLength = 255;
        info.totalBytes = static_cast<uint64_t>(clusters) * static_cast<uint64_t>(blockSize);

        // Fast path: read FAT32 FSInfo sector (~0.5ms) instead of scanning the entire FAT table
        // over SPI (which can take 5-30s because MAINTAIN_FREE_CLUSTER_COUNT is 0 in ESP8266SdFat).
        uint32_t freeCl = 0u;
        bool hasFree = false;
        if (vol->fatType() == 32 && _fs.card()) {
            uint8_t sec[512];
            auto le16 = [](const uint8_t* p) -> uint16_t {
                return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
            };
            auto le32 = [](const uint8_t* p) -> uint32_t {
                return static_cast<uint32_t>(p[0]) |
                       (static_cast<uint32_t>(p[1]) << 8) |
                       (static_cast<uint32_t>(p[2]) << 16) |
                       (static_cast<uint32_t>(p[3]) << 24);
            };
            if (_fs.card()->readSector(0u, sec) && sec[510] == 0x55u && sec[511] == 0xAAu) {
                uint32_t volStart = 0u;
                bool haveVbr = (std::memcmp(sec + 82, "FAT32   ", 8) == 0);
                if (!haveVbr) {
                    const uint8_t partHint = _cfg._part;
                    for (uint8_t p = 0; p < 4; ++p) {
                        const uint8_t idx = (partHint >= 1 && partHint <= 4 && p == 0)
                                                ? static_cast<uint8_t>(partHint - 1)
                                                : p;
                        const uint8_t* ent = sec + 446 + static_cast<size_t>(idx) * 16u;
                        const uint8_t ptype = ent[4];
                        const uint32_t lba = le32(ent + 8);
                        if ((ptype == 0x0Bu || ptype == 0x0Cu) && lba > 0u) {
                            volStart = lba;
                            haveVbr = _fs.card()->readSector(volStart, sec) &&
                                      sec[510] == 0x55u && sec[511] == 0xAAu &&
                                      std::memcmp(sec + 82, "FAT32   ", 8) == 0;
                            break;
                        }
                    }
                }
                if (haveVbr) {
                    const uint16_t rsvd = le16(sec + 14);
                    const uint16_t fsInfoRel = le16(sec + 48);
                    if (fsInfoRel > 0u && fsInfoRel < rsvd &&
                        _fs.card()->readSector(volStart + fsInfoRel, sec)) {
                        if (le32(sec + 0) == 0x41615252u &&
                            le32(sec + 484) == 0x61417272u &&
                            le32(sec + 508) == 0xAA550000u) {
                            const uint32_t fc = le32(sec + 488);
                            if (fc != 0xFFFFFFFFu && fc <= clusters) {
                                freeCl = fc;
                                hasFree = true;
                            }
                        }
                    }
                }
            }
        }
        if (!hasFree) {
            // Fallback for FAT16 or cards with unset FSInfo; suspend WDT during full FAT scan.
            wdtSuspend();
            const int32_t fc = _fs.vol()->freeClusterCount();
            wdtResume(8000);
            if (fc >= 0 && static_cast<uint32_t>(fc) <= clusters) {
                freeCl = static_cast<uint32_t>(fc);
            }
        }
        info.usedBytes = static_cast<uint64_t>(clusters - freeCl) * static_cast<uint64_t>(blockSize);
        return true;
    }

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

void earlyInit() {
    ESP.wdtEnable(8000);
    wifiSleep();
}

void initSerial(uint32_t baud, bool txOnly) {
    if (txOnly) {
        Serial.begin(baud, SERIAL_8N1, SERIAL_TX_ONLY);
    } else {
        Serial.begin(baud);
    }
}

void wdtFeed() {
    ESP.wdtFeed();
}

void wdtSuspend() {
    ESP.wdtDisable();
}

void wdtResume(uint32_t timeoutMs) {
    ESP.wdtEnable(timeoutMs);
}

uint32_t maxAllocBlockBytes() {
    return ESP.getMaxFreeBlockSize();
}

hal::SystemInfo systemInfo() {
    hal::SystemInfo info{};
    info.chipFamily = hal::ChipFamily::kEsp8266;
    info.chipName = "ESP8266";
    info.boardName = board::kBoardName;
    info.cpuMhz = static_cast<uint16_t>(ESP.getCpuFreqMHz());
    info.cpuCores = 1u;
    info.freeHeapBytes = ESP.getFreeHeap();
    info.maxAllocBlockBytes = ESP.getMaxFreeBlockSize();
    info.flashSizeBytes = ESP.getFlashChipRealSize();
    info.psramTotalBytes = 0u;
    info.psramFreeBytes = 0u;
    info.hasPsram = false;
    return info;
}

void fillRandom(uint8_t* dst, size_t len) {
    if (dst && len > 0) {
        ESP.random(dst, len);
    }
}

uint32_t randomU32() {
    return ESP.random();
}

void enterDeepSleep(int8_t /*wakePin*/, bool /*wakeActiveLow*/) {
    ESP.deepSleep(0, WAKE_RF_DISABLED);
    for (;;) {
        delay(100);
    }
}

void setCpuLowPower(bool lowPower) {
    static bool s_lowPower = false;
    if (s_lowPower == lowPower) return;
    s_lowPower = lowPower;
    system_update_cpu_freq(lowPower ? 80 : 160);
}

void spiBegin(int8_t /*sck*/, int8_t /*miso*/, int8_t /*mosi*/, int8_t /*ss*/) {
    SPI.begin();
}

void i2cBegin(int8_t sda, int8_t scl, uint32_t clockHz) {
    if (sda < 0 || scl < 0) return;
    Wire.begin(sda, scl);
    Wire.setClock(clockHz);
    Wire.setClockStretchLimit(2000);
}

void i2cSetClock(uint32_t clockHz) {
    Wire.setClock(clockHz);
}

bool i2cBusReady() {
    // ESP8266 Wire.status() clocks out a stuck SDA with SCL released/open drain.
    return Wire.status() == 0;
}

bool readBatteryAdcVolts(int8_t /*adcPin*/, float dividerScale, float& outVolts) {
    (void)analogRead(A0);
    delay(5);
    uint32_t sum = 0;
    constexpr uint8_t kSamples = 20;
    for (uint8_t i = 0; i < kSamples; ++i) {
        sum += static_cast<uint32_t>(analogRead(A0));
    }
    const float avg = static_cast<float>(sum) / static_cast<float>(kSamples);
    outVolts = (avg / 1023.0f) * dividerScale;
    return true;
}

bool mountLittleFsNoFormat() {
    LittleFSConfig cfg;
    cfg.setAutoFormat(false);
    LittleFS.setConfig(cfg);
    return LittleFS.begin();
}

hal::StorageSpace littleFsSpace() {
    hal::StorageSpace out{};
    FSInfo info{};
    if (LittleFS.info(info)) {
        out.ready = true;
        out.totalBytes = static_cast<uint64_t>(info.totalBytes);
        out.usedBytes = static_cast<uint64_t>(info.usedBytes);
    }
    return out;
}

bool fsTruncateFile(fs::FS& fs, const char* path, uint32_t newSize) {
    if (!path || path[0] == '\0') return false;
    if (newSize == 0u) {
        return !fs.exists(path) || fs.remove(path);
    }
    File f = fs.open(path, "r+");
    if (!f) return false;
    const bool ok = f.truncate(newSize);
    f.close();
    return ok;
}

fs::FS& sdFs() {
    return g_customSdfs;
}

bool sdMountWithFallback(int8_t csPin, const uint32_t* freqsHz, size_t freqCount,
                         char* diagOut, size_t diagCap) {
    if (csPin < 0 || !freqsHz || freqCount == 0u) {
        if (diagOut && diagCap > 0u) std::snprintf(diagOut, diagCap, "NoSlot");
        return false;
    }
    bool mounted = false;
    uint32_t mountedHz = 0u;
    for (size_t i = 0; i < freqCount; ++i) {
        wdtFeed();
        g_customSdfs.end();
        SDFSConfig cfg(static_cast<uint8_t>(csPin), freqsHz[i]);
        g_customSdfs.setConfig(cfg);
        if (g_customSdfs.begin()) {
            mounted = true;
            mountedHz = freqsHz[i];
            break;
        }
        delayMs(20);
    }
    if (diagOut && diagCap > 0u) {
        if (mounted) {
            std::snprintf(diagOut, diagCap, "OK %uk", static_cast<unsigned>(mountedHz / 1000u));
        } else if (g_customSdfsImpl->lastCardOk) {
            std::snprintf(diagOut, diagCap, "T%u C%02X E%02X/%02X",
                          static_cast<unsigned>(g_customSdfsImpl->lastCardType),
                          static_cast<unsigned>(g_customSdfsImpl->lastCmd16R1),
                          static_cast<unsigned>(g_customSdfsImpl->lastErrCode),
                          static_cast<unsigned>(g_customSdfsImpl->lastErrData));
        } else {
            std::snprintf(diagOut, diagCap, "Err %02X/%02X",
                          static_cast<unsigned>(g_customSdfsImpl->lastErrCode),
                          static_cast<unsigned>(g_customSdfsImpl->lastErrData));
        }
    }
    return mounted;
}

void sdUnmount() {
    g_customSdfs.end();
}

hal::StorageSpace sdSpace() {
    hal::StorageSpace out{};
    fs::FSInfo64 info{};
    if (g_customSdfs.info64(info)) {
        out.ready = true;
        out.totalBytes = info.totalBytes;
        out.usedBytes = info.usedBytes;
    }
    return out;
}

bool DirIterator::open(fs::FS& fs, const char* dirPath) {
    close();
    if (!dirPath || dirPath[0] == '\0') return false;
    dir_ = fs.openDir(dirPath);
    open_ = true;
    return true;
}

bool DirIterator::next(char* nameOut, size_t nameCap, bool& isDirOut, uint32_t& fileSizeOut) {
    if (!open_ || !dir_.next()) return false;
    if (nameOut && nameCap > 0) {
        const String fname = dir_.fileName();
        std::snprintf(nameOut, nameCap, "%.*s",
                      static_cast<int>(nameCap - 1u), fname.c_str());
    }
    isDirOut = dir_.isDirectory();
    fileSizeOut = isDirOut ? 0u : static_cast<uint32_t>(dir_.fileSize());
    return true;
}

void DirIterator::close() {
    dir_ = fs::Dir{};
    open_ = false;
}

void httpOptimizeServer(HttpServer& server) {
    // Disable Nagle's algorithm so chunked JSON and binary streams avoid TCP delayed-ACK stalls.
    server.getServer().setNoDelay(true);
}

void wifiSleep() {
    WiFi.mode(WIFI_OFF);
    WiFi.forceSleepBegin();
    delay(1);
}

void wifiWake() {
    WiFi.forceSleepWake();
    delay(1);
    WiFi.persistent(false);
}

bool wifiStartAp(const char* ssid, const char* pass) {
    WiFi.disconnect(false);
    WiFi.mode(WIFI_AP);
    return WiFi.softAP(ssid, pass);
}

void wifiDisconnectAll() {
    WiFi.softAPdisconnect(true);
    WiFi.disconnect(true);
}

bool wifiScanNetworkEncrypted(int index) {
    return WiFi.encryptionType(index) != ENC_TYPE_NONE;
}

void sntpStartUtc(const char* primary, const char* secondary, void (*onSynced)()) {
    g_sntpCallback = onSynced;
    settimeofday_cb([](bool fromSntp) {
        if (fromSntp && g_sntpCallback) g_sntpCallback();
    });
    configTime("UTC0", primary, secondary);
}

void sntpClearCallback() {
    g_sntpCallback = nullptr;
}

uint32_t otaMaxFirmwareBytes() {
    const uint32_t freeSpace = ESP.getFreeSketchSpace();
    if (freeSpace <= 0x1000u) return 0u;
    return (freeSpace - 0x1000u) & 0xFFFFF000u;
}

bool otaBegin(uint32_t maxSpace) {
    return Update.begin(maxSpace, U_FLASH);
}

bool otaValidateHeader(const uint8_t* data, size_t len) {
    return hal::isValidEspImageHeader(hal::ChipFamily::kEsp8266, data, len);
}

}  // namespace platform
#endif  // FIRMWARE_TARGET_ESP8266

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

void endSerial() {
    Serial.end();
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

uint32_t freeHeapBytes() {
    return ESP.getFreeHeap();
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

void restart() {
    ESP.restart();
    for (;;) {
        delay(100);
    }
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

void spiEnd() {
    SPI.end();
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

fs::FS& internalFs() {
    return LittleFS;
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

void httpCollectHeaders(HttpServer& server, const char* keys[], size_t count) {
    server.collectHeaders(keys, count);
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

void wifiStartSta(const char* ssid, const char* pass) {
    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, pass);
}

bool wifiIsConnected() {
    return WiFi.status() == WL_CONNECTED;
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

void wifiFormatLocalIp(char* out, size_t cap) {
    if (!out || cap == 0u) return;
    const IPAddress ip = WiFi.localIP();
    std::snprintf(out, cap, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}

void wifiFormatApIp(char* out, size_t cap) {
    if (!out || cap == 0u) return;
    const IPAddress ip = WiFi.softAPIP();
    std::snprintf(out, cap, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}

void wifiPrepareApScan() {
    WiFi.mode(WIFI_AP_STA);
    delay(20);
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

size_t otaWrite(uint8_t* data, size_t len) {
    return Update.write(data, len);
}

bool otaEnd(bool evenIfRemaining) {
    return Update.end(evenIfRemaining);
}

uint8_t otaErrorCode() {
    return static_cast<uint8_t>(Update.getError());
}

}  // namespace platform
#endif  // FIRMWARE_TARGET_ESP8266

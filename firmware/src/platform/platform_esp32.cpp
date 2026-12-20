#include "platform_hal.h"

#if INKSLIP_TARGET_ESP32_FAMILY
#include <LittleFS.h>
#include <SD.h>
#include <SPI.h>
#include <Update.h>
#include <Wire.h>
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include <driver/gpio.h>
#include <esp_random.h>
#include <esp_sleep.h>
#include <esp_sntp.h>
#include <soc/soc_caps.h>
#if defined(SOC_PM_SUPPORT_EXT0_WAKEUP) && SOC_PM_SUPPORT_EXT0_WAKEUP
#include <driver/rtc_io.h>
#endif
#include "board_config.h"

namespace platform {

namespace {
constexpr const char* kLittleFsMountPath = "/littlefs";
void (*g_sntpCallback)() = nullptr;
bool g_i2cInitialized = false;

constexpr hal::ChipFamily kTargetChipFamily =
#if defined(FIRMWARE_TARGET_ESP32C3)
    hal::ChipFamily::kEsp32C3;
#elif defined(FIRMWARE_TARGET_ESP32S3)
    hal::ChipFamily::kEsp32S3;
#else
    hal::ChipFamily::kEsp32;
#endif

void onEsp32SntpSync(struct timeval* /*tv*/) {
    if (g_sntpCallback) g_sntpCallback();
}

const char* baseName(const char* path) {
    if (!path) return "";
    const char* slash = std::strrchr(path, '/');
    return (slash && slash[1] != '\0') ? (slash + 1) : path;
}
}  // namespace

void earlyInit() {
    wifiSleep();
}

void initSerial(uint32_t baud, bool /*txOnly*/) {
    Serial.begin(baud);
}

void endSerial() {
    Serial.end();
}

void wdtFeed() {
    // Arduino-ESP32 loopTask feeds its task watchdog via FreeRTOS yield.
    yield();
}

void wdtSuspend() {
    // Task WDT remains managed by FreeRTOS on ESP32; keep feed points active.
}

void wdtResume(uint32_t /*timeoutMs*/) {}

uint32_t freeHeapBytes() {
    return ESP.getFreeHeap();
}

uint32_t maxAllocBlockBytes() {
    return ESP.getMaxAllocHeap();
}

hal::SystemInfo systemInfo() {
    hal::SystemInfo info{};
#if defined(FIRMWARE_TARGET_ESP32C3)
    info.chipFamily = hal::ChipFamily::kEsp32C3;
    info.chipName = "ESP32-C3";
#elif defined(FIRMWARE_TARGET_ESP32S3)
    info.chipFamily = hal::ChipFamily::kEsp32S3;
    info.chipName = "ESP32-S3";
#else
    info.chipFamily = hal::ChipFamily::kEsp32;
    info.chipName = "ESP32";
#endif
    info.boardName = board::kBoardName;
    info.cpuMhz = static_cast<uint16_t>(ESP.getCpuFreqMHz());
    info.cpuCores = static_cast<uint8_t>(ESP.getChipCores());
    info.freeHeapBytes = ESP.getFreeHeap();
    info.maxAllocBlockBytes = ESP.getMaxAllocHeap();
    info.flashSizeBytes = ESP.getFlashChipSize();
    // PSRAM is strictly optional (e.g., ESP32-S3 variants); never required by core logic.
    info.hasPsram = psramFound();
    info.psramTotalBytes = info.hasPsram ? ESP.getPsramSize() : 0u;
    info.psramFreeBytes = info.hasPsram ? ESP.getFreePsram() : 0u;
    return info;
}

void fillRandom(uint8_t* dst, size_t len) {
    if (dst && len > 0) {
        esp_fill_random(dst, len);
    }
}

uint32_t randomU32() {
    return esp_random();
}

void restart() {
    ESP.restart();
    for (;;) {
        delay(100);
    }
}

void enterDeepSleep(int8_t wakePin, bool wakeActiveLow) {
    if (wakePin >= 0) {
        const gpio_num_t gpio = static_cast<gpio_num_t>(wakePin);
#if defined(SOC_PM_SUPPORT_EXT0_WAKEUP) && SOC_PM_SUPPORT_EXT0_WAKEUP
        if (rtc_gpio_is_valid_gpio(gpio)) {
            if (wakeActiveLow) {
                rtc_gpio_pullup_en(gpio);
                rtc_gpio_pulldown_dis(gpio);
            } else {
                rtc_gpio_pulldown_en(gpio);
                rtc_gpio_pullup_dis(gpio);
            }
            esp_sleep_enable_ext0_wakeup(gpio, wakeActiveLow ? 0 : 1);
        }
#elif defined(SOC_GPIO_SUPPORT_DEEPSLEEP_WAKEUP) && SOC_GPIO_SUPPORT_DEEPSLEEP_WAKEUP
        // ESP32-C3 (RISC-V) uses deep-sleep GPIO wakeup instead of EXT0.
        if (esp_sleep_is_valid_wakeup_gpio(gpio)) {
            if (wakeActiveLow) {
                gpio_pullup_en(gpio);
                gpio_pulldown_dis(gpio);
            } else {
                gpio_pulldown_en(gpio);
                gpio_pullup_dis(gpio);
            }
            esp_deep_sleep_enable_gpio_wakeup(
                1ULL << static_cast<uint8_t>(wakePin),
                wakeActiveLow ? ESP_GPIO_WAKEUP_GPIO_LOW : ESP_GPIO_WAKEUP_GPIO_HIGH);
        }
#else
        (void)gpio;
        (void)wakeActiveLow;
#endif
    }
    esp_deep_sleep_start();
    for (;;) {
        delay(100);
    }
}

void setCpuLowPower(bool lowPower) {
    static bool s_lowPower = false;
    static uint32_t s_defaultMhz = 0u;
    if (s_defaultMhz == 0u) {
        s_defaultMhz = getCpuFrequencyMhz();
    }
    if (s_lowPower == lowPower) return;
    s_lowPower = lowPower;
    if (lowPower && s_defaultMhz > 80u) {
        setCpuFrequencyMhz(80u);
    } else if (!lowPower && s_defaultMhz >= 80u) {
        setCpuFrequencyMhz(s_defaultMhz);
    }
}

void spiBegin(int8_t sck, int8_t miso, int8_t mosi, int8_t ss) {
    if (sck >= 0 && mosi >= 0) {
        SPI.begin(sck, miso, mosi, ss);
    }
}

void spiEnd() {
    SPI.end();
}

void i2cBegin(int8_t sda, int8_t scl, uint32_t clockHz) {
    if (sda < 0 || scl < 0) {
        g_i2cInitialized = false;
        return;
    }
    g_i2cInitialized = Wire.begin(sda, scl, clockHz);
    if (g_i2cInitialized) {
        Wire.setTimeOut(50);
    }
}

void i2cSetClock(uint32_t clockHz) {
    if (g_i2cInitialized) {
        Wire.setClock(clockHz);
    }
}

bool i2cBusReady() {
    return g_i2cInitialized;
}

bool readBatteryAdcVolts(int8_t adcPin, float dividerScale, float& outVolts) {
    if (adcPin < 0) return false;
    (void)analogReadMilliVolts(adcPin);
    delay(5);
    uint32_t sumMv = 0;
    constexpr uint8_t kSamples = 20;
    for (uint8_t i = 0; i < kSamples; ++i) {
        sumMv += static_cast<uint32_t>(analogReadMilliVolts(adcPin));
    }
    const float avgMv = static_cast<float>(sumMv) / static_cast<float>(kSamples);
    outVolts = (avgMv * 0.001f) * dividerScale;
    return true;
}

fs::FS& internalFs() {
    return LittleFS;
}

bool mountLittleFsNoFormat() {
    // Never auto-format on failure to protect user data (consistent with ESP8266 policy).
    // Pin mount path explicitly so fsTruncateFile() VFS path is guaranteed to match.
    return LittleFS.begin(false, kLittleFsMountPath);
}

hal::StorageSpace littleFsSpace() {
    hal::StorageSpace out{};
    const size_t total = LittleFS.totalBytes();
    if (total > 0u) {
        out.ready = true;
        out.totalBytes = static_cast<uint64_t>(total);
        out.usedBytes = static_cast<uint64_t>(LittleFS.usedBytes());
    }
    return out;
}

bool fsTruncateFile(fs::FS& fs, const char* path, uint32_t newSize) {
    if (!path || path[0] != '/') return false;
    if (newSize == 0u) {
        return !fs.exists(path) || fs.remove(path);
    }
    if (&fs != &internalFs()) return false;
    // Arduino-ESP32 fs::File lacks File::truncate(); use LittleFS VFS POSIX truncate().
    char vfsPath[128];
    const int n = std::snprintf(vfsPath, sizeof(vfsPath), "%s%s", kLittleFsMountPath, path);
    if (n <= 0 || static_cast<size_t>(n) >= sizeof(vfsPath)) return false;
    return ::truncate(vfsPath, static_cast<off_t>(newSize)) == 0;
}

fs::FS& sdFs() {
    return SD;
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
        SD.end();
        if (SD.begin(static_cast<uint8_t>(csPin), SPI, freqsHz[i])) {
            mounted = true;
            mountedHz = freqsHz[i];
            break;
        }
        delayMs(20);
    }
    if (diagOut && diagCap > 0u) {
        if (mounted) {
            std::snprintf(diagOut, diagCap, "OK %uk", static_cast<unsigned>(mountedHz / 1000u));
        } else {
            std::snprintf(diagOut, diagCap, "MountFail");
        }
    }
    return mounted;
}

void sdUnmount() {
    SD.end();
}

hal::StorageSpace sdSpace() {
    hal::StorageSpace out{};
    const uint64_t total = SD.totalBytes();
    if (total > 0u) {
        out.ready = true;
        out.totalBytes = total;
        out.usedBytes = SD.usedBytes();
    }
    return out;
}

bool DirIterator::open(fs::FS& fs, const char* dirPath) {
    close();
    if (!dirPath || dirPath[0] == '\0') return false;
    dir_ = fs.open(dirPath);
    if (!dir_ || !dir_.isDirectory()) {
        close();
        return false;
    }
    return true;
}

bool DirIterator::next(char* nameOut, size_t nameCap, bool& isDirOut, uint32_t& fileSizeOut) {
    if (!dir_) return false;
    fs::File entry = dir_.openNextFile();
    if (!entry) return false;
    if (nameOut && nameCap > 0) {
        const char* name = baseName(entry.name());
        std::snprintf(nameOut, nameCap, "%.*s",
                      static_cast<int>(nameCap - 1u), name);
    }
    isDirOut = entry.isDirectory();
    fileSizeOut = isDirOut ? 0u : static_cast<uint32_t>(entry.size());
    entry.close();
    return true;
}

void DirIterator::close() {
    if (dir_) dir_.close();
}

void httpCollectHeaders(HttpServer& server, const char* keys[], size_t count) {
    server.collectHeaders(keys, count);
}

void wifiSleep() {
    WiFi.mode(WIFI_OFF);
}

void wifiWake() {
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
    WiFi.mode(WIFI_AP);
    return WiFi.softAP(ssid, pass);
}

void wifiDisconnectAll() {
    WiFi.softAPdisconnect(true);
    WiFi.disconnect(true, false);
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
    return WiFi.encryptionType(index) != WIFI_AUTH_OPEN;
}

void sntpStartUtc(const char* primary, const char* secondary, void (*onSynced)()) {
    g_sntpCallback = onSynced;
    sntp_set_time_sync_notification_cb(onEsp32SntpSync);
    configTzTime("UTC0", primary, secondary);
}

void sntpClearCallback() {
    g_sntpCallback = nullptr;
    sntp_set_time_sync_notification_cb(nullptr);
}

uint32_t otaMaxFirmwareBytes() {
    return ESP.getFreeSketchSpace();
}

bool otaBegin(uint32_t /*maxSpace*/) {
    return Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH);
}

bool otaValidateHeader(const uint8_t* data, size_t len) {
    return hal::isValidEspImageHeader(kTargetChipFamily, data, len);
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
#endif  // INKSLIP_TARGET_ESP32_FAMILY

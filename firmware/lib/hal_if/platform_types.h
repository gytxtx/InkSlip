#pragma once

#include <cstddef>
#include <cstdint>

namespace hal {

enum class ChipFamily : uint8_t {
    kUnknown = 0,
    kNative,
    kEsp8266,
    kEsp32,
    kEsp32C3,
    kEsp32S3,
};

enum class PanelKind : uint8_t {
    kNone = 0,
    kGdem029a01,  // 2.9" 128x296 IL3820 / SSD1608 (GxEPD2_290)
};

enum class RtcKind : uint8_t {
    kNone = 0,
    kBl8025t,  // BL8025T / RX-8025T on I2C (0x32)
};

enum class EnvSensorKind : uint8_t {
    kNone = 0,
    kSht3x,  // SHT30/SHT31/SHT35 on I2C (0x44 / 0x45)
};

struct StorageSpace {
    bool ready = false;
    uint64_t totalBytes = 0;
    uint64_t usedBytes = 0;
};

struct SystemInfo {
    ChipFamily chipFamily = ChipFamily::kUnknown;
    const char* chipName = "unknown";
    const char* boardName = "unknown";
    uint16_t cpuMhz = 0;
    uint8_t cpuCores = 1;
    uint32_t freeHeapBytes = 0;
    uint32_t maxAllocBlockBytes = 0;
    uint32_t flashSizeBytes = 0;
    uint32_t psramTotalBytes = 0;
    uint32_t psramFreeBytes = 0;
    bool hasPsram = false;
};

// Validate the leading Espressif application image header bytes before writing OTA flash.
// Checks magic byte 0xE9 on all Espressif SoCs and verifies esp_image_header_t.chip_id
// (bytes 12..13, little-endian) on ESP32-family targets when at least 14 bytes are present.
inline bool isValidEspImageHeader(ChipFamily chip, const uint8_t* data, size_t len) {
    if (!data || len == 0u || data[0] != 0xE9u) return false;
    if (chip == ChipFamily::kEsp8266) return true;
    if (len < 14u) return true;
    const uint16_t chipId = static_cast<uint16_t>(
        static_cast<uint16_t>(data[12]) | (static_cast<uint16_t>(data[13]) << 8));
    switch (chip) {
        case ChipFamily::kEsp32:   return chipId == 0x0000u;  // ESP_CHIP_ID_ESP32
        case ChipFamily::kEsp32C3: return chipId == 0x0005u;  // ESP_CHIP_ID_ESP32C3
        case ChipFamily::kEsp32S3: return chipId == 0x0009u;  // ESP_CHIP_ID_ESP32S3
        default:                   return false;
    }
}

}  // namespace hal

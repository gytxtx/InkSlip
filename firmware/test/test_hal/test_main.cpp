#include <cstddef>
#include <cstdint>
#include <cstring>
#include <unity.h>

#include "app_info.h"
#include "config_store.h"
#include "display_types.h"
#include "font_format.h"
#include "library_if.h"
#include "platform_types.h"
#include "progmem.h"
#include "stream_if.h"
#include "weather_cache.h"
#include "../../src/boards/board_select.h"

namespace {

static const uint8_t kBytes[4] INKSLIP_PROGMEM = {0x12u, 0x34u, 0x56u, 0x78u};
static const uint16_t kWords[2] INKSLIP_PROGMEM = {0xABCDu, 0x1234u};
static const uint32_t kDwords[2] INKSLIP_PROGMEM = {0xDEADBEEFu, 0x01020304u};
static const char kMsg[] INKSLIP_PROGMEM = "InkSlip-HAL";
static const char* const kPtrTable[1] INKSLIP_PROGMEM = {kMsg};

class MemoryIndexStore : public hal::IIndexStore {
public:
    uint32_t size() const override { return size_; }
    size_t readAt(uint32_t offset, uint8_t* dst, size_t len) const override {
        if (!dst || offset >= size_ || len == 0) return 0;
        const size_t avail = static_cast<size_t>(size_ - offset);
        const size_t take = (len < avail) ? len : avail;
        std::memcpy(dst, buf_ + offset, take);
        return take;
    }
    bool writeAt(uint32_t offset, const uint8_t* src, size_t len) override {
        if (offset + len > sizeof(buf_)) return false;
        if (len > 0 && src) std::memcpy(buf_ + offset, src, len);
        if (offset + len > size_) size_ = static_cast<uint32_t>(offset + len);
        return true;
    }
    bool truncate(uint32_t newSize) override {
        if (newSize > sizeof(buf_)) return false;
        size_ = newSize;
        return true;
    }

private:
    uint8_t buf_[512]{};
    uint32_t size_ = 0;
};

}  // namespace

void test_progmem_unified_helpers() {
    TEST_ASSERT_EQUAL_INT(0, INKSLIP_USE_PROGMEM);
    TEST_ASSERT_EQUAL_UINT8(0x12u, INKSLIP_PGM_READ_U8(&kBytes[0]));
    TEST_ASSERT_EQUAL_UINT8(0x78u, INKSLIP_PGM_READ_U8(&kBytes[3]));
    TEST_ASSERT_EQUAL_UINT16(0xABCDu, INKSLIP_PGM_READ_U16(&kWords[0]));
    TEST_ASSERT_EQUAL_UINT16(0x1234u, INKSLIP_PGM_READ_U16(&kWords[1]));
    TEST_ASSERT_EQUAL_UINT32(0xDEADBEEFu, INKSLIP_PGM_READ_U32(&kDwords[0]));
    TEST_ASSERT_EQUAL_UINT32(0x01020304u, INKSLIP_PGM_READ_U32(&kDwords[1]));

    uint8_t copied[4]{};
    INKSLIP_PGM_MEMCPY(copied, kBytes, sizeof(copied));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(kBytes, copied, 4);

    const char* p = reinterpret_cast<const char*>(INKSLIP_PGM_READ_PTR(&kPtrTable[0]));
    TEST_ASSERT_NOT_NULL(p);
    char strBuf[16]{};
    INKSLIP_PGM_STRNCPY(strBuf, p, sizeof(strBuf) - 1u);
    TEST_ASSERT_EQUAL_STRING("InkSlip-HAL", strBuf);
}

void test_platform_types_and_native_board_contract() {
    hal::SystemInfo info{};
    TEST_ASSERT_EQUAL(hal::ChipFamily::kUnknown, info.chipFamily);
    TEST_ASSERT_FALSE(info.hasPsram);
    TEST_ASSERT_EQUAL_UINT32(0u, info.psramTotalBytes);
    TEST_ASSERT_EQUAL_UINT32(0u, info.psramFreeBytes);

    hal::StorageSpace space{};
    TEST_ASSERT_FALSE(space.ready);
    TEST_ASSERT_EQUAL_UINT64(0u, space.totalBytes);
    TEST_ASSERT_EQUAL_UINT64(0u, space.usedBytes);

    TEST_ASSERT_EQUAL_STRING("native_sim", board::kBoardName);
    TEST_ASSERT_EQUAL(hal::ChipFamily::kNative, board::kExpectedChip);
    TEST_ASSERT_EQUAL_INT8(-1, board::kPinUnassigned);
    TEST_ASSERT_EQUAL_UINT16(296u, board::kDisplayWidth);
    TEST_ASSERT_EQUAL_UINT16(128u, board::kDisplayHeight);
    TEST_ASSERT_EQUAL(hal::PanelKind::kNone, board::kPanelKind);
    TEST_ASSERT_EQUAL(hal::RtcKind::kNone, board::kRtcKind);
    TEST_ASSERT_EQUAL(hal::EnvSensorKind::kNone, board::kEnvSensorKind);
    TEST_ASSERT_FALSE(board::kHasDisplayPanel);
    TEST_ASSERT_FALSE(board::kHasSdSlot);
}

void test_ota_image_header_validation_per_chip() {
    uint8_t img[16]{};
    TEST_ASSERT_FALSE(hal::isValidEspImageHeader(hal::ChipFamily::kEsp8266, nullptr, 16));
    TEST_ASSERT_FALSE(hal::isValidEspImageHeader(hal::ChipFamily::kEsp8266, img, 0));
    TEST_ASSERT_FALSE(hal::isValidEspImageHeader(hal::ChipFamily::kEsp8266, img, 16));

    img[0] = 0xE9u;
    // ESP8266 only checks magic byte 0xE9.
    TEST_ASSERT_TRUE(hal::isValidEspImageHeader(hal::ChipFamily::kEsp8266, img, 1));
    TEST_ASSERT_TRUE(hal::isValidEspImageHeader(hal::ChipFamily::kEsp8266, img, 16));

    // ESP32 (chip_id = 0x0000)
    img[12] = 0x00u;
    img[13] = 0x00u;
    TEST_ASSERT_TRUE(hal::isValidEspImageHeader(hal::ChipFamily::kEsp32, img, sizeof(img)));
    TEST_ASSERT_FALSE(hal::isValidEspImageHeader(hal::ChipFamily::kEsp32C3, img, sizeof(img)));
    TEST_ASSERT_FALSE(hal::isValidEspImageHeader(hal::ChipFamily::kEsp32S3, img, sizeof(img)));

    // ESP32-C3 (chip_id = 0x0005)
    img[12] = 0x05u;
    img[13] = 0x00u;
    TEST_ASSERT_TRUE(hal::isValidEspImageHeader(hal::ChipFamily::kEsp32C3, img, sizeof(img)));
    TEST_ASSERT_FALSE(hal::isValidEspImageHeader(hal::ChipFamily::kEsp32, img, sizeof(img)));
    TEST_ASSERT_FALSE(hal::isValidEspImageHeader(hal::ChipFamily::kEsp32S3, img, sizeof(img)));

    // ESP32-S3 (chip_id = 0x0009)
    img[12] = 0x09u;
    img[13] = 0x00u;
    TEST_ASSERT_TRUE(hal::isValidEspImageHeader(hal::ChipFamily::kEsp32S3, img, sizeof(img)));
    TEST_ASSERT_FALSE(hal::isValidEspImageHeader(hal::ChipFamily::kEsp32, img, sizeof(img)));
    TEST_ASSERT_FALSE(hal::isValidEspImageHeader(hal::ChipFamily::kEsp32C3, img, sizeof(img)));

    // Short leading fragment (< 14 B) still accepts valid magic byte 0xE9.
    TEST_ASSERT_TRUE(hal::isValidEspImageHeader(hal::ChipFamily::kEsp32S3, img, 4));
    TEST_ASSERT_FALSE(hal::isValidEspImageHeader(hal::ChipFamily::kUnknown, img, sizeof(img)));
}

void test_reader_config_binary_layout_stability() {
    // Guard against accidental ABI / packed struct drift across architectures (ESP8266/ESP32/RISC-V).
    services::ReaderConfig cfg{};
    TEST_ASSERT_EQUAL_UINT16(4u, services::ReaderConfig::kCurrentVersion);
    TEST_ASSERT_EQUAL_UINT32(0u, offsetof(services::ReaderConfig, magic));
    TEST_ASSERT_EQUAL_UINT32(4u, offsetof(services::ReaderConfig, version));
    TEST_ASSERT_EQUAL_UINT32(sizeof(services::ReaderConfig) - sizeof(uint32_t),
                             offsetof(services::ReaderConfig, checksum));

    // Verify cross-platform packed sizes of persistent binary formats (.rfnt & weather.bin).
    TEST_ASSERT_EQUAL_UINT32(16u, sizeof(gfx::RfntHeader));
    TEST_ASSERT_EQUAL_UINT32(12u, sizeof(gfx::RfntGlyphEntry));
    TEST_ASSERT_EQUAL_UINT32(22u, sizeof(services::WeatherForecastDay));
    TEST_ASSERT_EQUAL_UINT32(sizeof(services::WeatherSnapshot) - sizeof(uint32_t),
                             offsetof(services::WeatherSnapshot, checksum));

    MemoryIndexStore store;
    cfg.utcOffsetMinutes = 480;
    cfg.setLocale("en");
    cfg.setLastBook("/books/demo.txt", true);
    TEST_ASSERT_TRUE(services::ConfigStore::save(store, cfg));

    services::ReaderConfig loaded{};
    TEST_ASSERT_TRUE(services::ConfigStore::load(store, loaded));
    TEST_ASSERT_EQUAL_INT16(480, loaded.utcOffsetMinutes);
    TEST_ASSERT_EQUAL_STRING("en", loaded.localeCode());
    TEST_ASSERT_TRUE(loaded.matchesLastBook("/books/demo.txt", true));

    // Verify v3 -> v4 config migration preserves legacy fields seamlessly.
    MemoryIndexStore legacyStore;
    services::ReaderConfig v3{};
    v3.version = 3u;
    v3.utcOffsetMinutes = -300;
    v3.flags |= services::ReaderConfig::kLangMask;  // legacy en bit
    v3.setLastBook("/books/v3.txt", false);
    constexpr size_t kV3Prefix = offsetof(services::ReaderConfig, locale);
    uint8_t rawV3[kV3Prefix + 4u]{};
    std::memcpy(rawV3, &v3, kV3Prefix);
    const uint32_t csum = hal::checksum32(rawV3, kV3Prefix);
    std::memcpy(rawV3 + kV3Prefix, &csum, sizeof(csum));
    TEST_ASSERT_TRUE(legacyStore.writeAt(0, rawV3, sizeof(rawV3)));

    services::ReaderConfig migrated{};
    TEST_ASSERT_TRUE(services::ConfigStore::load(legacyStore, migrated));
    TEST_ASSERT_EQUAL_UINT16(services::ReaderConfig::kCurrentVersion, migrated.version);
    TEST_ASSERT_EQUAL_INT16(-300, migrated.utcOffsetMinutes);
    TEST_ASSERT_EQUAL_STRING("en", migrated.localeCode());
    TEST_ASSERT_TRUE(migrated.matchesLastBook("/books/v3.txt", false));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_progmem_unified_helpers);
    RUN_TEST(test_platform_types_and_native_board_contract);
    RUN_TEST(test_ota_image_header_validation_per_chip);
    RUN_TEST(test_reader_config_binary_layout_stability);
    return UNITY_END();
}

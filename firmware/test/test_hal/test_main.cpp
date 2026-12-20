#include <cstddef>
#include <cstdint>
#include <cstring>
#include <unity.h>

#include "app_info.h"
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
    TEST_ASSERT_EQUAL_INT(0, INKSLIP_PGM_STRCMP("InkSlip-HAL", kMsg));
    TEST_ASSERT_NOT_EQUAL(0, INKSLIP_PGM_STRCMP("Other", kMsg));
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

void test_persistent_binary_layout_stability() {
    // Verify cross-platform packed sizes of persistent binary formats (.rfnt & weather.bin).
    TEST_ASSERT_EQUAL_UINT32(16u, sizeof(gfx::RfntHeader));
    TEST_ASSERT_EQUAL_UINT32(12u, sizeof(gfx::RfntGlyphEntry));
    TEST_ASSERT_EQUAL_UINT32(22u, sizeof(services::WeatherForecastDay));
    TEST_ASSERT_EQUAL_UINT32(sizeof(services::WeatherSnapshot) - sizeof(uint32_t),
                             offsetof(services::WeatherSnapshot, checksum));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_progmem_unified_helpers);
    RUN_TEST(test_platform_types_and_native_board_contract);
    RUN_TEST(test_ota_image_header_validation_per_chip);
    RUN_TEST(test_persistent_binary_layout_stability);
    return UNITY_END();
}

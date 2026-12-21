#pragma once

#include <cstdint>
#include "types.h"

// Generic ESP32 / ESP32-C3 / ESP32-S3 bring-up board profile (compile-verified baseline).
// Override pins in a board-specific header when adapting concrete hardware.
namespace board {

#if defined(INKSLIP_BOARD_ESP32C3_GENERIC)
constexpr const char* kBoardName = "esp32c3_generic";
constexpr uint16_t kDisplayWidth = 296;
constexpr uint16_t kDisplayHeight = 128;
constexpr core::BoardCaps kBoardCaps = core::kCapWifi;
#elif defined(INKSLIP_BOARD_ESP32S3_GENERIC)
constexpr const char* kBoardName = "esp32s3_generic";
constexpr uint16_t kDisplayWidth = 400;
constexpr uint16_t kDisplayHeight = 300;
constexpr core::BoardCaps kBoardCaps = core::kCapWifi | core::kCapLargeDisplay;
#else
constexpr const char* kBoardName = "esp32_generic";
constexpr uint16_t kDisplayWidth = 400;
constexpr uint16_t kDisplayHeight = 300;
constexpr core::BoardCaps kBoardCaps = core::kCapWifi | core::kCapLargeDisplay;
#endif

constexpr bool kHardwareVerified = false;
constexpr int8_t kPinUnassigned = -1;

constexpr uint16_t kPanelPhysicalWidth = kDisplayHeight;
constexpr uint16_t kPanelPhysicalHeight = kDisplayWidth;

constexpr bool kHasDisplayPanel = false;
constexpr bool kHasSharedSpiI2cBus = false;
constexpr bool kHasDualRightKeyAutoDetect = false;
constexpr bool kSerialTxOnly = false;
constexpr bool kHasSdSlot = false;
constexpr bool kHasRtc = false;
constexpr bool kHasSht30 = false;
constexpr bool kHasBatteryAdc = false;
constexpr bool kHasMidKey = false;
constexpr bool kHasRightKey = false;
constexpr bool kKeyActiveLow = true;

constexpr int8_t kPinSpiClk = kPinUnassigned;
constexpr int8_t kPinSpiMosi = kPinUnassigned;
constexpr int8_t kPinSpiMiso = kPinUnassigned;
constexpr int8_t kPinI2cSda = kPinUnassigned;
constexpr int8_t kPinI2cScl = kPinUnassigned;
constexpr int8_t kPinSensorPwrEn = kPinUnassigned;
constexpr int8_t kPinEpdCs = kPinUnassigned;
constexpr int8_t kPinEpdDc = kPinUnassigned;
constexpr int8_t kPinEpdRst = kPinUnassigned;
constexpr int8_t kPinEpdBusy = kPinUnassigned;
constexpr int8_t kPinSdCs = kPinUnassigned;
constexpr int8_t kPinKeyMid = kPinUnassigned;
constexpr int8_t kPinKeyRight = kPinUnassigned;
constexpr uint8_t kPinKeyRightAuto = 0;
constexpr uint8_t kPinKeyRightGpio3 = 3;
constexpr uint8_t kPinKeyRightGpio5 = 5;
constexpr int8_t kPinWakeup = kPinUnassigned;
constexpr int8_t kPinBatteryAdc = kPinUnassigned;
constexpr float kBatteryDividerScale = 2.0f;
constexpr float kBatteryLowSleepVolt = 3.30f;

constexpr uint8_t kI2cAddrRtc = 0x32;
constexpr uint8_t kI2cAddrSht30 = 0x44;
constexpr uint8_t kI2cAddrSht30Alt = 0x45;

constexpr uint32_t kSdFreqHighHz = 4000000u;
constexpr uint32_t kSdFreqMidHz = 1000000u;
constexpr uint32_t kSdFreqLowHz = 400000u;

}  // namespace board

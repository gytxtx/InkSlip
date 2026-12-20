#pragma once

#include <cstdint>
#include "platform_types.h"

// Generic ESP32 (Xtensa LX6, dual-core) bring-up / compilation profile.
// IMPORTANT: Hardware wiring is NOT finalized for a specific ESP32 board yet.
// All peripheral GPIO pins remain explicitly unassigned (kPinUnassigned = -1)
// so no fabricated pin assignments or unverified external peripherals are driven.
//
// To adapt a real ESP32 e-reader board, copy this file to a board-specific header
// (e.g. board_esp32_myboard.h), assign verified GPIOs and panel macro, and add a
// dedicated PlatformIO environment. See firmware/PORTING.md for details.

namespace board {

constexpr const char* kBoardName = "esp32_generic";
constexpr hal::ChipFamily kExpectedChip = hal::ChipFamily::kEsp32;
constexpr bool kHardwareVerified = false;

constexpr int8_t kPinUnassigned = -1;

// Logical canvas geometry remains 296x128 until a concrete display panel is bound.
constexpr hal::PanelKind kPanelKind     = hal::PanelKind::kNone;
constexpr uint16_t kPanelPhysicalWidth  = 128;
constexpr uint16_t kPanelPhysicalHeight = 296;
constexpr uint16_t kDisplayWidth        = 296;
constexpr uint16_t kDisplayHeight       = 128;

// Board hardware capability flags (disabled until concrete board pins are defined)
constexpr bool kHasDisplayPanel           = false;
constexpr bool kHasSharedSpiI2cBus        = false;
constexpr bool kHasDualRightKeyAutoDetect = false;
constexpr bool kSerialTxOnly              = false;
constexpr bool kHasSdSlot                 = false;
constexpr bool kHasRtc                    = false;
constexpr bool kHasSht30                  = false;
constexpr hal::RtcKind kRtcKind           = hal::RtcKind::kNone;
constexpr hal::EnvSensorKind kEnvSensorKind = hal::EnvSensorKind::kNone;
constexpr bool kHasBatteryAdc             = false;
constexpr bool kHasMidKey                 = false;
constexpr bool kHasRightKey               = false;
constexpr bool kKeyActiveLow              = true;

// Unassigned peripheral pins (intentionally -1; do NOT fabricate pin numbers)
constexpr int8_t kPinSpiClk      = kPinUnassigned;
constexpr int8_t kPinSpiMosi     = kPinUnassigned;
constexpr int8_t kPinSpiMiso     = kPinUnassigned;
constexpr int8_t kPinI2cSda      = kPinUnassigned;
constexpr int8_t kPinI2cScl      = kPinUnassigned;
constexpr int8_t kPinSensorPwrEn = kPinUnassigned;

constexpr int8_t kPinEpdCs   = kPinUnassigned;
constexpr int8_t kPinEpdDc   = kPinUnassigned;
constexpr int8_t kPinEpdRst  = kPinUnassigned;
constexpr int8_t kPinEpdBusy = kPinUnassigned;

constexpr int8_t kPinSdCs = kPinUnassigned;

constexpr int8_t  kPinKeyMid         = kPinUnassigned;
constexpr int8_t  kPinKeyRight       = kPinUnassigned;
constexpr uint8_t kPinKeyRightAuto   = 0;
constexpr uint8_t kPinKeyRightGpio3  = 3;
constexpr uint8_t kPinKeyRightGpio5  = 5;
constexpr int8_t  kPinWakeup         = kPinUnassigned;

constexpr int8_t kPinBatteryAdc      = kPinUnassigned;
constexpr float kBatteryDividerScale = 1.0f;
constexpr float kBatteryLowSleepVolt = 3.30f;
constexpr float kBatteryBootMinVolt  = 3.10f;

constexpr uint8_t kI2cAddrRtc      = 0x32;
constexpr uint8_t kI2cAddrSht30    = 0x44;
constexpr uint8_t kI2cAddrSht30Alt = 0x45;

constexpr uint32_t kSdFreqHighHz = 4000000u;
constexpr uint32_t kSdFreqMidHz  = 1000000u;
constexpr uint32_t kSdFreqLowHz  = 400000u;

}  // namespace board

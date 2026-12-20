#pragma once

#include <cstdint>
#include "platform_types.h"

// Production board profile:
// 2.9" ESP8266 E-Ink Reader (GDEM029A01 / IL3820 / SSD1608, V2.3x and V2.41+ PCBs).
// Compatible with "甘草酸不酸" 2.9" open-source e-paper reader hardware.
// Status: Primary platform, hardware-verified.

#define INKSLIP_PANEL_GDEM029A01 1

namespace board {

constexpr const char* kBoardName = "esp8266_gdem029a01";
constexpr hal::ChipFamily kExpectedChip = hal::ChipFamily::kEsp8266;
constexpr bool kHardwareVerified = true;

constexpr int8_t kPinUnassigned = -1;

// Physical display panel: 2.9" GDEM029A01 (IL3820 / SSD1608)
// Native hardware coordinates: 128 x 296; Logical landscape UI: 296 x 128
constexpr hal::PanelKind kPanelKind     = hal::PanelKind::kGdem029a01;
constexpr uint16_t kPanelPhysicalWidth  = 128;
constexpr uint16_t kPanelPhysicalHeight = 296;
constexpr uint16_t kDisplayWidth        = 296;
constexpr uint16_t kDisplayHeight       = 128;

// Board hardware capability flags
constexpr bool kHasDisplayPanel           = true;
constexpr bool kHasSharedSpiI2cBus        = true;
constexpr bool kHasDualRightKeyAutoDetect = true;
constexpr bool kSerialTxOnly              = true;  // Frees GPIO3 (RX) for Right Key on V2.41+
constexpr bool kHasSdSlot                 = true;
constexpr bool kHasRtc                    = true;
constexpr bool kHasSht30                  = true;
constexpr hal::RtcKind kRtcKind           = hal::RtcKind::kBl8025t;
constexpr hal::EnvSensorKind kEnvSensorKind = hal::EnvSensorKind::kSht3x;
constexpr bool kHasBatteryAdc             = true;
constexpr bool kHasMidKey                 = true;
constexpr bool kHasRightKey               = true;
constexpr bool kKeyActiveLow              = true;

// Shared HSPI pins (EPD + MicroSD) and Soft-I2C pins (BL8025T + SHT30)
constexpr int8_t kPinSpiClk      = 14;  // HSPI SCLK / I2C SCL (via 330R)
constexpr int8_t kPinSpiMosi     = 13;  // HSPI MOSI / I2C SDA (via 330R)
constexpr int8_t kPinSpiMiso     = 12;  // HSPI MISO / ADC & SHT30 power enable MOSFET
constexpr int8_t kPinI2cSda      = 13;  // Shared with HSPI MOSI
constexpr int8_t kPinI2cScl      = 14;  // Shared with HSPI SCLK
constexpr int8_t kPinSensorPwrEn = 12;  // Shared with HSPI MISO

// E-Ink display control pins
constexpr int8_t kPinEpdCs   = 15;
constexpr int8_t kPinEpdDc   = 0;   // Shared with Middle Key (active low)
constexpr int8_t kPinEpdRst  = 2;
constexpr int8_t kPinEpdBusy = 4;

// MicroSD chip select
constexpr int8_t kPinSdCs = 5;

// Buttons (active low). Left button is wired to CH_PD (hardware reset).
constexpr int8_t  kPinKeyMid         = 0;  // Shared with EPD DC
constexpr int8_t  kPinKeyRight       = 3;  // Default V2.41+ right key pin
constexpr uint8_t kPinKeyRightAuto   = 0;  // Runtime silent auto-detect (GPIO3 vs GPIO5)
constexpr uint8_t kPinKeyRightGpio3  = 3;  // V2.41+ (V2.43/V2.44): GPIO3 (RX)
constexpr uint8_t kPinKeyRightGpio5  = 5;  // V2.3x: GPIO5 (shared with SD_CS)
constexpr int8_t  kPinWakeup         = kPinUnassigned;  // Hardware reset / CH_PD wake

// Battery voltage divider on V2.43: R11=4.7K, R12=1K -> ratio 5.7
constexpr int8_t kPinBatteryAdc      = kPinUnassigned;  // Uses ESP8266 dedicated A0
constexpr float kBatteryDividerScale = 5.7f;
constexpr float kBatteryLowSleepVolt = 3.30f;
constexpr float kBatteryBootMinVolt  = 3.10f;

// I2C addresses
constexpr uint8_t kI2cAddrRtc      = 0x32;  // BL8025T / RX8025T
constexpr uint8_t kI2cAddrSht30    = 0x44;  // SHT30-DIS
constexpr uint8_t kI2cAddrSht30Alt = 0x45;

// MicroSD SPI fallback clock ladder (330R series resistors on MOSI/SCLK)
constexpr uint32_t kSdFreqHighHz = 4000000u;
constexpr uint32_t kSdFreqMidHz  = 1000000u;
constexpr uint32_t kSdFreqLowHz  = 400000u;

}  // namespace board

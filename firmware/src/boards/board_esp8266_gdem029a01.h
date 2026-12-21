#pragma once

#include <cstdint>
#include "types.h"

// Primary hardware-verified board profile:
// 2.9" ESP8266 E-Ink Reader (GDEM029A01 / IL3820 / SSD1608, V2.3x & V2.41+ PCBs).
#define INKSLIP_PANEL_IL3820 1

namespace board {

constexpr const char* kBoardName = "esp8266_gdem029a01";
constexpr bool kHardwareVerified = true;
constexpr int8_t kPinUnassigned = -1;

// Physical panel 128x296; logical landscape UI 296x128
constexpr uint16_t kPanelPhysicalWidth = 128;
constexpr uint16_t kPanelPhysicalHeight = 296;
constexpr uint16_t kDisplayWidth = 296;
constexpr uint16_t kDisplayHeight = 128;

constexpr core::BoardCaps kBoardCaps =
    core::kCapSd | core::kCapRtc | core::kCapTempHumi | core::kCapWifi;

constexpr bool kHasDisplayPanel = true;
constexpr bool kHasSharedSpiI2cBus = true;
constexpr bool kHasDualRightKeyAutoDetect = true;
constexpr bool kSerialTxOnly = true;  // Frees GPIO3 (RX) for Right Key on V2.41+
constexpr bool kHasSdSlot = true;
constexpr bool kHasRtc = true;
constexpr bool kHasSht30 = true;
constexpr bool kHasBatteryAdc = true;
constexpr bool kHasMidKey = true;
constexpr bool kHasRightKey = true;
constexpr bool kKeyActiveLow = true;

// Shared HSPI (EPD + MicroSD) & Soft-I2C (BL8025T + SHT30) pins
constexpr int8_t kPinSpiClk = 14;
constexpr int8_t kPinSpiMosi = 13;
constexpr int8_t kPinSpiMiso = 12;
constexpr int8_t kPinI2cSda = 13;
constexpr int8_t kPinI2cScl = 14;
constexpr int8_t kPinSensorPwrEn = 12;

// E-Ink control pins
constexpr int8_t kPinEpdCs = 15;
constexpr int8_t kPinEpdDc = 0;   // Shared with Middle Key (active low)
constexpr int8_t kPinEpdRst = 2;
constexpr int8_t kPinEpdBusy = 4;

// MicroSD CS (V2.3x shared with Right Key; V2.41+ independent)
constexpr int8_t kPinSdCs = 5;

// Keys
constexpr int8_t kPinKeyMid = 0;
constexpr int8_t kPinKeyRight = 3;
constexpr uint8_t kPinKeyRightAuto = 0;
constexpr uint8_t kPinKeyRightGpio3 = 3;
constexpr uint8_t kPinKeyRightGpio5 = 5;
constexpr int8_t kPinWakeup = kPinUnassigned;

// Battery voltage divider (R11=4.7K, R12=1K -> ratio 5.7)
constexpr int8_t kPinBatteryAdc = kPinUnassigned;  // ESP8266 A0
constexpr float kBatteryDividerScale = 5.7f;
constexpr float kBatteryLowSleepVolt = 3.30f;

// I2C addresses
constexpr uint8_t kI2cAddrRtc = 0x32;
constexpr uint8_t kI2cAddrSht30 = 0x44;
constexpr uint8_t kI2cAddrSht30Alt = 0x45;

// MicroSD SPI fallback ladder (330R series resistors on MOSI/SCLK)
constexpr uint32_t kSdFreqHighHz = 4000000u;
constexpr uint32_t kSdFreqMidHz = 1000000u;
constexpr uint32_t kSdFreqLowHz = 400000u;

}  // namespace board

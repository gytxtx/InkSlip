#pragma once

#include <cstdint>

namespace board {

// Physical display panel: 2.9" GDEM029A01 (IL3820 / SSD1608)
// Native hardware coordinates: 128 x 296; Logical landscape UI: 296 x 128
constexpr uint16_t kPanelPhysicalWidth  = 128;
constexpr uint16_t kPanelPhysicalHeight = 296;
constexpr uint16_t kDisplayWidth        = 296;
constexpr uint16_t kDisplayHeight       = 128;

// Shared HSPI pins (EPD + MicroSD) and Soft-I2C pins (BL8025T + SHT30)
constexpr uint8_t kPinSpiClk   = 14;  // HSPI SCLK / I2C SCL (via 330R)
constexpr uint8_t kPinSpiMosi  = 13;  // HSPI MOSI / I2C SDA (via 330R)
constexpr uint8_t kPinSpiMiso  = 12;  // HSPI MISO / ADC & SHT30 power enable

// E-Ink display control pins
constexpr uint8_t kPinEpdCs    = 15;
constexpr uint8_t kPinEpdDc    = 0;   // Shared with Middle Key (active low)
constexpr uint8_t kPinEpdRst   = 2;
constexpr uint8_t kPinEpdBusy  = 4;

// MicroSD chip select
constexpr uint8_t kPinSdCs     = 5;

// Buttons (active low). Left button is wired to CH_PD (hardware reset).
constexpr uint8_t kPinKeyMid        = 0;  // Shared with EPD DC
constexpr uint8_t kPinKeyRightAuto  = 0;  // Runtime silent auto-detect (GPIO3 vs GPIO5)
constexpr uint8_t kPinKeyRightGpio3 = 3;  // V2.41+ (V2.43/V2.44): GPIO3 (RX)
constexpr uint8_t kPinKeyRightGpio5 = 5;  // V2.3x: GPIO5 (shared with SD_CS)

// Battery voltage divider on V2.43: R11=4.7K, R12=1K -> ratio 5.7
constexpr float kBatteryDividerScale = 5.7f;
constexpr float kBatteryLowSleepVolt = 3.30f;
constexpr float kBatteryBootMinVolt  = 3.10f;

// I2C addresses
constexpr uint8_t kI2cAddrRtc   = 0x32;  // BL8025T / RX8025T
constexpr uint8_t kI2cAddrSht30 = 0x44;  // SHT30-DIS

}  // namespace board

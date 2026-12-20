#pragma once

#include <cstdint>

namespace drivers {

enum class BusMode : uint8_t {
    kIdle = 0,
    kSpiEpd,
    kSpiSd,
    kI2cRtc,
    kI2cSht,
    kAdcBattery,
};

// Arbitrates board buses (SPI / I2C / sensor power rail / shared key pins).
// On ESP8266 V2.3x/V2.4x boards (board::kHasSharedSpiI2cBus == true):
// - GPIO13/14: shared between HSPI (EPD + MicroSD) and Soft-I2C (BL8025T + SHT30)
// - GPIO12: shared between HSPI MISO and ADC/SHT30 power enable MOSFET
// - GPIO0: shared between EPD DC and Middle Button (active low)
// - GPIO5: SD_CS (V2.41+ independent; V2.3x shared with Right Button)
// On boards with dedicated buses (kHasSharedSpiI2cBus == false), manages CS lines
// and optional sensor power gating without tearing down SPI during I2C/ADC access.
class BusManager {
public:
    void init(uint8_t rightKeyPin = 0);

    // Update runtime right-key pin mode (used when board::kHasDualRightKeyAutoDetect):
    // 0=Auto (monitor GPIO3 & GPIO5), 3=GPIO3, 5=GPIO5.
    void setRightKeyPin(uint8_t pin);
    uint8_t rightKeyPin() const { return rightKeyPin_; }

    // Acquire exclusive bus mode; safely releases previous mode first.
    void acquire(BusMode mode);
    bool trySensor(BusMode mode);

    // Release back to kIdle (restores shared key pins & turns off gated sensor rail).
    void release();

    BusMode mode() const { return mode_; }
    bool isMiddleKeySafeToRead() const;
    bool isRightKeySafeToRead() const;

private:
    bool usesSharedGpio5() const;
    void applyIdleKeyPins();
    void leaveCurrentMode();

    BusMode mode_ = BusMode::kIdle;
    uint8_t rightKeyPin_ = 0;
    bool spiStarted_ = false;
    bool i2cStarted_ = false;
};

}  // namespace drivers

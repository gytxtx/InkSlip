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

// Arbitrates shared ESP8266 pins on V2.43/V2.44 hardware:
// - GPIO13/14: shared between HSPI (EPD + MicroSD) and Soft-I2C (BL8025T + SHT30)
// - GPIO12: shared between HSPI MISO and ADC/SHT30 power enable MOSFET
// - GPIO0: shared between EPD DC and Middle Button (active low)
// - GPIO5: SD_CS (V2.41+ independent; V2.3x shared with Right Button)
class BusManager {
public:
    void init(uint8_t rightKeyPin = 0);

    // Update runtime right-key pin mode: 0=Auto (monitor GPIO3 & GPIO5), 3=GPIO3, 5=GPIO5.
    void setRightKeyPin(uint8_t pin);
    uint8_t rightKeyPin() const { return rightKeyPin_; }

    // Acquire exclusive bus mode; safely releases previous mode first.
    void acquire(BusMode mode);
    bool trySensor(BusMode mode);

    // Release back to kIdle (restores GPIO0 to INPUT_PULLUP for middle button,
    // restores GPIO5 to INPUT_PULLUP when shared/auto, turns off GPIO12 sensor/ADC power rail).
    void release();

    BusMode mode() const { return mode_; }
    bool isMiddleKeySafeToRead() const { return mode_ != BusMode::kSpiEpd; }
    bool isRightKeySafeToRead() const { return rightKeyPin_ == 3u || mode_ != BusMode::kSpiSd; }

private:
    bool usesSharedGpio5() const { return rightKeyPin_ != 3u; }
    void applyIdleKeyPins();
    void leaveCurrentMode();

    BusMode mode_ = BusMode::kIdle;
    uint8_t rightKeyPin_ = 0;
};

}  // namespace drivers

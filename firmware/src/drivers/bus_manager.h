#pragma once

#include <cstdint>
#include "status.h"

namespace drivers {

enum class BusMode : uint8_t {
    kIdle = 0,
    kSpiEpd = 1,
    kSpiSd = 2,
    kI2cRtc = 3,
    kI2cSht = 4,
    kAdcBattery = 5,
};

// Arbitrates shared HSPI (EPD/SD), Soft-I2C (RTC/SHT30), sensor power rail (GPIO12),
// and shared button pins (GPIO0 EPD_DC, V2.3x GPIO5 SD_CS).
class BusManager {
public:
    void init(uint8_t rightKeyPin = 0);
    void setRightKeyPin(uint8_t pin);
    uint8_t rightKeyPin() const { return rightKeyPin_; }

    bool acquire(BusMode mode);
    bool trySensor(BusMode mode);
    void release();
    bool waitSharedKeysReleased(uint32_t timeoutMs) const;
    void stopSpi();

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

// Mandatory RAII guard ensuring shared buses ALWAYS return to kIdle on scope exit (ADR-0011).
class BusGuard {
public:
    BusGuard(BusManager& bus, BusMode mode, bool tryOnly = false) : bus_(bus) {
        if (tryOnly) {
            acquired_ = bus_.trySensor(mode);
        } else {
            acquired_ = bus_.acquire(mode);
        }
    }

    ~BusGuard() {
        if (acquired_) {
            bus_.release();
        }
    }

    BusGuard(const BusGuard&) = delete;
    BusGuard& operator=(const BusGuard&) = delete;

    bool acquired() const { return acquired_; }
    core::Status status() const {
        return acquired_ ? core::Status::Ok() : core::Status::Fail(core::ErrorCode::kBusy);
    }

private:
    BusManager& bus_;
    bool acquired_ = false;
};

}  // namespace drivers

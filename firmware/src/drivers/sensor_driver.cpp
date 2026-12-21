#include "sensor_driver.h"

#include "boards/board_select.h"
#include "platform/platform_hal.h"

#if INKSLIP_TARGET_EMBEDDED
#include <Arduino.h>
#include <Wire.h>

namespace drivers {

namespace {
inline uint8_t bcdToDec(uint8_t v) { return static_cast<uint8_t>(((v >> 4) * 10u) + (v & 0x0Fu)); }
inline uint8_t decToBcd(uint8_t v) { return static_cast<uint8_t>(((v / 10u) << 4) | (v % 10u)); }
constexpr uint8_t kRtcUtcMarker = 0xD7u;
}  // namespace

bool SensorDriver::readRtcUtc(telemetry::DateTime& outUtc) const {
    if constexpr (!board::kHasRtc) return false;
    BusGuard guard(bus_, BusMode::kI2cRtc, true);
    if (!guard.acquired()) return false;

    Wire.beginTransmission(board::kI2cAddrRtc);
    Wire.write(static_cast<uint8_t>(0x00u));
    if (Wire.endTransmission(false) != 0) return false;

    uint8_t regs[16]{};
    if (Wire.requestFrom(board::kI2cAddrRtc, static_cast<uint8_t>(sizeof(regs))) != sizeof(regs)) {
        return false;
    }
    for (uint8_t& b : regs) b = Wire.read();

    // Check VLF (bit 1 of flag register 0x0E) and UTC marker in RAM register 0x07.
    if ((regs[0x0Eu] & 0x02u) != 0u || regs[0x07u] != kRtcUtcMarker) return false;

    outUtc.second = bcdToDec(regs[0] & 0x7Fu);
    outUtc.minute = bcdToDec(regs[1] & 0x7Fu);
    outUtc.hour = bcdToDec(regs[2] & 0x3Fu);
    outUtc.day = bcdToDec(regs[4] & 0x3Fu);
    outUtc.month = bcdToDec(regs[5] & 0x1Fu);
    outUtc.year = static_cast<uint16_t>(2000u + bcdToDec(regs[6]));
    return outUtc.valid();
}

bool SensorDriver::writeRtcUtc(const telemetry::DateTime& utc) {
    if constexpr (!board::kHasRtc) return false;
    if (!utc.valid() || utc.year < 2000u || utc.year > 2099u) return false;
    BusGuard guard(bus_, BusMode::kI2cRtc, true);
    if (!guard.acquired()) return false;

    Wire.beginTransmission(board::kI2cAddrRtc);
    Wire.write(static_cast<uint8_t>(0x00u));
    Wire.write(decToBcd(utc.second));
    Wire.write(decToBcd(utc.minute));
    Wire.write(decToBcd(utc.hour));
    Wire.write(static_cast<uint8_t>(0x01u));  // weekday bitmask
    Wire.write(decToBcd(utc.day));
    Wire.write(decToBcd(utc.month));
    Wire.write(decToBcd(static_cast<uint8_t>(utc.year - 2000u)));
    Wire.write(kRtcUtcMarker);  // Mark UTC storage convention
    if (Wire.endTransmission() != 0) return false;

    // Clear VLF flag in register 0x0E
    Wire.beginTransmission(board::kI2cAddrRtc);
    Wire.write(static_cast<uint8_t>(0x0Eu));
    Wire.write(static_cast<uint8_t>(0x00u));
    return Wire.endTransmission() == 0;
}

bool SensorDriver::readIndoor(float& tempC, float& humiPct) const {
    if constexpr (!board::kHasSht30) return false;
    BusGuard guard(bus_, BusMode::kI2cSht, true);
    if (!guard.acquired()) return false;

    const uint8_t addrs[2] = {board::kI2cAddrSht30, board::kI2cAddrSht30Alt};
    for (uint8_t addr : addrs) {
        Wire.beginTransmission(addr);
        Wire.write(static_cast<uint8_t>(0x24u));  // Single shot high repeatability, no clock stretching
        Wire.write(static_cast<uint8_t>(0x00u));
        if (Wire.endTransmission() != 0) continue;

        platform::delayMs(16u);
        uint8_t frame[6]{};
        if (Wire.requestFrom(addr, static_cast<uint8_t>(6u)) != 6u) continue;
        for (uint8_t& b : frame) b = Wire.read();

        const auto env = telemetry::decodeSht(frame);
        if (env.valid) {
            tempC = env.tempC;
            humiPct = env.humiPct;
            return true;
        }
    }
    return false;
}

bool SensorDriver::readBatteryVolts(float& volts) const {
    if constexpr (!board::kHasBatteryAdc) return false;
    BusGuard guard(bus_, BusMode::kAdcBattery, true);
    if (!guard.acquired()) return false;
    volts = platform::readBatteryVolts();
    return volts > 0.5f;
}

}  // namespace drivers
#endif

#include "sensor_driver.h"

#include "boards/board_select.h"
#include "platform/platform_hal.h"

#if INKSLIP_TARGET_EMBEDDED
#include <Arduino.h>
#include <Wire.h>

namespace drivers {

namespace {
// These helpers borrow the caller's single RTC BusGuard, including readback.
bool readRegisters(uint8_t (&regs)[16]) {
    Wire.beginTransmission(board::kI2cAddrRtc);
    Wire.write(static_cast<uint8_t>(0));
    if (Wire.endTransmission(false) != 0 ||
        Wire.requestFrom(board::kI2cAddrRtc, static_cast<uint8_t>(sizeof(regs))) != sizeof(regs)) {
        return false;
    }
    for (auto& b : regs) b = static_cast<uint8_t>(Wire.read());
    return true;
}

bool writeRegisters(uint8_t address, const uint8_t* bytes, size_t count) {
    Wire.beginTransmission(board::kI2cAddrRtc);
    Wire.write(address);
    for (size_t i = 0; i < count; ++i) Wire.write(bytes[i]);
    return Wire.endTransmission() == 0;
}

telemetry::RtcSample readMarkedUtc() {
    uint8_t regs[16];
    if (!readRegisters(regs)) return {{}, telemetry::RtcStatus::Io};
    // Never apply the legacy unmarked-clock timezone conversion on this board.
    if (regs[7] != telemetry::kUtcMarker) return {{}, telemetry::RtcStatus::Invalid};
    return telemetry::decodeRtc(regs, 0);
}
}  // namespace

bool SensorDriver::readRtcUtc(telemetry::DateTime& outUtc) const {
    if constexpr (!board::kHasRtc) return false;
    BusGuard guard(bus_, BusMode::kI2cRtc, true);
    if (!guard.acquired()) return false;
    const auto sample = readMarkedUtc();
    if (sample.status != telemetry::RtcStatus::Ok) return false;
    outUtc = sample.time;
    return true;
}

bool SensorDriver::writeRtcUtc(const telemetry::DateTime& utc) {
    if constexpr (!board::kHasRtc) return false;
    if (!utc.valid()) return false;
    BusGuard guard(bus_, BusMode::kI2cRtc, true);
    if (!guard.acquired()) return false;

    uint8_t regs[16];
    if (!readRegisters(regs)) return false;
    const bool lostPower = (regs[14] & 0x02u) != 0;
    const uint8_t zero = 0;
    // Invalidate the marker first so a short write cannot publish a mixed date.
    if (!writeRegisters(7, &zero, 1)) return false;
    if (lostPower) {
        // 08..0D: disable alarms, reset timer and extension (TEST/TE off).
        const uint8_t defaults[] = {0x80, 0x80, 0x80, 0, 0, 0};
        if (!writeRegisters(8, defaults, sizeof(defaults))) return false;
    }
    if (lostPower || (regs[15] & 1u)) {
        // Default temperature compensation, interrupts disabled, RESET released.
        const uint8_t control = 0x40;
        if (!writeRegisters(15, &control, 1)) return false;
    }
    uint8_t calendar[8];
    telemetry::encodeRtc(utc, calendar);
    if (!writeRegisters(0, calendar, 7)) return false;
    if (lostPower && !writeRegisters(14, &zero, 1)) return false;
    if (!writeRegisters(7, &calendar[7], 1)) return false;
    return telemetry::matchesWrite(utc, readMarkedUtc());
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

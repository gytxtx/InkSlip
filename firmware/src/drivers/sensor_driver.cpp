#include "sensor_driver.h"

#include "board_config.h"
#include "platform/platform_hal.h"

#if INKSLIP_TARGET_EMBEDDED
#include <Arduino.h>
#include <Wire.h>
#include "progmem.h"

namespace drivers {

SensorDriver::SensorDriver(BusManager& bus) : bus_(bus) {}

namespace {
using telemetry::RtcSample;
using telemetry::RtcStatus;

template <size_t N>
bool receive(uint8_t address, uint8_t (&bytes)[N]) {
    if (Wire.requestFrom(address, static_cast<uint8_t>(N)) != N) return false;
    for (auto& b : bytes) b = Wire.read();
    return true;
}

template <size_t N>
bool readRegisters(uint8_t (&frame)[N], uint8_t start = 0) {
    Wire.beginTransmission(board::kI2cAddrRtc);
    Wire.write(start);
    // RX-8025T 8.6.6: repeated START keeps the selected register pointer.
    return Wire.endTransmission(false) == 0 && receive(board::kI2cAddrRtc, frame);
}

bool writeRegisters(uint8_t start, const uint8_t* data, size_t size) {
    Wire.beginTransmission(board::kI2cAddrRtc);
    Wire.write(start);
    Wire.write(data, size);
    return Wire.endTransmission(true) == 0;
}

bool programRtc(const telemetry::DateTime& utc) {
    uint8_t frame[16]{};
    if (!readRegisters(frame)) return false;
    // Reject floating buses and incompatible register maps before programming.
    if ((frame[14] & 0xC4) || (frame[15] & 0x06)) return false;
    // Confirm the T-series low-nibble addressing before writing any data.
    // SA/NB variants use the high nibble and require a different protocol.
    uint8_t check[2]{};
    if (!readRegisters(check, 6) || check[0] != frame[6] || check[1] != frame[7]) return false;
    uint8_t data[8];
    telemetry::encodeRtc(utc, data);
    if (!writeRegisters(0, data, sizeof(data))) return false;
    if (frame[14] & 0x02) {
        // VLF: alarm/timer data is undefined. Disable both, restart, and clear
        // the loss flag only after writing the calendar and control registers.
        const uint8_t init[] = {0x80, 0x80, 0x80, 0, 0, 0};
        const uint8_t control = 0x40;
        const uint8_t flags = 0;
        if (!writeRegisters(8, init, sizeof(init)) ||
            !writeRegisters(15, &control, 1) || !writeRegisters(14, &flags, 1)) return false;
    } else if (frame[15] & 1) {
        const uint8_t control = frame[15] & 0xF8;
        if (!writeRegisters(15, &control, 1)) return false;
    }
    platform::delayMs(1);
    return readRegisters(frame) && frame[7] == data[7] &&
           telemetry::matchesWrite(utc, telemetry::decodeRtc(frame, 0));
}
}  // namespace

bool SensorDriver::tryReadBattery(float& volts, int16_t calMv) {
    if constexpr (!board::kHasBatteryAdc) {
        (void)volts;
        (void)calMv;
        return false;
    } else {
        if (!bus_.trySensor(BusMode::kAdcBattery)) return false;
        float raw = 0.0f;
        const bool ok = platform::readBatteryAdcVolts(board::kPinBatteryAdc, board::kBatteryDividerScale, raw);
        bus_.release();
        if (!ok) return false;
        const float adjusted = raw <= 0.1f ? raw : raw + static_cast<float>(calMv) * 0.001f;
        volts = adjusted > 0.0f ? adjusted : 0.0f;
        return true;
    }
}

uint8_t SensorDriver::voltageToPercent(float volts) {
    // Monotonic piecewise-linear LiPo discharge curve (3.30V..4.20V) in millivolts (PROGMEM).
    static const uint16_t kMv[8] INKSLIP_PROGMEM = {3300, 3500, 3650, 3750, 3850, 3980, 4100, 4200};
    static const uint8_t kPcts[8] INKSLIP_PROGMEM = {0, 8, 22, 42, 62, 80, 94, 100};
    const int32_t mv = static_cast<int32_t>(volts * 1000.0f + 0.5f);
    if (mv <= 3300) return 0;
    if (mv >= 4200) return 100;
    for (uint8_t i = 0; i < 7; ++i) {
        const int32_t v1 = static_cast<int32_t>(INKSLIP_PGM_READ_U16(&kMv[i + 1]));
        if (mv <= v1) {
            const int32_t v0 = static_cast<int32_t>(INKSLIP_PGM_READ_U16(&kMv[i]));
            const int32_t p0 = static_cast<int32_t>(INKSLIP_PGM_READ_U8(&kPcts[i]));
            const int32_t p1 = static_cast<int32_t>(INKSLIP_PGM_READ_U8(&kPcts[i + 1]));
            const int32_t span = v1 - v0;
            return static_cast<uint8_t>(p0 + ((mv - v0) * (p1 - p0) + span / 2) / span);
        }
    }
    return 100;
}

RtcSample SensorDriver::readRtcReadOnly(uint8_t chipType) {
    if constexpr (!board::kHasRtc || board::kRtcKind != hal::RtcKind::kBl8025t ||
                  board::kPinI2cSda < 0 || board::kPinI2cScl < 0) {
        (void)chipType;
        return {};
    } else {
        RtcSample sample{};
        for (unsigned attempt = 0; attempt < 2; ++attempt) {
            if (!bus_.trySensor(BusMode::kI2cRtc)) return {};
            uint8_t frame[16]{};
            if (attempt == 0 && readRegisters(frame)) {
                sample = telemetry::decodeRtc(frame, 0);
            } else if (attempt != 0) {
                platform::i2cSetClock(10000u);
                if (!receive(board::kI2cAddrRtc, frame)) {
                    bus_.release();
                    return {};
                }
                // A7's unaddressed protocol. Respect the configured order, including
                // its flags. Never reinterpret a lost-power calendar as an alarm.
                const uint8_t first = chipType == 1 ? 8 : 0;
                sample = telemetry::decodeRtc(frame, first);
                if (!sample.time.valid()) {
                    const auto alternative = telemetry::decodeRtc(frame, 8 - first);
                    if (alternative.time.valid()) sample = alternative;
                }
            }
            bus_.release();
            if (sample.status != RtcStatus::Io && sample.status != RtcStatus::Invalid) break;
            if (!attempt) platform::delayMs(10);
        }
        return sample;
    }
}

bool SensorDriver::writeRtc(const telemetry::DateTime& utc) {
    if constexpr (!board::kHasRtc || board::kRtcKind != hal::RtcKind::kBl8025t ||
                  board::kPinI2cSda < 0 || board::kPinI2cScl < 0) {
        (void)utc;
        return false;
    } else {
        if (!utc.valid() || !bus_.trySensor(BusMode::kI2cRtc)) return false;
        const bool ok = programRtc(utc);
        bus_.release();
        return ok;
    }
}

telemetry::IndoorEnv SensorDriver::readSht30() {
    if constexpr (!board::kHasSht30 || board::kEnvSensorKind != hal::EnvSensorKind::kSht3x ||
                  board::kPinI2cSda < 0 || board::kPinI2cScl < 0) {
        return {};
    } else {
        // A7: power rail high, 2 ms, I2C, 0x44, high precision,
        // no clock stretching, 50 ms. Retry with a fresh power cycle and V14 command.
        constexpr uint8_t addresses[] = {board::kI2cAddrSht30, board::kI2cAddrSht30Alt};
        constexpr uint16_t commands[] = {0x2400, 0x2C10};
        for (uint16_t command : commands) {
            if (!bus_.trySensor(BusMode::kI2cSht)) continue;
            if (command == 0x2C10) platform::i2cSetClock(10000u);
            for (uint8_t address : addresses) {
                Wire.beginTransmission(address);
                Wire.write(static_cast<uint8_t>(command >> 8));
                Wire.write(static_cast<uint8_t>(command));
                if (Wire.endTransmission(true) != 0) continue;
                platform::delayMs(50);
                uint8_t data[6]{};
                const bool complete = receive(address, data);
                const auto env = complete ? telemetry::decodeSht(data) : telemetry::IndoorEnv{};
                if (env.valid) {
                    bus_.release();
                    Serial.printf_P(PSTR("[SHT] 0x%02X cmd=%04X %.1fC %.1f%%\n"),
                                    address, command, env.tempC, env.humiPct);
                    return env;
                }
                Serial.printf_P(PSTR("[SHT] 0x%02X %s\n"), address, complete ? "CRC" : "short read");
            }
            bus_.release();
            platform::delayMs(2);
        }
        Serial.println(F("[SHT] no valid sample"));
        return {};
    }
}

}  // namespace drivers
#endif  // INKSLIP_TARGET_EMBEDDED

#pragma once

#include "drivers/bus_manager.h"
#include "interfaces.h"
#include "telemetry.h"

namespace drivers {

// Hardware telemetry driver (BL8025T/RX8025T UTC RTC, SHT30 temp/humi, battery ADC).
// Every Soft-I2C and ADC access is protected by RAII BusGuard (ADR-0011).
class SensorDriver final : public core::ISensor {
public:
    explicit SensorDriver(BusManager& bus) : bus_(bus) {}

    bool readRtcUtc(telemetry::DateTime& outUtc) const;
    bool writeRtcUtc(const telemetry::DateTime& utc);

    bool readIndoor(float& tempC, float& humiPct) const override;
    bool readBatteryVolts(float& volts) const override;

private:
    BusManager& bus_;
};

}  // namespace drivers

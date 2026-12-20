#pragma once

#include <cstdint>
#include "bus_manager.h"

#include "telemetry.h"

namespace drivers {

class SensorDriver {
public:
    explicit SensorDriver(BusManager& bus);

    bool tryReadBattery(float& volts, int16_t calMv = 0);
    static uint8_t voltageToPercent(float volts);

    telemetry::RtcSample readRtcReadOnly(uint8_t chipType);
    bool writeRtc(const telemetry::DateTime& utc);
    telemetry::IndoorEnv readSht30();

private:
    BusManager& bus_;
};

}  // namespace drivers

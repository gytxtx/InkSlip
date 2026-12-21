#include "api_contract_generated.h"
#include "config_generated.h"
#include "emergency_font.h"

namespace {
// Kept zero-initialized so static Config lives in .bss (ADR-0011).
services::Config gConfig;
gfx::EmergencyFont gEmergencyFont;
}  // namespace

#if defined(FIRMWARE_TARGET_NATIVE)
#include <cstdio>

int main() {
    services::configInitDefaults(gConfig);
    std::printf(
        "InkSlip v2 M0 skeleton: config v%u (%zu fields), api v%u (%zu endpoints), "
        "EmergencyFont %u glyphs (%lu B)\n",
        static_cast<unsigned>(services::kConfigSchemaVersion),
        services::configFieldCount(),
        static_cast<unsigned>(api::kApiVersion),
        api::kApiEndpointCount,
        static_cast<unsigned>(gfx::EmergencyFont::glyphCount()),
        static_cast<unsigned long>(gfx::EmergencyFont::storageBytes()));
    uint8_t adv = 0;
    return gEmergencyFont.measureAdvance('A', adv) && adv > 0 ? 0 : 1;
}

#else
#include <Arduino.h>

void setup() {
    services::configInitDefaults(gConfig);
    uint8_t adv = 0;
    (void)gEmergencyFont.measureAdvance('A', adv);
    (void)api::kApiVersion;
}

void loop() {
    delay(1000);
}
#endif

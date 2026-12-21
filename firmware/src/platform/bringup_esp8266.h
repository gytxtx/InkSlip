#pragma once

// Opt-in, one pass on a freshly provisioned bench unit only. No AP or association.
#include <ESP8266WiFi.h>
#include "app_runtime.h"
#include "reader_screen.h"

namespace platform {
inline void runBringupStep(runtime::AppRuntime& rt, uint32_t nowMs) {
    static uint8_t step = 0;
    static uint32_t last = 0;
    if (step >= 8u || nowMs - last < 4500u) return;
    last = nowMs;
    Serial.printf_P(PSTR("probe step=%u\n"), step);
    switch (step++) {
        case 0:
            rt.commands().push(core::Command::openBook("/books/welcome.txt"));
            rt.processCommands();
            break;
        case 1: case 2: case 3:
            if (rt.currentPhase() != core::RuntimePhase::kReading) {
                step = 8;
                return;
            }
            rt.dispatchEvent(core::Event::makeAction(core::Action::kPageNext, nowMs));
            break;
        case 4:
            rt.dispatchEvent(core::Event::makeAction(core::Action::kHome, nowMs));
            break;
        case 5:
            WiFi.forceSleepWake();
            delay(2);
            Serial.printf_P(PSTR("station=%u\n"), WiFi.mode(WIFI_STA));
            break;
        case 6:
            Serial.printf_P(PSTR("wifi mode=%u heap=%u block=%u frag=%u stack=%u\n"),
                            WiFi.getMode(), ESP.getFreeHeap(), ESP.getMaxFreeBlockSize(),
                            ESP.getHeapFragmentation(), ESP.getFreeContStack());
            stopNetwork();
            break;
        case 7:
            rt.prepareForSleep(core::SleepReason::kManual);
            break;
    }
}
}  // namespace platform

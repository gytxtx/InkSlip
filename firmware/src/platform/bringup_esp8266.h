#pragma once

// Opt-in bench diagnostic probe (not compiled in Release). Tests read-only SD,
// Reader open/save stack headroom, and isolated Wi-Fi STA/AP stack/heap on ESP8266.
#include <Arduino.h>
#include <ESP8266WiFi.h>
#include "app_runtime.h"
#include "drivers/vfs_sd.h"
#include "fhs_paths.h"
#include "mount_table.h"
#include "platform_hal.h"
#include "reader_screen.h"

namespace platform {

inline void runBringupStep(runtime::AppRuntime& rt, vfs::MountTable& vfs,
                           const drivers::VfsSd& sd, uint32_t nowMs) {
    static uint8_t step = 0;
    static uint32_t last = 0;
    if (step >= 7u || nowMs - last < 3500u) return;
    last = nowMs;
    Serial.printf_P(PSTR("probe step=%u\n"), step);
    switch (step++) {
        case 0:
            ESP.resetFreeContStack();
            rt.commands().push(core::Command::openBook("/books/welcome.txt"));
            rt.processCommands();
            break;
        case 1:
        case 2:
            if (rt.currentPhase() != core::RuntimePhase::kReading) {
                step = 7;
                return;
            }
            rt.dispatchEvent(core::Event::makeAction(core::Action::kPageNext, nowMs));
            break;
        case 3:
            ESP.resetFreeContStack();
            rt.dispatchEvent(core::Event::makeAction(core::Action::kHome, nowMs));
            Serial.printf_P(PSTR("probe homeSaveStack=%u\n"), ESP.getFreeContStack());
            break;
        case 4: {
            ESP.resetFreeContStack();
            WiFi.forceSleepWake();
            delay(2);
            const bool staOk = WiFi.mode(WIFI_STA);
            delay(50);
            Serial.printf_P(PSTR("probe wifiSta ok=%u heap=%u block=%u frag=%u stack=%u\n"),
                            unsigned(staOk), ESP.getFreeHeap(), ESP.getMaxFreeBlockSize(),
                            ESP.getHeapFragmentation(), ESP.getFreeContStack());
            break;
        }
        case 5: {
            ESP.resetFreeContStack();
            const bool apOk = WiFi.mode(WIFI_AP) && WiFi.softAP("InkSlipDiag", "87654321", 1, true);
            delay(100);
            Serial.printf_P(PSTR("probe wifiAp ok=%u heap=%u block=%u frag=%u stack=%u\n"),
                            unsigned(apOk), ESP.getFreeHeap(), ESP.getMaxFreeBlockSize(),
                            ESP.getHeapFragmentation(), ESP.getFreeContStack());
            stopNetwork();
            break;
        }
        case 6:
            Serial.printf_P(PSTR("probe done sd=%u sdHz=%u sdMaxUs=%u heap=%u block=%u stack=%u\n"),
                            unsigned(sd.isMounted()), unsigned(sd.mountHz()), unsigned(sd.maxReadUs()),
                            ESP.getFreeHeap(), ESP.getMaxFreeBlockSize(), ESP.getFreeContStack());
            (void)vfs;
            break;
    }
}

}  // namespace platform

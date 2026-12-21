#pragma once

#include <Arduino.h>
#if defined(FIRMWARE_TARGET_ESP8266)
#include <user_interface.h>
#endif
#include "platform_hal.h"
#include "app_runtime.h"
#include "drivers/vfs_sd.h"
#include "panels/panel_il3820.h"

namespace platform {
class RuntimeTelemetry final : public core::IResourceTelemetry {
public:
    core::RuntimeMemoryTelemetry sample(core::RuntimePhase phase) const override {
        const uint32_t freeHeap = platform::freeHeapBytes();
        if (minFreeHeap_ == 0u || freeHeap < minFreeHeap_) {
            minFreeHeap_ = freeHeap;
        }
        core::RuntimeMemoryTelemetry t{};
        t.phase = phase;
        t.heapValid = true;
        t.stackValid = true;
        t.freeHeapBytes = freeHeap;
        t.largestFreeBlockBytes = platform::maxFreeBlockBytes();
        t.minFreeHeapBytes = minFreeHeap_;
        t.stackHeadroomBytes = platform::freeStackBytes();
        return t;
    }

    void report(runtime::AppRuntime& rt, const panels::PanelIl3820& panel,
                const drivers::VfsSd& sd, uint32_t loopStart, bool force = false) {
#if defined(FIRMWARE_TARGET_ESP8266)
        const uint32_t now = millisNow();
        const uint32_t elapsed = now - loopStart;
        if (elapsed > maxLoopMs_) maxLoopMs_ = elapsed;
        const auto d = rt.diagnosticsSnapshot();
        const auto& m = d.memory;
        if (panel.refreshHeap() && panel.refreshHeap() < minFreeHeap_) minFreeHeap_ = panel.refreshHeap();
        if (!force && now - lastReport_ < 15000u) return;
        lastReport_ = now;
        Serial.printf_P(PSTR("ms=%u phase=%u cpu=%u heap=%u min=%u block=%u frag=%u stack=%u\n"),
                        now, unsigned(m.phase), unsigned(system_get_cpu_freq()), m.freeHeapBytes,
                        minFreeHeap_, m.largestFreeBlockBytes, ESP.getHeapFragmentation(),
                        m.stackHeadroomBytes);
        Serial.printf_P(PSTR("refreshHeap=%u\n"), panel.refreshHeap());
        Serial.printf_P(PSTR("arenaPeak=%u qPeak=%u overflow=%u loopMaxMs=%u taskMaxUs=%u sdReadMaxUs=%u\n"),
                        rt.arena().peakBytes(), rt.commands().peak(), d.commandQueueOverflows,
                        maxLoopMs_, rt.maxTaskUs(), sd.maxReadUs());
        Serial.printf_P(PSTR("full=%u partial=%u failed=%u flushMs=%u busyMs=%u timeouts=%u batMv=%d indoor=%u\n"),
                        d.fullRefreshes, d.partialRefreshes, d.panelFailures, panel.lastFlushMs(),
                        panel.busyMs(), panel.timeouts(),
                        rt.state().batteryValid ? int(rt.state().batteryVolts * 1000) : -1,
                        rt.state().indoorValid);
#endif
    }

private:
#if defined(FIRMWARE_TARGET_ESP8266)
    uint32_t lastReport_ = 0;
    uint32_t maxLoopMs_ = 0;
#endif
    mutable uint32_t minFreeHeap_ = 0u;
};

}  // namespace platform

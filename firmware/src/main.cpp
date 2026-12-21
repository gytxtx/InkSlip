#include "api_contract_generated.h"
#include "canvas.h"
#include "compositor.h"
#include "config_store.h"
#include "emergency_font.h"
#include "font_renderer.h"
#include "key_state_machine.h"
#include "keymap.h"
#include "lunar_calendar.h"
#include "memo_slip.h"
#include "mount_table.h"
#include "overlay_slot.h"
#include "power_policy.h"
#include "telemetry.h"
#include "weather_cache.h"
#include "widgets.h"

namespace {
// All large static structures stay zero-initialized in .bss (ADR-0011).
services::Config gConfig;
gfx::StaticFramebuffer<296, 128> gFramebuffer;
gfx::EmergencyFont gEmergencyFont;
vfs::MountTable gVfs;
compositor::Compositor gCompositor;
uikit::OverlaySlot gOverlaySlot;
input::KeyStateMachine gKeys;
}  // namespace

#if defined(FIRMWARE_TARGET_NATIVE)
#include <cstdio>

int main() {
    services::configInitDefaults(gConfig);
    gfx::Canvas canvas = gFramebuffer.makeCanvas();
    canvas.clear(true);
    gCompositor.setViewport(canvas.bounds());
    const input::Keymap map = input::Keymap::dualKeyBoard();
    (void)map;
    std::printf(
        "InkSlip v2 M1 kernel ready: %ux%u canvas (%zu B), config v%u (%zu fields), "
        "EmergencyFont %u glyphs (%lu B), OverlaySlot %zu B\n",
        static_cast<unsigned>(canvas.width()),
        static_cast<unsigned>(canvas.height()),
        canvas.bufferBytes(),
        static_cast<unsigned>(services::kConfigSchemaVersion),
        services::configFieldCount(),
        static_cast<unsigned>(gfx::EmergencyFont::glyphCount()),
        static_cast<unsigned long>(gfx::EmergencyFont::storageBytes()),
        uikit::OverlaySlot::kStorageBytes);
    return 0;
}

#else
#include <Arduino.h>

void setup() {
    services::configInitDefaults(gConfig);
    gfx::Canvas canvas = gFramebuffer.makeCanvas();
    canvas.clear(true);
    gCompositor.setViewport(canvas.bounds());
    (void)gVfs.isMounted("/");
    (void)gOverlaySlot.hasActive();
    (void)gKeys.isAnyKeyDown();
    (void)api::kApiVersion;
    uint8_t adv = 0;
    (void)gEmergencyFont.measureAdvance('A', adv);
}

void loop() {
    delay(1000);
}
#endif

#pragma once

#include <cstdint>
#include "command_queue.h"
#include "compositor.h"
#include "config_generated.h"
#include "events.h"
#include "layer.h"
#include "mount_table.h"
#include "overlay_slot.h"
#include "telemetry.h"
#include "types.h"
#include "weather_cache.h"
#include "work_arena.h"

namespace runtime {

// Read-only runtime snapshot exposed to Screens (ADR-0004).
// All fields zero-initialized so static AppRuntime stays in .bss (ADR-0011).
struct AppState {
    core::BoardCaps boardCaps = core::kCapNone;
    uint32_t nowMs = 0;
    uint32_t utcSeconds = 0;
    bool timeValid = false;
    bool rtcBacked = false;
    uint8_t batteryPct = 0;
    float batteryVolts = 0.0f;
    bool batteryValid = false;
    float indoorTempC = 0.0f;
    float indoorHumiPct = 0.0f;
    bool indoorValid = false;
    bool sdMounted = false;
    bool transferActive = false;
    char pendingBookPath[128]{};
    services::WeatherSnapshot weather{};
};

class AppRegistry;

struct ScreenContext {
    const AppState& state;
    services::Config& config;
    core::CommandQueue<8>& commands;
    compositor::Compositor& compositor;
    uikit::OverlaySlot& overlaySlot;
    vfs::MountTable& vfs;
    WorkArena& arena;
    const AppRegistry& registry;
};

// Base interface for all top-level and pushed Screens (GLOSSARY: Screen).
class IScreen : public compositor::ILayer {
public:
    ~IScreen() override = default;

    virtual core::AppId appId() const = 0;
    virtual core::SleepPolicy sleepPolicy() const = 0;
    virtual bool wantsSystemBar() const { return true; }
    virtual bool wantsPortrait() const { return false; }
    virtual const char* barTitle() const { return "InkSlip"; }

    virtual void onEnter(ScreenContext& /*ctx*/) {}
    virtual void onExit(ScreenContext& /*ctx*/) {}
    virtual void onEvent(const core::Event& ev, ScreenContext& ctx) = 0;

    core::Rect bounds(core::Rect viewport) const override { return viewport; }
};

}  // namespace runtime

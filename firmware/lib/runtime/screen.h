#pragma once

#include <cstdint>
#include <cstdio>
#include "auto_turn.h"
#include "command_queue.h"
#include "compositor.h"
#include "config_generated.h"
#include "cooperative_task.h"
#include "events.h"
#include "layer.h"
#include "mount_table.h"
#include "overlay_slot.h"
#include "reading_run.h"
#include "telemetry.h"
#include "types.h"
#include "weather_cache.h"
#include "weather_provider.h"
#include "work_arena.h"
#include "diagnostics.h"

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
    uint8_t indoorConsecutiveFailures = 0u;
    services::IndoorRangeTracker indoorRange{};
    uint16_t indoorSampleGen = 0u;
    uint16_t weatherGen = 0u;
    bool sdMounted = false;
    bool transferActive = false;
    uint16_t autoTurnSeconds = 0u;
    bool autoTurnActive = false;
    uint32_t readingRunSeconds = 0u;
    uint32_t readingRunPages = 0u;
    char pendingBookPath[128]{};
    services::WeatherSnapshot weather{};
    services::WeatherSyncStatus weatherSync{};
    BoardInfo boardInfo{};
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
    core::TaskRunner& tasks;
    services::ReadingRun& readingRun;
    services::AutoTurnController& autoTurn;
    uint32_t screenGeneration;
    core::ISdStorage* sdStorage;
    void (*sampleDiagnosticsFn)(void*, services::DiagnosticsSnapshot&) = nullptr;
    void* diagOwner = nullptr;

    bool updateDiagnostics(services::DiagnosticsSnapshot& out) const {
        if (!sampleDiagnosticsFn) return false;
        sampleDiagnosticsFn(diagOwner, out);
        return true;
    }
};

// Base interface for all top-level and pushed Screens (GLOSSARY: Screen, ADR-0014).
class IScreen : public compositor::ILayer {
public:
    ~IScreen() override = default;

    virtual core::AppId appId() const = 0;
    virtual core::SleepPolicy sleepPolicy() const = 0;
    virtual bool wantsSystemBar() const { return true; }
    virtual bool wantsSystemBarClock() const { return true; }
    virtual bool wantsPortrait() const { return false; }
    virtual const char* barTitle() const { return "InkSlip"; }
    // Writes the SystemBar title into a caller-owned stack buffer (default: barTitle()).
    // Screens with dynamic subtitles (e.g. city name) override this to avoid extra .bss buffers.
    virtual void formatBarTitle(char* out, size_t cap) const {
        if (out && cap > 0u) std::snprintf(out, cap, "%s", barTitle());
    }

    // Lifecycle hooks (ADR-0014):
    // - onEnter: pushed onto stack (initial activation).
    // - onSuspend: another Screen pushed above, or entering TransferMode / Sleep.
    //              Must release WorkArena handle; preserves screen-local state.
    // - onResume: top Screen above popped or returning from suspension.
    //             Re-acquires WorkArena and rebuilds disposable caches on demand.
    // - onExit: permanently popped/replaced from stack. Releases WorkArena and clears state.
    // - persistBeforeModeChange: called before navigation, TransferMode or sleep. A failure vetoes the transition.
    //                            Return false to abort transition and preserve recoverable state.
    virtual void onEnter(ScreenContext& /*ctx*/) {}
    virtual void onSuspend(ScreenContext& /*ctx*/) {}
    virtual void onResume(ScreenContext& /*ctx*/) {}
    virtual void onExit(ScreenContext& /*ctx*/) {}
    virtual bool persistBeforeModeChange(ScreenContext& /*ctx*/) { return true; }
    virtual void onEvent(const core::Event& ev, ScreenContext& ctx) = 0;

    core::Rect bounds(core::Rect viewport) const override { return viewport; }
};

}  // namespace runtime

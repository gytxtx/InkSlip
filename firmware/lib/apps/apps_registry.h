#pragma once

#include "app_runtime.h"
#include "canvas.h"
#include "font_renderer.h"

namespace apps {

// Register all 7 built-in AppModules (launcher, reader, files, clock, weather, transfer, settings).
// Hardware Info and Software Info live inside SettingsScreen (System group), not as AppModules.
void registerAllApps(runtime::AppRuntime& rt);

// Render the configured StandbyScreen (ProgressCard / FreezePage / MemoSlip / Wallpaper) before deep sleep.
void renderStandbyScreen(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                         const services::Config& cfg, const runtime::AppState& state,
                         vfs::MountTable& vfs, core::SleepReason reason);

}  // namespace apps

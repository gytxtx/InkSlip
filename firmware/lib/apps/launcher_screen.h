#pragma once

#include "app_registry.h"
#include "screen.h"
#include "widgets.h"

namespace apps {

class LauncherScreen final : public runtime::IScreen {
public:
    LauncherScreen();
    core::AppId appId() const override { return core::AppId::kLauncher; }
    core::SleepPolicy sleepPolicy() const override { return core::SleepPolicy::kMenu; }
    const char* barTitle() const override { return "InkSlip"; }

    void onEnter(runtime::ScreenContext& ctx) override;
    void onResume(runtime::ScreenContext& ctx) override;
    void onEvent(const core::Event& ev, runtime::ScreenContext& ctx) override;
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage) override;

private:
    void syncGrid(core::Rect viewport);
    void refreshLabels();

    const services::Config* cfg_ = nullptr;
    const runtime::AppModuleDescriptor* mods_[runtime::AppRegistry::kMaxModules]{};
    char tileLabels_[runtime::AppRegistry::kMaxModules][20]{};
    uikit::TileItem tiles_[runtime::AppRegistry::kMaxModules]{};
    uint16_t count_ = 0;
    uikit::TileGrid grid_{};
    core::Rect lastViewport_{};
};

}  // namespace apps

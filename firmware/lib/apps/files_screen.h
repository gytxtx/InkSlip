#pragma once

#include "screen.h"
#include "widgets.h"

namespace apps {

class FilesScreen final : public runtime::IScreen {
public:
    core::AppId appId() const override { return core::AppId::kFiles; }
    core::SleepPolicy sleepPolicy() const override { return core::SleepPolicy::kFiles; }
    const char* barTitle() const override { return "Files"; }

    void onEnter(runtime::ScreenContext& ctx) override;
    void onExit(runtime::ScreenContext& ctx) override;
    void onEvent(const core::Event& ev, runtime::ScreenContext& ctx) override;
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage) override;

private:
    static constexpr uint16_t kDlgActions = 201u;
    static constexpr uint16_t kDlgDeleteConfirm = 202u;

    void reloadDir(runtime::ScreenContext& ctx, const char* dir);
    void syncList(core::Rect viewport);
    bool buildSelectedPath(char* out, size_t cap) const;

    runtime::FilesWorkspace* ws_ = nullptr;
    uikit::ListView list_{};
    core::Rect lastViewport_{};
};

}  // namespace apps

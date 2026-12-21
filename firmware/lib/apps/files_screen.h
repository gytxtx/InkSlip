#pragma once

#include "screen.h"
#include "widgets.h"

namespace apps {

class FilesScreen final : public runtime::IScreen {
public:
    FilesScreen();
    core::AppId appId() const override { return core::AppId::kFiles; }
    core::SleepPolicy sleepPolicy() const override { return core::SleepPolicy::kFiles; }
    const char* barTitle() const override;

    void onEnter(runtime::ScreenContext& ctx) override;
    void onSuspend(runtime::ScreenContext& ctx) override;
    void onResume(runtime::ScreenContext& ctx) override;
    void onExit(runtime::ScreenContext& ctx) override;
    void onEvent(const core::Event& ev, runtime::ScreenContext& ctx) override;
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage) override;

private:
    static constexpr uint16_t kDlgActions = 201u;
    static constexpr uint16_t kDlgDeleteConfirm = 202u;

    runtime::FilesWorkspace* workspace() const;
    void mountAndReload(runtime::ScreenContext& ctx, const char* dir, uint16_t restoreSelection);
    void releaseWorkspace(runtime::ScreenContext& ctx);
    void reloadDir(runtime::ScreenContext& ctx, const char* dir);
    void syncList(core::Rect viewport);
    bool buildSelectedPath(char* out, size_t cap) const;
    void openFileActionSheet(runtime::ScreenContext& ctx);

    const services::Config* cfg_ = nullptr;
    runtime::WorkArena* arenaRef_ = nullptr;
    runtime::ArenaHandle<runtime::FilesWorkspace> wsHandle_{};
    char savedDir_[128]{};
    uint16_t savedSelected_ = 0u;
    uikit::ListView list_{};
    core::Rect lastViewport_{};
};

}  // namespace apps

#pragma once

#include "screen.h"
#include "widgets.h"

namespace apps {

class ClockScreen final : public runtime::IScreen {
public:
    core::AppId appId() const override { return core::AppId::kClock; }
    core::SleepPolicy sleepPolicy() const override { return core::SleepPolicy::kDesk; }
    const char* barTitle() const override { return "Clock"; }

    void onEvent(const core::Event& ev, runtime::ScreenContext& ctx) override;
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage) override;

private:
    const runtime::AppState* state_ = nullptr;
    const services::Config* config_ = nullptr;
    uint32_t lastMinute_ = 0xFFFFFFFFu;
};

class WeatherScreen final : public runtime::IScreen {
public:
    core::AppId appId() const override { return core::AppId::kWeather; }
    core::SleepPolicy sleepPolicy() const override { return core::SleepPolicy::kDesk; }
    const char* barTitle() const override { return "Weather"; }

    void onEnter(runtime::ScreenContext& ctx) override;
    void onEvent(const core::Event& ev, runtime::ScreenContext& ctx) override;
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage) override;

private:
    const runtime::AppState* state_ = nullptr;
};

class TransferScreen final : public runtime::IScreen {
public:
    core::AppId appId() const override { return core::AppId::kTransfer; }
    core::SleepPolicy sleepPolicy() const override { return core::SleepPolicy::kTransfer; }
    const char* barTitle() const override { return "Transfer"; }

    void onEnter(runtime::ScreenContext& ctx) override;
    void onSuspend(runtime::ScreenContext& ctx) override;
    void onResume(runtime::ScreenContext& ctx) override;
    void onExit(runtime::ScreenContext& ctx) override;
    void onEvent(const core::Event& ev, runtime::ScreenContext& ctx) override;
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage) override;

private:
    runtime::TransferWorkspace* workspace() const;

    runtime::WorkArena* arenaRef_ = nullptr;
    runtime::ArenaHandle<runtime::TransferWorkspace> wsHandle_{};
    bool showWifiQr_ = false;
};

class SettingsScreen final : public runtime::IScreen {
public:
    core::AppId appId() const override { return core::AppId::kSettings; }
    core::SleepPolicy sleepPolicy() const override { return core::SleepPolicy::kMenu; }
    const char* barTitle() const override { return "Settings"; }

    void onEnter(runtime::ScreenContext& ctx) override;
    void onResume(runtime::ScreenContext& ctx) override;
    void onEvent(const core::Event& ev, runtime::ScreenContext& ctx) override;
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage) override;

private:
    static constexpr uint16_t kItemCount = 9u;
    static constexpr uint16_t kDlgFontSize = 401u;
    static constexpr uint16_t kDlgStandby = 402u;
    static constexpr uint16_t kDlgAutoSleep = 403u;
    static constexpr uint16_t kDlgReset = 404u;
    static constexpr uint16_t kDlgStorageClear = 405u;

    void syncList(core::Rect viewport);

    const services::Config* cfg_ = nullptr;
    uikit::ListView list_{};
    core::Rect lastViewport_{};
};

}  // namespace apps

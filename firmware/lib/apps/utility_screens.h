#pragma once

#include "screen.h"
#include "widgets.h"

namespace apps {

// Height of the bottom indoor strip on WeatherScreen: 0 when the board lacks a
// temperature/humidity sensor, so render() and onEvent() dirty rects stay in sync.
int16_t weatherIndoorStripHeight(const runtime::AppState& state, core::Rect viewport);

class ClockScreen final : public runtime::IScreen {
public:
    core::AppId appId() const override { return core::AppId::kClock; }
    core::SleepPolicy sleepPolicy() const override { return core::SleepPolicy::kDesk; }
    bool wantsSystemBarClock() const override { return false; }
    const char* barTitle() const override;

    void onEnter(runtime::ScreenContext& ctx) override;
    void onResume(runtime::ScreenContext& ctx) override { onEnter(ctx); }
    void onEvent(const core::Event& ev, runtime::ScreenContext& ctx) override;
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage) override;

private:
    void refreshHeaderTitle();

    const runtime::AppState* state_ = nullptr;
    const services::Config* config_ = nullptr;
    uint32_t lastMinute_ = 0;
    uint32_t lastCleanMinute_ = 0;
    uint16_t lastIndoorGen_ = 0;
    uint16_t lastWeatherGen_ = 0;
    bool validTime_ = false;
    char headerTitle_[48]{};
};

class WeatherScreen final : public runtime::IScreen {
public:
    core::AppId appId() const override { return core::AppId::kWeather; }
    core::SleepPolicy sleepPolicy() const override { return core::SleepPolicy::kDesk; }
    const char* barTitle() const override;
    void formatBarTitle(char* out, size_t cap) const override;

    void onEnter(runtime::ScreenContext& ctx) override;
    void onResume(runtime::ScreenContext& ctx) override { onEnter(ctx); }
    void onEvent(const core::Event& ev, runtime::ScreenContext& ctx) override;
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage) override;

private:
    const runtime::AppState* state_ = nullptr;
    const services::Config* config_ = nullptr;
    uint16_t lastIndoorGen_ = 0;
    uint16_t lastWeatherGen_ = 0;
    uint8_t lastSyncState_ = 0;
    bool lastStale_ = false;
};

class TransferScreen final : public runtime::IScreen {
public:
    core::AppId appId() const override { return core::AppId::kTransfer; }
    core::SleepPolicy sleepPolicy() const override { return core::SleepPolicy::kTransfer; }
    const char* barTitle() const override;

    void onEnter(runtime::ScreenContext& ctx) override;
    void onSuspend(runtime::ScreenContext& ctx) override;
    void onResume(runtime::ScreenContext& ctx) override;
    void onExit(runtime::ScreenContext& ctx) override;
    void onEvent(const core::Event& ev, runtime::ScreenContext& ctx) override;
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage) override;

private:
    runtime::TransferWorkspace* workspace() const;

    const services::Config* config_ = nullptr;
    runtime::WorkArena* arenaRef_ = nullptr;
    runtime::ArenaHandle<runtime::TransferWorkspace> wsHandle_{};
    bool showWifiQr_ = false;
};

class SettingsScreen final : public runtime::IScreen {
public:
    enum class SettingId : uint8_t {
        kFontSize = 0,
        kExternalFont,
        kUiFont,
        kLayout,
        kOrientation,
        kKinsoku,
        kWordWrap,
        kSystemBar,
        kAutoTurn,
        kTurnCustom,
        kFullCleanEvery,
        kInvertDisplay,
        kBatteryDisplay,
        kBarClock,
        kBarStorage,
        kBarNetwork,
        kBarBattery,
        kManualClean,
        kStorageClear,
        kRegion,
        kTimeZone,
        kClockFormat,
        kClockMinimal,
        kClockClean,
        kAutoSync,
        kWeatherSync,
        kWeatherInterval,
        kWeatherStatus,
        kManualTime,
        kStandbyMode,
        kAutoSleep,
        kLowPowerIdle,
        kSleepNow,
        kLanguage,
        kStartupScreen,
        kFileManagerMode,
        kShowSystemFiles,
        kQuickHold,
        kRightKeyPin,
        kRtcChip,
        kSdEnabled,
        kSdMaxFreq,
        kBatteryCal,
        kClearCache,
        kHardwareInfo,
        kSoftwareInfo,
        kResetDefaults,
    };

    core::AppId appId() const override { return core::AppId::kSettings; }
    core::SleepPolicy sleepPolicy() const override { return core::SleepPolicy::kMenu; }
    const char* barTitle() const override;

    void onEnter(runtime::ScreenContext& ctx) override;
    void onResume(runtime::ScreenContext& ctx) override;
    void onEvent(const core::Event& ev, runtime::ScreenContext& ctx) override;
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage) override;

private:
    static constexpr uint8_t kGroupCount = 5u;
    static constexpr uint16_t kDlgLanguage = 400u;
    static constexpr uint16_t kDlgFontSize = 401u;
    static constexpr uint16_t kDlgStandby = 402u;
    static constexpr uint16_t kDlgAutoSleep = 403u;
    static constexpr uint16_t kDlgReset = 404u;
    static constexpr uint16_t kDlgStorageClear = 405u;
    static constexpr uint16_t kDlgAutoTurn = 406u;
    static constexpr uint16_t kDlgExternalFont = 408u;
    static constexpr uint16_t kDlgFullCleanEvery = 409u;
    static constexpr uint16_t kDlgTimeZone = 410u;
    static constexpr uint16_t kDlgQuickHold = 411u;
    static constexpr uint16_t kDlgRightKeyPin = 412u;
    static constexpr uint16_t kDlgBatteryCal = 413u;

    static constexpr uint16_t kDlgBatteryDisplay = 414u;

    static constexpr uint16_t kDlgClockClean = 415u;
    static constexpr uint16_t kDlgTurnCustom = 416u;
    static constexpr uint16_t kDlgYear = 417u;
    static constexpr uint16_t kDlgMonth = 418u;
    static constexpr uint16_t kDlgDay = 419u;
    static constexpr uint16_t kDlgHour = 420u;
    static constexpr uint16_t kDlgMinute = 421u;
    static constexpr uint16_t kDlgUiFont = 422u;
    static constexpr uint16_t kDlgSdMaxFreq = 423u;
    static constexpr uint16_t kDlgFileManagerMode = 424u;
    static constexpr uint16_t kDlgLayout = 425u;
    static constexpr uint16_t kDlgOrientation = 426u;
    static constexpr uint16_t kDlgStartupScreen = 427u;
    static constexpr uint16_t kDlgWeatherInterval = 440u;
    static constexpr uint16_t kDlgRegion = 428u;
    static constexpr uint16_t kDlgRtcChip = 429u;
    static constexpr uint16_t kDlgClockFormat = 430u;
    telemetry::DateTime editUtc_{};

    uint16_t activeItemCount() const;
    SettingId settingAt(uint16_t index) const;
    void syncList(core::Rect viewport);
    void enterInfoPage(uint8_t page, runtime::ScreenContext& ctx);
    void refreshInfoStats(runtime::ScreenContext& ctx);
    uikit::ListItemView infoItem(uint16_t index, char* valBuf, size_t valCap,
                                 char* auxBuf, size_t auxCap) const;

    const services::Config* cfg_ = nullptr;
    const services::AutoTurnController* autoTurn_ = nullptr;
    const runtime::AppState* state_ = nullptr;
    core::ISdStorage* sdStorage_ = nullptr;
    int8_t activeGroup_ = -1;       // -1 = category root, 0..kGroupCount-1 = inside group
    uint8_t infoPage_ = 0u;         // 0 = settings list, 1 = Hardware Info, 2 = Software Info
    uint16_t savedGroupFocus_ = 0u;
    uint32_t lfsTotalKb_ = 0u;
    uint32_t lfsFreeKb_ = 0u;
    uint32_t sdTotalMb_ = 0u;
    uint32_t sdFreeMb_ = 0u;
    uint32_t freeHeapKb_ = 0u;
    uint32_t maxBlockKb_ = 0u;
    uint32_t minHeapKb_ = 0u;
    uint32_t stackKb_ = 0u;
    uint32_t partialRefreshes_ = 0u;
    uint32_t fullRefreshes_ = 0u;
    uint32_t panelFailures_ = 0u;
    uint32_t cmdOverflows_ = 0u;
    uint32_t uptimeSecs_ = 0u;
    uint8_t partCount_ = 0u;
    uint8_t resetReason_ = 0u;
    bool heapValid_ = false;
    bool stackValid_ = false;
    uikit::ListView list_{};
    core::Rect lastViewport_{};
};

}  // namespace apps

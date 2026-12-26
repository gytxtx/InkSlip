#pragma once

#include <cstddef>
#include <cstdint>
#include "app_registry.h"
#include "command_queue.h"
#include "compositor.h"
#include "config_generated.h"
#include "diagnostics.h"
#include "interfaces.h"
#include "mount_table.h"
#include "overlay_slot.h"
#include "power_policy.h"
#include "resource_budget.h"
#include "screen.h"
#include "status.h"
#include "ui_font.h"
#include "work_arena.h"

namespace runtime {

// Platform side-effect callbacks invoked by AppRuntime when draining CommandQueue.
struct RuntimeHooks {
    void* userData = nullptr;
    core::Status (*onSleep)(void* userData, core::SleepReason reason, bool clearScreen) = nullptr;
    void (*onEnterTransfer)(void* userData) = nullptr;
    void (*onExitTransfer)(void* userData) = nullptr;
    uint32_t (*microsNow)() = nullptr;
    void (*onReboot)(void* userData) = nullptr;
    bool (*onSyncUtcSeconds)(void* userData, uint32_t utcSeconds) = nullptr;
    bool (*onScreenSnapshot)(void* userData, const uint8_t*& data, size_t& bytes,
                             uint16_t& width, uint16_t& height) = nullptr;
    void (*onConfigChanged)(void* userData) = nullptr;
    void (*onRequestWeatherSync)(void* userData, bool manual) = nullptr;
};

// Unified zero-heap ScreenStack + Event/Command runtime shared identically by embedded & native_sim (ADR-0004).
class AppRuntime {
public:
    static constexpr size_t kMaxStackDepth = 6;

    void init(vfs::MountTable* vfs, core::BoardCaps caps, const RuntimeHooks& hooks = {});
    bool registerApp(const AppModuleDescriptor& desc) { return registry_.registerModule(desc); }

    // Boot onto startupScreen (launcher or reader if lastBookPath exists).
    void start(core::Rect viewport, uint32_t nowMs);

    // Core 5-step runtime loop primitives:
    void dispatchEvent(const core::Event& ev);
    void processCommands();
    void tick(uint32_t nowMs);
    core::RefreshMode render(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::IPanel& panel);
    services::IdlePowerPlan computePowerPlan(uint32_t nowMs, bool keyDown) const;

    // External state updates (clock, telemetry, SD mount, transfer status)
    AppState& mutableState() { return state_; }
    const AppState& state() const { return state_; }
    services::Config& config() { return config_; }
    const services::Config& config() const { return config_; }
    compositor::Compositor& compositor() { return compositor_; }
    uikit::OverlaySlot& overlaySlot() { return overlaySlot_; }
    WorkArena& arena() { return arena_; }
    vfs::MountTable* vfs() { return vfs_; }
    const vfs::MountTable* vfs() const { return vfs_; }
    void setSdStorage(core::ISdStorage* storage) { sdStorage_ = storage; }
    void setBoardInfo(const BoardInfo& info) { state_.boardInfo = info; }
    core::ISdStorage* sdStorage() { return sdStorage_; }
    const core::ISdStorage* sdStorage() const { return sdStorage_; }
    core::CommandQueue<8>& commands() { return commands_; }
    uint32_t maxTaskUs() const { return maxTaskUs_; }
    core::TaskRunner& tasks() { return tasks_; }
    const core::TaskRunner& tasks() const { return tasks_; }
    const AppRegistry& registry() const { return registry_; }
    services::ReadingRun& readingRun() { return readingRun_; }
    const services::ReadingRun& readingRun() const { return readingRun_; }
    services::AutoTurnController& autoTurn() { return autoTurn_; }
    const services::AutoTurnController& autoTurn() const { return autoTurn_; }

    // Reloads the permanent UI External Font when uiFontPath changes. Empty path selects
    // /usr/fonts/fusion12.rfnt (falling back to Emergency Font if unavailable). When retryFailed
    // is true, a previously failed path is retried after a user save without reopening a valid
    // font. force reopens even when the effective path is unchanged (e.g. system font replaced).
    bool reloadUiFont(bool retryFailed = false, bool force = false);
    const gfx::IFontSource* uiFontSource() const {
        return uiFont_.font.isOpen() ? static_cast<const gfx::IFontSource*>(&uiFont_.font) : nullptr;
    }

    // Resource accounting, power state, & diagnostics (ADR-0013, ADR-0019).
    void setTelemetry(const core::IResourceTelemetry* telemetry) { telemetry_ = telemetry; }
    void setResetReason(services::ResetReason reason) { resetReason_ = reason; }
    services::ResetReason resetReason() const { return resetReason_; }
    services::PowerState powerState() const { return powerState_; }
    bool prepareForSleep(core::SleepReason reason);
    services::DiagnosticsSnapshot diagnosticsSnapshot(const char* buildVersion = "2.0.0-m2") const;
    core::RuntimePhase currentPhase() const;
    core::RuntimeMemoryTelemetry sampleMemory(core::RuntimePhase phase) const;
    static core::StaticMemoryLayout staticMemoryLayout(size_t framebufferBytes);

    IScreen* topScreen() const { return stackDepth_ > 0u ? stack_[stackDepth_ - 1u] : nullptr; }
    size_t stackDepth() const { return stackDepth_; }
    uint32_t activeScreenGeneration() const { return activeScreenGen_; }
    uint32_t staleEventsDropped() const { return staleEventsDropped_; }
    uint32_t transitionFailures() const { return transitionFailures_; }
    core::Status lastError() const { return lastError_; }
    uint32_t lastErrorTimestampMs() const { return lastErrorMs_; }
    void recordError(core::Status st) {
        if (!st.ok()) {
            lastError_ = st;
            lastErrorMs_ = state_.nowMs;
        }
    }
    bool loadedConfig() const { return loadedConfig_; }
    bool syncUtcSeconds(uint32_t utcSeconds);
    void recordIndoorReading(bool ok, float tempC, float humiPct);
    void requestWeatherSync(bool manual);
    void notifyWeatherUpdated();
    bool screenSnapshot(const uint8_t*& data, size_t& bytes, uint16_t& width, uint16_t& height) const;
    bool sleepRequested() const { return sleepRequested_; }
    core::SleepReason requestedSleepReason() const { return sleepReason_; }
    void clearSleepRequest() { sleepRequested_ = false; }

private:
    ScreenContext makeContext();
    static void sampleDiagnosticsThunk(void* self, services::DiagnosticsSnapshot& out);
    bool persistTop();
    bool saveLastApp();
    bool prepareShutdown(core::SleepReason reason, bool clearScreen);
    bool pushScreen(IScreen* screen, bool allowReenter = false);
    bool popScreen();
    bool replaceScreen(IScreen* screen);
    void goHome();
    void dismissActiveOverlay();
    void syncOverlayOwner();
    void notifyModuleActivate(core::AppId id);
    void notifyModuleDeactivate(core::AppId id);
    void finishTransferExit();
    void syncScreenChrome(bool fullClean, bool invalidateScreen = true);
    void syncSystemBar();
    void handleQuickHold();
    bool enterTransferMode();
    void syncSdState();
    void setSdReadOnly(bool readOnly);

    vfs::MountTable* vfs_ = nullptr;
    core::ISdStorage* sdStorage_ = nullptr;
    uint32_t maxTaskUs_ = 0u;
    const core::IResourceTelemetry* telemetry_ = nullptr;
    RuntimeHooks hooks_{};
    AppRegistry registry_{};
    AppState state_{};
    services::Config config_{};
    compositor::Compositor compositor_{};
    uikit::OverlaySlot overlaySlot_{};
    core::CommandQueue<8> commands_{};
    core::TaskRunner tasks_{};
    services::ReadingRun readingRun_{};
    services::AutoTurnController autoTurn_{};
    UiFontWorkspace uiFont_{};
    WorkArena arena_{};

    IScreen* stack_[kMaxStackDepth]{};
    size_t stackDepth_ = 0;
    uint32_t activeScreenGen_ = 0;
    uint32_t overlayOwnerGen_ = 0;
    const compositor::IOverlay* trackedOverlay_ = nullptr;
    uint32_t staleEventsDropped_ = 0;
    uint32_t transitionFailures_ = 0;
    core::Status lastError_{};
    uint32_t lastErrorMs_ = 0;
    uint32_t lastInteractionMs_ = 0;
    uint32_t lastTickMs_ = 0;
    uint32_t lastAppChangedMs_ = 0;
    uint8_t pendingApp_ = 0;
    bool lastAppRetry_ = false;
    bool lastInverted_ = false;
    bool loadedConfig_ = false;
    bool sleepRequested_ = false;
    core::SleepReason sleepReason_ = core::SleepReason::kManual;
    services::PowerState powerState_ = services::PowerState::kActive;
    services::ResetReason resetReason_ = services::ResetReason::kUnknown;
};

// Compile-time capacity and alignment checks against baseline Capability Profile (ADR-0013).
static_assert(WorkArena::kStorageBytes <= core::kBudgetBaseline8266.maxWorkArenaBytes,
              "WorkArena exceeds ESP8266 baseline budget");
static_assert(uikit::OverlaySlot::kStorageBytes <= core::kBudgetBaseline8266.maxOverlaySlotBytes,
              "OverlaySlot exceeds ESP8266 baseline budget");
static_assert(sizeof(core::CommandQueue<8>) <= core::kBudgetBaseline8266.maxCommandQueueBytes,
              "CommandQueue<8> exceeds ESP8266 baseline budget");
static_assert(alignof(WorkArena) >= alignof(ReaderWorkspace) &&
                  alignof(WorkArena) >= alignof(FilesWorkspace) &&
                  alignof(WorkArena) >= alignof(TransferWorkspace),
              "WorkArena alignment must satisfy all workspace inhabitants");

}  // namespace runtime

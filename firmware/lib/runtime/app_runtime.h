#pragma once

#include <cstddef>
#include <cstdint>
#include "app_registry.h"
#include "command_queue.h"
#include "compositor.h"
#include "config_generated.h"
#include "interfaces.h"
#include "mount_table.h"
#include "overlay_slot.h"
#include "power_policy.h"
#include "screen.h"
#include "work_arena.h"

namespace runtime {

// Platform side-effect callbacks invoked by AppRuntime when draining CommandQueue.
struct RuntimeHooks {
    void* userData = nullptr;
    void (*onSleep)(void* userData, core::SleepReason reason) = nullptr;
    void (*onStorageClear)(void* userData) = nullptr;
    void (*onEnterTransfer)(void* userData) = nullptr;
    void (*onExitTransfer)(void* userData) = nullptr;
    void (*onReboot)(void* userData) = nullptr;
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
    core::CommandQueue<8>& commands() { return commands_; }
    const AppRegistry& registry() const { return registry_; }

    IScreen* topScreen() const { return stackDepth_ > 0u ? stack_[stackDepth_ - 1u] : nullptr; }
    size_t stackDepth() const { return stackDepth_; }
    bool sleepRequested() const { return sleepRequested_; }
    core::SleepReason requestedSleepReason() const { return sleepReason_; }
    void clearSleepRequest() { sleepRequested_ = false; }

private:
    ScreenContext makeContext();
    void pushScreen(IScreen* screen);
    void popScreen();
    void goHome();
    void syncScreenChrome(bool fullClean);
    void syncSystemBar();
    void handleQuickHold();

    vfs::MountTable* vfs_ = nullptr;
    RuntimeHooks hooks_{};
    AppRegistry registry_{};
    AppState state_{};
    services::Config config_{};
    compositor::Compositor compositor_{};
    uikit::OverlaySlot overlaySlot_{};
    core::CommandQueue<8> commands_{};
    WorkArena arena_{};

    IScreen* stack_[kMaxStackDepth]{};
    size_t stackDepth_ = 0;
    uint32_t lastInteractionMs_ = 0;
    uint32_t lastTickMs_ = 0;
    bool sleepRequested_ = false;
    core::SleepReason sleepReason_ = core::SleepReason::kManual;
};

}  // namespace runtime

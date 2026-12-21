#include "app_runtime.h"
#include "config_store.h"
#include "fhs_paths.h"
#include "record_store.h"

#include <cstdio>
#include <cstring>

namespace runtime {

void AppRuntime::init(vfs::MountTable* vfs, core::BoardCaps caps, const RuntimeHooks& hooks) {
    vfs_ = vfs;
    hooks_ = hooks;
    state_ = {};
    state_.boardCaps = caps;
    state_.batteryPct = 100u;
    state_.batteryVolts = 4.0f;
    state_.weather = services::WeatherSnapshot::empty();
    stackDepth_ = 0;
    commands_.clear();
    overlaySlot_.dismiss();
    arena_.release();
    sleepRequested_ = false;

    services::configInitDefaults(config_, false);
    if (vfs_) {
        (void)services::ConfigStore::load(*vfs_, config_);
        vfs::VfsRecordStore weatherStore(*vfs_, vfs::kWeatherStatePath);
        (void)services::WeatherStore::load(weatherStore, state_.weather);
        state_.sdMounted = vfs_->isMounted(vfs::kSdMountPoint);
    }
    compositor_.scheduler().setFullCleanInterval(config_.fullCleanEveryPages);
}

ScreenContext AppRuntime::makeContext() {
    return {state_, config_, commands_, compositor_, overlaySlot_, *vfs_, arena_, registry_};
}

void AppRuntime::start(core::Rect viewport, uint32_t nowMs) {
    state_.nowMs = nowMs;
    lastInteractionMs_ = nowMs;
    lastTickMs_ = nowMs;
    compositor_.setViewport(viewport);

    // Always put Launcher at bottom of stack if registered.
    if (const auto* launcher = registry_.find(core::AppId::kLauncher)) {
        pushScreen(launcher->screen);
    }

    // Boot directly to Reader if configured and last book still exists in VFS.
    if (config_.startupScreen == static_cast<uint8_t>(services::StartupScreen::kReader) &&
        config_.lastBookPath[0] != '\0' && vfs_ && vfs_->exists(config_.lastBookPath)) {
        if (const auto* rdr = registry_.find(core::AppId::kReader)) {
            std::snprintf(state_.pendingBookPath, sizeof(state_.pendingBookPath), "%s",
                          config_.lastBookPath);
            pushScreen(rdr->screen);
        }
    }
    syncSystemBar();
}

void AppRuntime::pushScreen(IScreen* screen) {
    if (!screen || stackDepth_ >= kMaxStackDepth) return;
    if (IScreen* prev = topScreen()) {
        if (prev == screen) return;
        ScreenContext ctx = makeContext();
        prev->onExit(ctx);
    }
    overlaySlot_.dismiss();
    compositor_.setOverlay(nullptr);
    stack_[stackDepth_++] = screen;
    ScreenContext ctx = makeContext();
    screen->onEnter(ctx);
    syncScreenChrome(true);
}

void AppRuntime::popScreen() {
    if (stackDepth_ <= 1u) return;
    overlaySlot_.dismiss();
    compositor_.setOverlay(nullptr);
    IScreen* closing = stack_[--stackDepth_];
    ScreenContext ctx = makeContext();
    closing->onExit(ctx);
    if (IScreen* next = topScreen()) {
        next->onEnter(ctx);
    }
    syncScreenChrome(true);
}

void AppRuntime::goHome() {
    if (stackDepth_ <= 1u) return;
    overlaySlot_.dismiss();
    compositor_.setOverlay(nullptr);
    ScreenContext ctx = makeContext();
    while (stackDepth_ > 1u) {
        IScreen* closing = stack_[--stackDepth_];
        closing->onExit(ctx);
    }
    if (IScreen* home = topScreen()) {
        home->onEnter(ctx);
    }
    syncScreenChrome(true);
}

void AppRuntime::syncScreenChrome(bool fullClean) {
    IScreen* top = topScreen();
    if (!top) return;
    compositor_.setSystemBarEnabled(top->wantsSystemBar());
    compositor_.setScreen(top, fullClean);
    syncSystemBar();
}

void AppRuntime::syncSystemBar() {
    IScreen* top = topScreen();
    compositor::SystemBarState bar{};
    std::snprintf(bar.title, sizeof(bar.title), "%s", top ? top->barTitle() : "InkSlip");
    bar.batteryPct = state_.batteryPct;
    bar.batteryValid = state_.batteryValid;
    bar.sdMounted = state_.sdMounted;
    bar.transferActive = state_.transferActive;
    if (state_.timeValid) {
        const uint32_t localSec = static_cast<uint32_t>(
            static_cast<int64_t>(state_.utcSeconds) +
            static_cast<int64_t>(config_.utcOffsetMinutes) * 60);
        const telemetry::DateTime dt = telemetry::DateTime::fromSeconds(localSec);
        std::snprintf(bar.clockText, sizeof(bar.clockText), "%02u:%02u",
                      static_cast<unsigned>(dt.hour), static_cast<unsigned>(dt.minute));
    }
    compositor_.updateSystemBar(bar);
}

void AppRuntime::handleQuickHold() {
    switch (static_cast<services::QuickHoldAction>(config_.quickHoldAction)) {
        case services::QuickHoldAction::kSleep:
            commands_.push(core::Command::sleep(core::SleepReason::kManual));
            break;
        case services::QuickHoldAction::kTransfer:
            commands_.push(core::Command::simple(core::CommandType::kEnterTransfer));
            break;
        case services::QuickHoldAction::kFullClean:
            commands_.push(core::Command::simple(core::CommandType::kFullRefresh));
            break;
    }
}

void AppRuntime::dispatchEvent(const core::Event& ev) {
    if (ev.timestampMs > 0u) state_.nowMs = ev.timestampMs;

    if (ev.type == core::EventType::kAction) {
        lastInteractionMs_ = state_.nowMs;

        // L2 Overlay always gets first crack at user Actions.
        if (compositor::IOverlay* ov = compositor_.activeOverlay()) {
            core::DialogResultData result{};
            bool dismissed = false;
            const bool dirty = ov->onAction(ev.data.action, result, dismissed);
            if (dismissed) {
                compositor_.setOverlay(nullptr);
                overlaySlot_.dismiss();
                if (IScreen* top = topScreen()) {
                    ScreenContext ctx = makeContext();
                    top->onEvent(core::Event::makeDialogResult(result.requestId, result.accepted,
                                                               result.value),
                                 ctx);
                }
            } else if (dirty) {
                compositor_.invalidate(ov->bounds(compositor_.viewport()));
            }
            processCommands();
            return;
        }

        // Global shortcuts when no modal overlay is active.
        if (ev.data.action == core::Action::kQuickHold) {
            handleQuickHold();
            processCommands();
            return;
        }
        if (ev.data.action == core::Action::kHome) {
            if (state_.transferActive) {
                commands_.push(core::Command::simple(core::CommandType::kExitTransfer));
            } else {
                commands_.push(core::Command::simple(core::CommandType::kGoHome));
            }
            processCommands();
            return;
        }
    }

    if (IScreen* top = topScreen()) {
        ScreenContext ctx = makeContext();
        top->onEvent(ev, ctx);
    }
    processCommands();
}

void AppRuntime::processCommands() {
    core::Command cmd{};
    while (commands_.pop(cmd)) {
        switch (cmd.type) {
            case core::CommandType::kPushApp:
                if (const auto* mod = registry_.find(cmd.appId)) {
                    pushScreen(mod->screen);
                }
                break;
            case core::CommandType::kPopScreen:
                popScreen();
                break;
            case core::CommandType::kGoHome:
                goHome();
                break;
            case core::CommandType::kOpenBook:
                std::snprintf(state_.pendingBookPath, sizeof(state_.pendingBookPath), "%s", cmd.text);
                std::snprintf(config_.lastBookPath, sizeof(config_.lastBookPath), "%s", cmd.text);
                if (vfs_) (void)services::ConfigStore::save(*vfs_, config_);
                if (const auto* rdr = registry_.find(core::AppId::kReader)) {
                    pushScreen(rdr->screen);
                }
                break;
            case core::CommandType::kShowToast:
                compositor_.showToast(cmd.text, state_.nowMs, cmd.arg16 > 0u ? cmd.arg16 : 2000u);
                break;
            case core::CommandType::kDismissOverlay:
                compositor_.setOverlay(nullptr);
                overlaySlot_.dismiss();
                break;
            case core::CommandType::kSaveConfig:
                compositor_.scheduler().setFullCleanInterval(config_.fullCleanEveryPages);
                if (vfs_) (void)services::ConfigStore::save(*vfs_, config_);
                syncScreenChrome(false);
                break;
            case core::CommandType::kResetConfig:
                services::ConfigStore::resetDefaults(config_, true);
                compositor_.scheduler().setFullCleanInterval(config_.fullCleanEveryPages);
                if (vfs_) (void)services::ConfigStore::save(*vfs_, config_);
                syncScreenChrome(true);
                break;
            case core::CommandType::kClearCache:
                if (vfs_) (void)vfs_->clearDirectoryFiles(vfs::kPageIndexDir);
                compositor_.showToast("Cache cleared", state_.nowMs, 1800u);
                break;
            case core::CommandType::kEnterTransfer:
                // Force exit current reading/files workspace before TransferMode (ADR-0012).
                state_.transferActive = true;
                if (const auto* tr = registry_.find(core::AppId::kTransfer)) {
                    pushScreen(tr->screen);
                }
                if (hooks_.onEnterTransfer) hooks_.onEnterTransfer(hooks_.userData);
                break;
            case core::CommandType::kExitTransfer:
                state_.transferActive = false;
                if (hooks_.onExitTransfer) hooks_.onExitTransfer(hooks_.userData);
                goHome();
                break;
            case core::CommandType::kSleep:
                sleepRequested_ = true;
                sleepReason_ = cmd.sleepReason;
                if (hooks_.onSleep) hooks_.onSleep(hooks_.userData, cmd.sleepReason);
                break;
            case core::CommandType::kStorageClear:
                if (hooks_.onStorageClear) hooks_.onStorageClear(hooks_.userData);
                break;
            case core::CommandType::kFullRefresh:
                compositor_.invalidateFull(true);
                break;
            case core::CommandType::kReboot:
                if (hooks_.onReboot) hooks_.onReboot(hooks_.userData);
                break;
            case core::CommandType::kNone:
                break;
        }
    }
}

void AppRuntime::tick(uint32_t nowMs) {
    const uint32_t deltaMs = nowMs >= lastTickMs_ ? (nowMs - lastTickMs_) : 0u;
    lastTickMs_ = nowMs;
    state_.nowMs = nowMs;

    compositor_.tick(nowMs);
    syncSystemBar();

    if (IScreen* top = topScreen()) {
        ScreenContext ctx = makeContext();
        top->onEvent(core::Event::makeTick(deltaMs, nowMs), ctx);
        processCommands();

        // Check idle auto-sleep timeout driven by active Screen's SleepPolicy.
        const uint32_t timeoutMs =
            services::idleTimeoutMs(top->sleepPolicy(), config_.autoSleepMinutes);
        if (timeoutMs > 0u && !sleepRequested_ && (nowMs - lastInteractionMs_) >= timeoutMs) {
            commands_.push(core::Command::sleep(core::SleepReason::kIdleTimeout));
            processCommands();
        }
    }
}

core::RefreshMode AppRuntime::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                                     core::IPanel& panel) {
    IScreen* top = topScreen();
    const bool wantPortrait = top && top->wantsPortrait();
    if (canvas.isPortrait() != wantPortrait) {
        canvas.setPortrait(wantPortrait);
        compositor_.setViewport(canvas.bounds());
    }
    panel.setInverted(config_.invertDisplay);
    return compositor_.commit(canvas, font, panel, wantPortrait);
}

services::IdlePowerPlan AppRuntime::computePowerPlan(uint32_t nowMs, bool keyDown) const {
    IScreen* top = topScreen();
    const core::SleepPolicy policy = top ? top->sleepPolicy() : core::SleepPolicy::kMenu;
    const uint32_t idleMs = nowMs >= lastInteractionMs_ ? (nowMs - lastInteractionMs_) : 0u;
    return services::computeIdlePowerPlan(policy, idleMs, config_.lowPowerIdle,
                                          state_.transferActive, false, keyDown);
}

core::RuntimePhase AppRuntime::currentPhase() const {
    if (state_.transferActive) return core::RuntimePhase::kTransfer;
    const IScreen* top = topScreen();
    if (!top) return core::RuntimePhase::kBoot;
    switch (top->appId()) {
        case core::AppId::kReader:
            return core::RuntimePhase::kReading;
        case core::AppId::kFiles:
            return core::RuntimePhase::kFiles;
        case core::AppId::kTransfer:
            return core::RuntimePhase::kTransfer;
        default:
            return core::RuntimePhase::kIdle;
    }
}

core::RuntimeMemoryTelemetry AppRuntime::sampleMemory(core::RuntimePhase phase) const {
    if (telemetry_) {
        return telemetry_->sample(phase);
    }
    core::RuntimeMemoryTelemetry empty{};
    empty.phase = phase;
    return empty;
}

core::StaticMemoryLayout AppRuntime::staticMemoryLayout(size_t framebufferBytes) {
    core::StaticMemoryLayout m{};
    m.framebufferBytes = framebufferBytes;
    m.runtimeTotalBytes = sizeof(AppRuntime);
    m.screenStackBytes = sizeof(IScreen*) * kMaxStackDepth;
    m.overlaySlotBytes = sizeof(uikit::OverlaySlot);
    m.commandQueueBytes = sizeof(core::CommandQueue<8>);
    m.appStateBytes = sizeof(AppState);
    m.configBytes = sizeof(services::Config);
    m.compositorBytes = sizeof(compositor::Compositor);
    m.workArenaBytes = sizeof(WorkArena);
    m.readerWorkspaceBytes = sizeof(ReaderWorkspace);
    m.filesWorkspaceBytes = sizeof(FilesWorkspace);
    m.transferWorkspaceBytes = sizeof(TransferWorkspace);
    m.fontCacheBytes = sizeof(gfx::StreamRfntFont);
    m.pageIndexBytes = sizeof(reader::PageIndex);
    m.chapterTableBytes = sizeof(reader::ChapterScanner);
    return m;
}

}  // namespace runtime

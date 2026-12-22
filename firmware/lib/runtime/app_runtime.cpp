#include "app_runtime.h"
#include "config_store.h"
#include "fhs_paths.h"
#include "i18n_generated.h"
#include "record_store.h"

#include <cstdio>
#include <cstring>

namespace runtime {

bool AppRuntime::syncUtcSeconds(uint32_t utcSeconds) {
    if (!hooks_.onSyncUtcSeconds) return false;
    return hooks_.onSyncUtcSeconds(hooks_.userData, utcSeconds);
}

bool AppRuntime::screenSnapshot(const uint8_t*& data, size_t& bytes, uint16_t& width,
                                uint16_t& height) const {
    if (!hooks_.onScreenSnapshot) return false;
    return hooks_.onScreenSnapshot(hooks_.userData, data, bytes, width, height);
}

void AppRuntime::init(vfs::MountTable* vfs, core::BoardCaps caps, const RuntimeHooks& hooks) {
    vfs_ = vfs;
    hooks_ = hooks;
    state_ = {};
    state_.boardCaps = caps;
    state_.batteryPct = 100u;
    state_.batteryVolts = 4.0f;
    state_.weather = services::WeatherSnapshot::empty();
    stackDepth_ = 0;
    activeScreenGen_ = 1u;
    overlayOwnerGen_ = 0u;
    trackedOverlay_ = nullptr;
    staleEventsDropped_ = 0u;
    transitionFailures_ = 0u;
    lastError_ = {};
    lastErrorMs_ = 0u;
    commands_.clear();
    commands_.resetOverflowStats();
    tasks_.cancelAll();
    readingRun_.reset();
    autoTurn_.reset();
    dismissActiveOverlay();
    arena_.release();
    sleepRequested_ = false;
    powerState_ = services::PowerState::kActive;

    services::configInitDefaults(config_, false);
    loadedConfig_ = vfs_ && services::ConfigStore::load(*vfs_, config_);
    if (vfs_) {
        vfs::VfsRecordStore weatherStore(*vfs_, vfs::kWeatherStatePath);
        (void)services::WeatherStore::load(weatherStore, state_.weather);
        state_.sdMounted = vfs_->isMounted(vfs::kSdMountPoint);
    }
    compositor_.scheduler().setFullCleanInterval(config_.fullCleanEveryPages);
}

ScreenContext AppRuntime::makeContext() {
    return {state_, config_, commands_, compositor_, overlaySlot_,
            *vfs_, arena_, registry_, tasks_, readingRun_, autoTurn_, activeScreenGen_};
}

void AppRuntime::dismissActiveOverlay() {
    compositor_.setOverlay(nullptr);
    overlaySlot_.dismiss();
    trackedOverlay_ = nullptr;
    overlayOwnerGen_ = 0u;
}

void AppRuntime::syncOverlayOwner() {
    const compositor::IOverlay* cur = compositor_.activeOverlay();
    if (!cur) {
        trackedOverlay_ = nullptr;
        overlayOwnerGen_ = 0u;
    } else if (cur != trackedOverlay_) {
        trackedOverlay_ = cur;
        overlayOwnerGen_ = activeScreenGen_;
    }
}

void AppRuntime::notifyModuleActivate(core::AppId id) {
    if (const auto* mod = registry_.find(id)) {
        if (mod->onActivate) mod->onActivate(mod->moduleUserData);
    }
}

void AppRuntime::notifyModuleDeactivate(core::AppId id) {
    if (const auto* mod = registry_.find(id)) {
        if (mod->onDeactivate) mod->onDeactivate(mod->moduleUserData);
    }
}

void AppRuntime::start(core::Rect viewport, uint32_t nowMs) {
    state_.nowMs = nowMs;
    lastInteractionMs_ = nowMs;
    lastTickMs_ = nowMs;
    compositor_.setViewport(viewport);

    // Always put Launcher at bottom of stack if registered.
    if (const auto* launcher = registry_.find(core::AppId::kLauncher)) {
        (void)pushScreen(launcher->screen);
    }

    // Boot directly to Reader if configured and last book still exists in VFS.
    if (config_.startupScreen == static_cast<uint8_t>(services::StartupScreen::kReader) &&
        config_.lastBookPath[0] != '\0' && vfs_ && vfs_->exists(config_.lastBookPath)) {
        if (const auto* rdr = registry_.find(core::AppId::kReader)) {
            std::snprintf(state_.pendingBookPath, sizeof(state_.pendingBookPath), "%s",
                          config_.lastBookPath);
            (void)pushScreen(rdr->screen);
        }
    }
    syncSystemBar();
}

bool AppRuntime::persistTop() {
    if (!topScreen()) return true;
    auto ctx = makeContext();
    if (topScreen()->persistBeforeModeChange(ctx)) return true;
    ++transitionFailures_;
    recordError(core::Status::Fail(core::ErrorCode::kIoError));
    compositor_.showToast(
        services::i18n::tr(services::i18n::langFromConfig(config_.locale),
                           services::i18n::StrId::kErrorSaveFailed),
        state_.nowMs, 2500u);
    return false;
}

bool AppRuntime::pushScreen(IScreen* screen, bool allowReenter) {
    if (!screen) {
        ++transitionFailures_;
        return false;
    }
    if (IScreen* prev = topScreen()) {
        if (prev == screen) {
            return allowReenter ? replaceScreen(screen) : true;
        }
    }

    if (!persistTop()) return false;
    // Prevent duplicate singleton Screen pointers in the stack by unwinding to any existing instance.
    for (size_t i = 0; i < stackDepth_; ++i) {
        if (stack_[i] == screen) {
            tasks_.cancelForScreenGen(activeScreenGen_);
            dismissActiveOverlay();
            ++activeScreenGen_;
            if (activeScreenGen_ == 0u) ++activeScreenGen_;
            ScreenContext ctx = makeContext();
            while (stackDepth_ > i + 1u) {
                IScreen* closing = stack_[--stackDepth_];
                closing->onExit(ctx);
                notifyModuleDeactivate(closing->appId());
            }
            if (allowReenter) {
                screen->onExit(ctx);
                notifyModuleDeactivate(screen->appId());
                notifyModuleActivate(screen->appId());
                screen->onEnter(ctx);
            } else {
                notifyModuleActivate(screen->appId());
                screen->onResume(ctx);
            }
            syncScreenChrome(true);
            return true;
        }
    }

    if (stackDepth_ >= kMaxStackDepth) {
        ++transitionFailures_;
        recordError(core::Status::Fail(core::ErrorCode::kResourceExhausted));
        compositor_.showToast(
            services::i18n::tr(services::i18n::langFromConfig(config_.locale),
                               services::i18n::StrId::kErrorStackFull),
            state_.nowMs, 2000u);
        return false;
    }

    tasks_.cancelForScreenGen(activeScreenGen_);
    dismissActiveOverlay();
    ++activeScreenGen_;
    if (activeScreenGen_ == 0u) ++activeScreenGen_;
    if (IScreen* prev = topScreen()) {
        ScreenContext ctx = makeContext();
        prev->onSuspend(ctx);
        notifyModuleDeactivate(prev->appId());
    }
    stack_[stackDepth_++] = screen;
    notifyModuleActivate(screen->appId());
    ScreenContext ctx = makeContext();
    screen->onEnter(ctx);
    syncScreenChrome(true);
    return true;
}

bool AppRuntime::popScreen() {
    if (stackDepth_ <= 1u) {
        ++transitionFailures_;
        return false;
    }
    if (!persistTop()) return false;
    tasks_.cancelForScreenGen(activeScreenGen_);
    dismissActiveOverlay();
    ++activeScreenGen_;
    if (activeScreenGen_ == 0u) ++activeScreenGen_;
    IScreen* closing = stack_[--stackDepth_];
    ScreenContext ctx = makeContext();
    closing->onExit(ctx);
    notifyModuleDeactivate(closing->appId());
    if (IScreen* next = topScreen()) {
        notifyModuleActivate(next->appId());
        next->onResume(ctx);
    }
    syncScreenChrome(true);
    return true;
}

bool AppRuntime::replaceScreen(IScreen* screen) {
    if (!screen) {
        ++transitionFailures_;
        return false;
    }
    if (stackDepth_ == 0u) {
        return pushScreen(screen, false);
    }
    if (!persistTop()) return false;
    tasks_.cancelForScreenGen(activeScreenGen_);
    dismissActiveOverlay();
    ++activeScreenGen_;
    if (activeScreenGen_ == 0u) ++activeScreenGen_;
    IScreen* closing = stack_[stackDepth_ - 1u];
    ScreenContext ctx = makeContext();
    closing->onExit(ctx);
    notifyModuleDeactivate(closing->appId());
    stack_[stackDepth_ - 1u] = screen;
    notifyModuleActivate(screen->appId());
    screen->onEnter(ctx);
    syncScreenChrome(true);
    return true;
}

void AppRuntime::goHome() {
    if (stackDepth_ <= 1u || !persistTop()) return;
    tasks_.cancelAll();
    dismissActiveOverlay();
    ++activeScreenGen_;
    if (activeScreenGen_ == 0u) ++activeScreenGen_;
    ScreenContext ctx = makeContext();
    while (stackDepth_ > 1u) {
        IScreen* closing = stack_[--stackDepth_];
        closing->onExit(ctx);
        notifyModuleDeactivate(closing->appId());
    }
    if (IScreen* home = topScreen()) {
        notifyModuleActivate(home->appId());
        home->onResume(ctx);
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
    bar.battery = compositor::BatteryIndicator::from(state_.batteryValid, state_.batteryPct,
                                                      state_.batteryVolts, config_.batteryDisplay);
    bar.sdMounted = state_.sdMounted;
    bar.transferActive = state_.transferActive;
    if (state_.timeValid && (!top || top->wantsSystemBarClock())) {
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
    syncOverlayOwner();

    // Reject stale DialogResultEvents targeting an earlier destroyed/suspended Screen generation.
    if (ev.type == core::EventType::kDialogResult) {
        if (ev.data.dialog.targetScreenGen != 0u &&
            ev.data.dialog.targetScreenGen != activeScreenGen_) {
            ++staleEventsDropped_;
            return;
        }
    }

    if (ev.type == core::EventType::kAction) {
        lastInteractionMs_ = state_.nowMs;
        autoTurn_.onManualInteraction(state_.nowMs);

        // L2 Overlay always gets first crack at user Actions without suspending L0 Screen.
        if (compositor::IOverlay* ov = compositor_.activeOverlay()) {
            const uint32_t ownerGen = overlayOwnerGen_;
            core::DialogResultData result{};
            bool dismissed = false;
            const bool dirty = ov->onAction(ev.data.action, result, dismissed);
            if (dismissed) {
                dismissActiveOverlay();
                if (ownerGen == activeScreenGen_) {
                    if (IScreen* top = topScreen()) {
                        ScreenContext ctx = makeContext();
                        top->onEvent(core::Event::makeDialogResult(result.requestId, result.accepted,
                                                                   result.value, ownerGen),
                                     ctx);
                        syncOverlayOwner();
                    }
                } else {
                    ++staleEventsDropped_;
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
                commands_.push(core::Command::simple(core::CommandType::kGoHome));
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
        syncOverlayOwner();
    }
    processCommands();
}

void AppRuntime::processCommands() {
    core::Command cmd{};
    while (commands_.pop(cmd)) {
        switch (cmd.type) {
            case core::CommandType::kPushApp:
                if (cmd.appId == core::AppId::kTransfer) {
                    if (state_.transferActive) break;
                    const auto* tr = registry_.find(core::AppId::kTransfer);
                    if (!tr || !pushScreen(tr->screen, false)) break;
                    state_.transferActive = true;
                    powerState_ = services::PowerState::kTransfer;
                    if (vfs_ && vfs_->isMounted(vfs::kSdMountPoint)) {
                        (void)vfs_->setReadOnly(vfs::kSdMountPoint, false);
                    }
                    syncSystemBar();
                    if (hooks_.onEnterTransfer) hooks_.onEnterTransfer(hooks_.userData);
                } else if (const auto* mod = registry_.find(cmd.appId)) {
                    (void)pushScreen(mod->screen, false);
                } else {
                    ++transitionFailures_;
                }
                break;
            case core::CommandType::kReplaceApp:
                if (const auto* mod = registry_.find(cmd.appId)) {
                    (void)replaceScreen(mod->screen);
                } else {
                    ++transitionFailures_;
                }
                break;
            case core::CommandType::kPopScreen:
                (void)popScreen();
                break;
            case core::CommandType::kGoHome:
                goHome();
                break;
            case core::CommandType::kOpenBook:
                std::snprintf(state_.pendingBookPath, sizeof(state_.pendingBookPath), "%s", cmd.text);
                if (const auto* rdr = registry_.find(core::AppId::kReader)) {
                    if (pushScreen(rdr->screen, true) && std::strcmp(config_.lastBookPath, cmd.text)) {
                        std::snprintf(config_.lastBookPath, sizeof(config_.lastBookPath), "%s", cmd.text);
                        if (vfs_ && !services::ConfigStore::save(*vfs_, config_)) {
                            recordError(core::Status::Fail(core::ErrorCode::kIoError));
                            compositor_.showToast(
                                services::i18n::tr(services::i18n::langFromConfig(config_.locale),
                                                   services::i18n::StrId::kErrorSaveFailed),
                                state_.nowMs, 2200u);
                        }
                    }
                } else {
                    ++transitionFailures_;
                }
                break;
            case core::CommandType::kShowToast:
                compositor_.showToast(cmd.text, state_.nowMs, cmd.arg16 > 0u ? cmd.arg16 : 2000u);
                break;
            case core::CommandType::kDismissOverlay:
                dismissActiveOverlay();
                break;
            case core::CommandType::kSaveConfig:
                compositor_.scheduler().setFullCleanInterval(config_.fullCleanEveryPages);
                if (vfs_ && !services::ConfigStore::save(*vfs_, config_)) {
                    recordError(core::Status::Fail(core::ErrorCode::kIoError));
                    compositor_.showToast(
                        services::i18n::tr(services::i18n::langFromConfig(config_.locale),
                                           services::i18n::StrId::kErrorSaveFailed),
                        state_.nowMs, 2200u);
                }
                if (hooks_.onConfigChanged) hooks_.onConfigChanged(hooks_.userData);
                syncScreenChrome(false);
                break;
            case core::CommandType::kResetConfig:
                services::ConfigStore::resetDefaults(config_, true);
                compositor_.scheduler().setFullCleanInterval(config_.fullCleanEveryPages);
                if (vfs_ && !services::ConfigStore::save(*vfs_, config_)) {
                    recordError(core::Status::Fail(core::ErrorCode::kIoError));
                    compositor_.showToast(
                        services::i18n::tr(services::i18n::langFromConfig(config_.locale),
                                           services::i18n::StrId::kErrorSaveFailed),
                        state_.nowMs, 2200u);
                }
                if (hooks_.onConfigChanged) hooks_.onConfigChanged(hooks_.userData);
                syncScreenChrome(true);
                break;
            case core::CommandType::kClearCache:
                if (vfs_) (void)vfs_->clearDirectoryFiles(vfs::kPageIndexDir);
                compositor_.showToast(
                    services::i18n::tr(services::i18n::langFromConfig(config_.locale),
                                       services::i18n::StrId::kSettingsCacheCleared),
                    state_.nowMs, 1800u);
                break;
            case core::CommandType::kEnterTransfer: {
                if (state_.transferActive) break;
                const auto* tr = registry_.find(core::AppId::kTransfer);
                if (!tr || !pushScreen(tr->screen, false)) break;
                state_.transferActive = true;
                powerState_ = services::PowerState::kTransfer;
                if (vfs_ && vfs_->isMounted(vfs::kSdMountPoint)) {
                    (void)vfs_->setReadOnly(vfs::kSdMountPoint, false);
                }
                syncSystemBar();
                if (hooks_.onEnterTransfer) hooks_.onEnterTransfer(hooks_.userData);
                break;
            }
            case core::CommandType::kExitTransfer:
                if (vfs_) (void)vfs_->setReadOnly(vfs::kSdMountPoint, true);
                if (state_.transferActive) {
                    state_.transferActive = false;
                    powerState_ = services::PowerState::kActive;
                    if (hooks_.onExitTransfer) hooks_.onExitTransfer(hooks_.userData);
                }
                if (topScreen() && topScreen()->appId() == core::AppId::kTransfer) {
                    (void)popScreen();
                } else {
                    syncSystemBar();
                }
                break;
            case core::CommandType::kSleep:
                (void)prepareForSleep(cmd.sleepReason);
                break;
            case core::CommandType::kStorageClear:
                (void)prepareShutdown(core::SleepReason::kManual, true);
                break;
            case core::CommandType::kFullRefresh:
                compositor_.invalidateFull(true);
                break;
            case core::CommandType::kReboot:
                if (!persistTop()) break;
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

    for (size_t i = 0; i < registry_.count(); ++i) {
        const auto& mod = registry_.at(i);
        if (mod.onBackgroundTick) {
            mod.onBackgroundTick(mod.moduleUserData, nowMs);
        }
    }

    // Step one bounded cooperative task slice per tick without blocking input or WDT (ADR-0016).
    const bool timed = hooks_.microsNow && tasks_.hasPendingWork();
    const uint32_t started = timed ? hooks_.microsNow() : 0u;
    const core::Status taskSt = tasks_.stepOnce({4096u, 8u});
    if (timed) {
        const uint32_t elapsed = hooks_.microsNow() - started;
        if (elapsed > maxTaskUs_) maxTaskUs_ = elapsed;
    }
    if (!taskSt.ok()) {
        recordError(taskSt);
    }

    if (IScreen* top = topScreen()) {
        ScreenContext ctx = makeContext();
        top->onEvent(core::Event::makeTick(deltaMs, nowMs), ctx);
        syncOverlayOwner();
        processCommands();

        state_.autoTurnSeconds = autoTurn_.intervalSeconds();
        state_.autoTurnActive = autoTurn_.isRunning();
        state_.readingRunSeconds = readingRun_.activeSeconds();
        state_.readingRunPages = readingRun_.pagesTurned();

        // Check idle auto-sleep timeout driven by active Screen's SleepPolicy.
        // While auto-turn is actively running (below 30m cap & before EOF), keep reading awake.
        if (autoTurn_.isRunning()) {
            lastInteractionMs_ = nowMs;
        }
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
    const core::RefreshMode mode = compositor_.commit(canvas, font, panel, wantPortrait);
    if (!compositor_.lastFlushStatus().ok()) {
        recordError(compositor_.lastFlushStatus());
    }
    return mode;
}

services::IdlePowerPlan AppRuntime::computePowerPlan(uint32_t nowMs, bool keyDown) const {
    IScreen* top = topScreen();
    const core::SleepPolicy policy = top ? top->sleepPolicy() : core::SleepPolicy::kMenu;
    const uint32_t idleMs = nowMs - lastInteractionMs_;
    return services::computeIdlePowerPlan(policy, idleMs, config_.lowPowerIdle,
                                          state_.transferActive, tasks_.hasPendingWork(), keyDown);
}

bool AppRuntime::prepareForSleep(core::SleepReason reason) {
    return prepareShutdown(reason, false);
}

bool AppRuntime::prepareShutdown(core::SleepReason reason, bool clearScreen) {
    powerState_ = services::PowerState::kPreparingSleep;
    if (IScreen* top = topScreen()) {
        ScreenContext ctx = makeContext();
        const bool saved = top->persistBeforeModeChange(ctx);
        if (!saved && reason != core::SleepReason::kLowBattery) {
            ++transitionFailures_;
            recordError(core::Status::Fail(core::ErrorCode::kIoError));
            powerState_ = state_.transferActive ? services::PowerState::kTransfer
                                                : services::PowerState::kActive;
            lastInteractionMs_ = state_.nowMs;  // Do not retry every loop on full storage.
            compositor_.showToast(
                services::i18n::tr(services::i18n::langFromConfig(config_.locale),
                                   services::i18n::StrId::kErrorSleepAborted),
                state_.nowMs, 2500u);
            return false;
        }
        tasks_.cancelAll();
        dismissActiveOverlay();
        top->onSuspend(ctx);
        notifyModuleDeactivate(top->appId());
    } else {
        tasks_.cancelAll();
    }
    readingRun_.onLeaveReader(state_.nowMs);
    state_.readingRunSeconds = readingRun_.activeSeconds();
    state_.readingRunPages = readingRun_.pagesTurned();
    state_.autoTurnActive = false;
    if (vfs_) (void)vfs_->setReadOnly(vfs::kSdMountPoint, true);
    if (state_.transferActive) {
        state_.transferActive = false;
        if (hooks_.onExitTransfer) hooks_.onExitTransfer(hooks_.userData);
    }
    arena_.release();
    const auto status = hooks_.onSleep ? hooks_.onSleep(hooks_.userData, reason, clearScreen)
                                       : core::Status::Ok();
    if (!status.ok()) {
        // The hardware has stopped the network. Resume the previous screen
        // instead of leaving a disconnected TransferScreen on top.
        ++transitionFailures_;
        recordError(status);
        sleepRequested_ = false;
        powerState_ = services::PowerState::kActive;
        lastInteractionMs_ = state_.nowMs;
        if (++activeScreenGen_ == 0u) ++activeScreenGen_;
        if (topScreen()) {
            ScreenContext ctx = makeContext();
            if (stackDepth_ > 1u && topScreen()->appId() == core::AppId::kTransfer) {
                topScreen()->onExit(ctx);
                --stackDepth_;
            }
            notifyModuleActivate(topScreen()->appId());
            topScreen()->onResume(ctx);
            syncScreenChrome(true);
        }
        compositor_.showToast(
            services::i18n::tr(services::i18n::langFromConfig(config_.locale),
                               services::i18n::StrId::kErrorStandbyFailed),
            state_.nowMs, 2500u);
        return false;
    }
    sleepRequested_ = true;
    sleepReason_ = reason;
    powerState_ = services::PowerState::kDeepSleep;
    return true;
}

services::DiagnosticsSnapshot AppRuntime::diagnosticsSnapshot(const char* buildVersion) const {
    services::DiagnosticsSnapshot snap{};
    snap.resetReason = resetReason_;
    snap.buildVersion = buildVersion ? buildVersion : "2.0.0-m2";
    snap.memory = sampleMemory(currentPhase());
    snap.lastError = lastError_;
    snap.lastErrorMs = lastErrorMs_;
    snap.commandQueueOverflows = commands_.overflowCount();
    snap.staleEventsDropped = staleEventsDropped_;
    snap.partialRefreshes = compositor_.partialRefreshCount();
    snap.fullRefreshes = compositor_.fullRefreshCount();
    snap.panelFailures = compositor_.flushFailureCount();
    snap.readingRunSeconds = readingRun_.activeSeconds();
    snap.readingRunPages = readingRun_.pagesTurned();
    return snap;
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

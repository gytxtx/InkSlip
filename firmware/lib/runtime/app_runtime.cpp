#include "app_runtime.h"
#include "config_store.h"
#include "display_time.h"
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

void AppRuntime::recordIndoorReading(bool ok, float tempC, float humiPct) {
    auto roundTenths = [](float c) -> int {
        return static_cast<int>(c >= 0.0f ? (c * 10.0f + 0.5f) : (c * 10.0f - 0.5f));
    };
    auto roundPct = [](float h) -> int {
        if (h < 0.0f) return 0;
        if (h > 100.0f) return 100;
        return static_cast<int>(h + 0.5f);
    };
    if (ok) {
        const bool wasValid = state_.indoorValid;
        const int prevT = roundTenths(state_.indoorTempC);
        const int prevH = roundPct(state_.indoorHumiPct);
        const bool hadRange = state_.indoorRange.hasData();
        const int prevMinT = hadRange ? roundTenths(state_.indoorRange.minTemp()) : 0;
        const int prevMaxT = hadRange ? roundTenths(state_.indoorRange.maxTemp()) : 0;

        state_.indoorConsecutiveFailures = 0u;
        state_.indoorTempC = tempC;
        state_.indoorHumiPct = humiPct;
        state_.indoorValid = true;

        uint16_t localDayKey = 0u;
        if (state_.timeValid) {
            const telemetry::DateTime local = services::localTime(config_, state_.utcSeconds);
            if (local.valid()) {
                localDayKey = static_cast<uint16_t>(
                    (static_cast<uint32_t>(local.year >= 2020u ? (local.year - 2020u) : 0u) * 372u) +
                    (static_cast<uint32_t>(local.month) * 31u) + local.day + 1u);
            }
        }
        state_.indoorRange.observe(localDayKey, tempC, humiPct);

        const int curT = roundTenths(tempC);
        const int curH = roundPct(humiPct);
        const int curMinT = roundTenths(state_.indoorRange.minTemp());
        const int curMaxT = roundTenths(state_.indoorRange.maxTemp());
        if (!wasValid || curT != prevT || curH != prevH || !hadRange ||
            curMinT != prevMinT || curMaxT != prevMaxT) {
            ++state_.indoorSampleGen;
        }
        return;
    }

    if (state_.indoorConsecutiveFailures < 255u) {
        ++state_.indoorConsecutiveFailures;
    }
    // Degrade to invalid after 3 consecutive failures (ADR-0029).
    if (state_.indoorConsecutiveFailures >= 3u) {
        if (state_.indoorValid) {
            state_.indoorValid = false;
            ++state_.indoorSampleGen;
            recordError(core::Status::Fail(core::ErrorCode::kIoError));
        } else if (state_.indoorConsecutiveFailures == 3u) {
            recordError(core::Status::Fail(core::ErrorCode::kIoError));
        }
    }
}

void AppRuntime::requestWeatherSync(bool manual) {
    if (hooks_.onRequestWeatherSync) {
        hooks_.onRequestWeatherSync(hooks_.userData, manual);
    }
}

void AppRuntime::notifyWeatherUpdated() {
    ++state_.weatherGen;
    syncSystemBar();
    compositor_.invalidate(compositor_.contentRect());
}

bool AppRuntime::screenSnapshot(const uint8_t*& data, size_t& bytes, uint16_t& width,
                                uint16_t& height) const {
    if (!hooks_.onScreenSnapshot) return false;
    return hooks_.onScreenSnapshot(hooks_.userData, data, bytes, width, height);
}

bool AppRuntime::reloadUiFont(bool retryFailed, bool force) {
    const char* path =
        config_.uiFontPath[0] ? config_.uiFontPath : vfs::kSystemDefaultFont;
    const uint32_t hash = core::fnv1a32(path);
    if (!force && uiFont_.attempted && uiFont_.pathHash == hash) {
        if (uiFont_.font.isOpen() || !retryFailed) return uiFont_.font.isOpen();
    }
    uiFont_.font.close();
    uiFont_.stream.close();
    uiFont_.attempted = true;
    uiFont_.pathHash = hash;
    if (!vfs_) return false;
    if (uiFont_.stream.open(*vfs_, path) && uiFont_.font.open(&uiFont_.stream)) {
        return true;
    }
    uiFont_.font.close();
    uiFont_.stream.close();
    return false;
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
    uiFont_.font.close();
    uiFont_.stream.close();
    uiFont_.pathHash = 0u;
    uiFont_.attempted = false;
    sleepRequested_ = false;
    powerState_ = services::PowerState::kActive;

    services::configInitDefaults(config_, false);
    loadedConfig_ = vfs_ && services::ConfigStore::load(*vfs_, config_);
    (void)reloadUiFont(true);
    if (vfs_) {
        vfs::VfsRecordStore weatherStore(*vfs_, vfs::kWeatherStatePath);
        (void)services::WeatherStore::load(weatherStore, state_.weather);
    }
    syncSdState();
    pendingApp_ = config_.lastApp;
    lastAppRetry_ = false;
    lastAppChangedMs_ = 0;
    lastInverted_ = config_.invertDisplayEnabled;
    autoTurn_.setIntervalSeconds(config_.autoTurnIntervalSeconds, 0);
    compositor_.scheduler().setFullCleanInterval(config_.fullCleanIntervalPages);
}

ScreenContext AppRuntime::makeContext() {
    return {state_, config_, commands_, compositor_, overlaySlot_,
            *vfs_, arena_, registry_, tasks_, readingRun_, autoTurn_, activeScreenGen_,
            sdStorage_, &AppRuntime::sampleDiagnosticsThunk, this};
}

void AppRuntime::sampleDiagnosticsThunk(void* self, services::DiagnosticsSnapshot& out) {
    if (self) out = static_cast<AppRuntime*>(self)->diagnosticsSnapshot();
}

void AppRuntime::syncSdState() {
    if (sdStorage_) {
        state_.sdMounted = sdStorage_->anyMounted();
        return;
    }
    if (!vfs_) {
        state_.sdMounted = false;
        return;
    }
    bool any = false;
    const size_t mounts = vfs_->mountCount();
    for (size_t i = 0u; i < mounts; ++i) {
        const char* prefix = vfs_->mountPrefixAt(i);
        if (prefix && vfs::isSdPartitionRoot(prefix) && vfs_->isMounted(prefix)) {
            any = true;
            break;
        }
    }
    state_.sdMounted = any;
}

void AppRuntime::setSdReadOnly(bool readOnly) {
    if (sdStorage_) {
        sdStorage_->setReadOnly(readOnly);
        return;
    }
    if (!vfs_) return;
    const size_t mounts = vfs_->mountCount();
    for (size_t i = 0u; i < mounts; ++i) {
        const char* prefix = vfs_->mountPrefixAt(i);
        if (prefix && vfs::isSdPartitionRoot(prefix)) {
            (void)vfs_->setReadOnly(prefix, readOnly);
        }
    }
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
    if (!vfs_) return;

    // Always put Launcher at bottom of stack if registered.
    if (const auto* launcher = registry_.find(core::AppId::kLauncher)) {
        (void)pushScreen(launcher->screen);
    }

    const auto mode = static_cast<services::StartupScreen>(config_.startupScreen);
    core::AppId target = core::AppId::kLauncher;
    if (mode == services::StartupScreen::kReader) target = core::AppId::kReader;
    if (mode == services::StartupScreen::kLast) target = static_cast<core::AppId>(config_.lastApp);
    const auto* mod = registry_.find(target);
    if (!mod || (mod->requiredCaps & state_.boardCaps) != mod->requiredCaps) return;
    switch (target) {
        case core::AppId::kReader:
            if (!vfs_ || !config_.lastBookPath[0] || !vfs_->exists(config_.lastBookPath)) break;
            std::snprintf(state_.pendingBookPath, sizeof(state_.pendingBookPath), "%s", config_.lastBookPath);
            if (pushScreen(mod->screen) && (!arena_.reader() || !arena_.reader()->doc.isOpen())) {
                (void)popScreen();
            }
            break;
        case core::AppId::kClock:
        case core::AppId::kWeather:
        case core::AppId::kFiles:
            (void)pushScreen(mod->screen);
            break;
        default: break;
    }
    syncSystemBar();
}

bool AppRuntime::saveLastApp() {
    if (config_.startupScreen != static_cast<uint8_t>(services::StartupScreen::kLast) ||
        pendingApp_ == config_.lastApp) return true;
    const auto previous = config_.lastApp;
    config_.lastApp = pendingApp_;
    if (vfs_ && services::ConfigStore::save(*vfs_, config_)) return true;
    config_.lastApp = previous;
    lastAppRetry_ = true; // Retry on sleep or the next change, never every tick.
    return false;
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
    if (closing->appId() == core::AppId::kTransfer && state_.transferActive) {
        finishTransferExit();
    }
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
    if (closing->appId() == core::AppId::kTransfer && state_.transferActive) {
        finishTransferExit();
    }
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
        if (closing->appId() == core::AppId::kTransfer && state_.transferActive) {
            finishTransferExit();
        }
    }
    if (IScreen* home = topScreen()) {
        notifyModuleActivate(home->appId());
        home->onResume(ctx);
    }
    syncScreenChrome(true);
}

void AppRuntime::finishTransferExit() {
    state_.transferActive = false;
    powerState_ = services::PowerState::kActive;
    setSdReadOnly(true);
    if (hooks_.onExitTransfer) hooks_.onExitTransfer(hooks_.userData);
}

void AppRuntime::syncScreenChrome(bool fullClean, bool invalidateScreen) {
    IScreen* top = topScreen();
    if (!top) return;
    const auto id = top->appId();
    if (config_.startupScreen == static_cast<uint8_t>(services::StartupScreen::kLast) &&
        (id == core::AppId::kClock || id == core::AppId::kWeather || id == core::AppId::kFiles ||
         (id == core::AppId::kReader && arena_.reader() && arena_.reader()->doc.isOpen())) &&
        pendingApp_ != static_cast<uint8_t>(id)) {
        pendingApp_ = static_cast<uint8_t>(id);
        lastAppChangedMs_ = state_.nowMs;
        lastAppRetry_ = false;
    }
    // ClockScreen schedules by elapsed minutes, independent of battery-only redraws.
    compositor_.scheduler().setFullCleanInterval(id == core::AppId::kClock ? UINT16_MAX
                                                                          : config_.fullCleanIntervalPages);
    // Launcher and Settings mostly redraw small focus/list rows. Their screen
    // transitions already request a clean refresh, so periodic clean refreshes
    // would only add flicker during ordinary navigation.
    const bool periodicClean = id != core::AppId::kLauncher && id != core::AppId::kSettings;
    compositor_.scheduler().setPeriodicFullCleanEnabled(periodicClean);
    compositor_.setSystemBarEnabled(top->wantsSystemBar());
    if (invalidateScreen) {
        compositor_.setScreen(top, fullClean);
    }
    syncSystemBar();
}

void AppRuntime::syncSystemBar() {
    IScreen* top = topScreen();
    if (top && !top->wantsSystemBar()) return;
    compositor::SystemBarState bar{};
    std::snprintf(bar.title, sizeof(bar.title), "%s", top ? top->barTitle() : "InkSlip");
    bar.battery = compositor::BatteryIndicator::from(config_.systemBarBatteryEnabled && state_.batteryValid,
                                                      state_.batteryPct, state_.batteryVolts, config_.batteryDisplay);
    bar.sdMounted = config_.systemBarSdEnabled && state_.sdMounted;
    if (config_.systemBarNetworkEnabled) {
        using compositor::NetworkStatus;
        if (state_.transferActive) {
            const auto* ws = arena_.transfer();
            bar.network = !ws || ws->staConnecting ? NetworkStatus::kConnecting
                           : ws->isApMode ? NetworkStatus::kAp : NetworkStatus::kSta;
        } else if (state_.weatherSync.state == services::WeatherSyncState::kSyncing) {
            bar.network = NetworkStatus::kConnecting;
        }
    }
    if (config_.systemBarClockEnabled && state_.timeValid && (!top || top->wantsSystemBarClock())) {
        services::formatTime(config_, state_.utcSeconds, bar.clockText);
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

bool AppRuntime::enterTransferMode() {
    if (state_.transferActive) return true;
    const auto* mod = registry_.find(core::AppId::kTransfer);
    if (!mod || !pushScreen(mod->screen, false)) return false;
    state_.transferActive = true;
    powerState_ = services::PowerState::kTransfer;
    setSdReadOnly(false);
    syncSystemBar();
    if (hooks_.onEnterTransfer) hooks_.onEnterTransfer(hooks_.userData);
    return true;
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
    syncSystemBar();
}

void AppRuntime::processCommands() {
    if (!vfs_) return;
    core::Command cmd{};
    while (commands_.pop(cmd)) {
        switch (cmd.type) {
            case core::CommandType::kPushApp:
                if (cmd.appId == core::AppId::kTransfer) {
                    (void)enterTransferMode();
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
                    if (pushScreen(rdr->screen, true) && arena_.reader() && arena_.reader()->doc.isOpen() &&
                        std::strcmp(config_.lastBookPath, cmd.text)) {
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
            case core::CommandType::kSetUtc: {
                const bool ok = syncUtcSeconds(cmd.utcSeconds);
                if (ok) {
                    state_.timeValid = true;
                    state_.utcSeconds = cmd.utcSeconds;
                    syncSystemBar();
                } else {
                    recordError(core::Status::Fail(core::ErrorCode::kIoError));
                }
                using namespace services::i18n;
                compositor_.showToast(tr(langFromConfig(config_.locale),
                                         ok ? StrId::kSettingsSynced : StrId::kSettingsSyncFailed),
                                      state_.nowMs, 2200u);
                break;
            }
            case core::CommandType::kSaveConfig:
                if (autoTurn_.intervalSeconds() != config_.autoTurnIntervalSeconds) {
                    autoTurn_.setIntervalSeconds(config_.autoTurnIntervalSeconds, state_.nowMs);
                    using namespace services::i18n;
                    const auto lang = langFromConfig(config_.locale);
                    char hint[40];
                    if (config_.autoTurnIntervalSeconds) {
                        std::snprintf(hint, sizeof(hint), tr(lang, StrId::kReaderTurnFmt),
                                      static_cast<unsigned>(config_.autoTurnIntervalSeconds));
                    } else {
                        std::snprintf(hint, sizeof(hint), "%s", tr(lang, StrId::kReaderAutoTurnStopped));
                    }
                    compositor_.showToast(hint, state_.nowMs, 1500u);
                }
                if (config_.startupScreen != static_cast<uint8_t>(services::StartupScreen::kLast)) {
                    pendingApp_ = config_.lastApp;
                }
                if (vfs_ && !services::ConfigStore::save(*vfs_, config_)) {
                    recordError(core::Status::Fail(core::ErrorCode::kIoError));
                    compositor_.showToast(
                        services::i18n::tr(services::i18n::langFromConfig(config_.locale),
                                           services::i18n::StrId::kErrorSaveFailed),
                        state_.nowMs, 2200u);
                }
                (void)reloadUiFont(true);
                if (hooks_.onConfigChanged) hooks_.onConfigChanged(hooks_.userData);
                syncScreenChrome(false, topScreen() && topScreen()->appId() == core::AppId::kTransfer);
                break;
            case core::CommandType::kResetConfig: {
                const auto lang = services::i18n::langFromConfig(config_.locale);
                services::ConfigStore::resetDefaults(config_, true);
                autoTurn_.reset();
                pendingApp_ = config_.lastApp;
                const bool saved = vfs_ && services::ConfigStore::save(*vfs_, config_);
                if (!saved) {
                    recordError(core::Status::Fail(core::ErrorCode::kIoError));
                    compositor_.showToast(services::i18n::tr(lang, services::i18n::StrId::kErrorSaveFailed),
                                          state_.nowMs, 2200u);
                } else {
                    compositor_.showToast(
                        services::i18n::tr(lang, services::i18n::StrId::kSettingsDefaultsRestored),
                        state_.nowMs, 2200u);
                }
                (void)reloadUiFont(true);
                if (hooks_.onConfigChanged) hooks_.onConfigChanged(hooks_.userData);
                syncScreenChrome(true);
                break;
            }
            case core::CommandType::kClearCache: {
                using namespace services::i18n;
                const auto lang = langFromConfig(config_.locale);
                char msg[64];
                bool ok = vfs_ != nullptr;
                size_t remaining = 1u;
                if (vfs_) {
                    (void)vfs_->clearDirectoryFiles(vfs::kPageIndexDir);
                    core::VfsDirEntry entry{};
                    remaining = vfs_->listDir(vfs::kPageIndexDir, &entry, 1u);
                }
                if (!ok || remaining > 0u) {
                    std::snprintf(msg, sizeof(msg), "%s", tr(lang, StrId::kSettingsCacheClearFailed));
                    compositor_.showToast(msg, state_.nowMs, 2200u);
                } else {
                    std::snprintf(msg, sizeof(msg), "%s", tr(lang, StrId::kSettingsCacheCleared));
                    compositor_.showToast(msg, state_.nowMs, 1800u);
                }
                break;
            }
            case core::CommandType::kEnterTransfer:
                (void)enterTransferMode();
                break;
            case core::CommandType::kExitTransfer:
                setSdReadOnly(true);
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
            case core::CommandType::kSyncWeather:
                requestWeatherSync(true);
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
    if (sdStorage_) syncSdState();

    compositor_.tick(nowMs);
    if (!lastAppRetry_ && !state_.transferActive && nowMs - lastAppChangedMs_ >= 5000u &&
        !saveLastApp()) {
        recordError(core::Status::Fail(core::ErrorCode::kIoError));
        compositor_.showToast(services::i18n::tr(services::i18n::langFromConfig(config_.locale),
                                                services::i18n::StrId::kErrorSaveFailed), nowMs, 2200u);
    }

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

        syncSystemBar();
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
    if (lastInverted_ != config_.invertDisplayEnabled) {
        lastInverted_ = config_.invertDisplayEnabled;
        compositor_.invalidateFull(true);
    }
    panel.setInverted(config_.invertDisplayEnabled);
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
    return services::computeIdlePowerPlan(policy, idleMs, config_.lowPowerIdleEnabled,
                                          state_.transferActive, tasks_.hasPendingWork(), keyDown);
}

bool AppRuntime::prepareForSleep(core::SleepReason reason) {
    return prepareShutdown(reason, false);
}

bool AppRuntime::prepareShutdown(core::SleepReason reason, bool clearScreen) {
    powerState_ = services::PowerState::kPreparingSleep;
    if (IScreen* top = topScreen()) {
        ScreenContext ctx = makeContext();
        const bool saved = top->persistBeforeModeChange(ctx) &&
                           (reason == core::SleepReason::kLowBattery || saveLastApp());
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
    setSdReadOnly(true);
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
    m.uiFontWorkspaceBytes = sizeof(UiFontWorkspace);
    return m;
}

}  // namespace runtime

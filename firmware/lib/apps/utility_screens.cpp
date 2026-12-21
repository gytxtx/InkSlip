#include "utility_screens.h"
#include "display_numerals.h"
#include "i18n_generated.h"
#include "icons.h"
#include "lunar_calendar.h"
#include "qr_code.h"
#include "system_bar.h"
#include "widgets.h"

#include <cstdio>

namespace apps {

namespace {
services::i18n::Lang activeLang(const services::Config* cfg) {
    return services::i18n::langFromConfig(cfg ? cfg->locale : 0u);
}

const char* localizedLunarFestival(services::i18n::Lang lang, services::LunarFestivalId fest) {
    using services::i18n::LunarFestival;
    switch (fest) {
        case services::LunarFestivalId::kEve:
            return services::i18n::lunarFestivalName(lang, LunarFestival::kEve);
        case services::LunarFestivalId::kSpring:
            return services::i18n::lunarFestivalName(lang, LunarFestival::kSpring);
        case services::LunarFestivalId::kLantern:
            return services::i18n::lunarFestivalName(lang, LunarFestival::kLantern);
        case services::LunarFestivalId::kDragonBoat:
            return services::i18n::lunarFestivalName(lang, LunarFestival::kDragonBoat);
        case services::LunarFestivalId::kQixi:
            return services::i18n::lunarFestivalName(lang, LunarFestival::kQixi);
        case services::LunarFestivalId::kMidAutumn:
            return services::i18n::lunarFestivalName(lang, LunarFestival::kMidAutumn);
        case services::LunarFestivalId::kDoubleNinth:
            return services::i18n::lunarFestivalName(lang, LunarFestival::kDoubleNinth);
        default:
            return nullptr;
    }
}
}  // namespace

// --- ClockScreen ---
const char* ClockScreen::barTitle() const {
    return services::i18n::tr(activeLang(config_), services::i18n::StrId::kClockTitle);
}

void ClockScreen::onEnter(runtime::ScreenContext& ctx) {
    state_ = &ctx.state;
    config_ = &ctx.config;
}

void ClockScreen::onEvent(const core::Event& ev, runtime::ScreenContext& ctx) {
    state_ = &ctx.state;
    config_ = &ctx.config;
    if (ev.type == core::EventType::kTick) {
        const uint32_t minute = ctx.state.utcSeconds / 60u;
        if (minute != lastMinute_) {
            lastMinute_ = minute;
            ctx.compositor.invalidate(ctx.compositor.contentRect());
        }
    } else if (ev.type == core::EventType::kAction) {
        if (ev.data.action == core::Action::kBack) {
            ctx.commands.push(core::Command::simple(core::CommandType::kPopScreen));
        } else if (ev.data.action == core::Action::kConfirm) {
            ctx.commands.push(core::Command::simple(core::CommandType::kFullRefresh));
        }
    }
}

void ClockScreen::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                         core::Rect viewport, core::Rect /*damage*/) {
    const auto lang = activeLang(config_);
    using services::i18n::StrId;
    using services::i18n::tr;
    const core::Rect content{0, compositor::SystemBar::kHeight, viewport.w,
                             static_cast<int16_t>(viewport.h - compositor::SystemBar::kHeight)};
    char timeStr[8] = "--:--";
    char dateStr[48]{};
    std::snprintf(dateStr, sizeof(dateStr), "%s", tr(lang, StrId::kClockTimeNotSynced));
    char lunarStr[32] = "";

    if (state_ && state_->timeValid) {
        const int16_t tzMin = config_ ? config_->utcOffsetMinutes : 0;
        const uint32_t localSec = static_cast<uint32_t>(
            static_cast<int64_t>(state_->utcSeconds) + static_cast<int64_t>(tzMin) * 60);
        const telemetry::DateTime dt = telemetry::DateTime::fromSeconds(localSec);
        std::snprintf(timeStr, sizeof(timeStr), "%02u:%02u",
                      static_cast<unsigned>(dt.hour), static_cast<unsigned>(dt.minute));
        const char* wd = services::i18n::weekdayName(lang, dt.weekday());
        std::snprintf(dateStr, sizeof(dateStr), "%04u-%02u-%02u %s",
                      static_cast<unsigned>(dt.year), static_cast<unsigned>(dt.month),
                      static_cast<unsigned>(dt.day), wd);
        if (services::i18n::localeShowLunar(lang)) {
            const services::LunarDate ld = services::gregorianToLunar(dt);
            if (ld.valid) {
                const services::LunarFestivalId fest = services::lunarFestivalOf(ld);
                services::formatLunarWith(
                    ld, lunarStr, sizeof(lunarStr),
                    services::i18n::lunarLeapPrefix(lang),
                    localizedLunarFestival(lang, fest),
                    services::i18n::lunarMonthName(lang, ld.month),
                    services::i18n::lunarDayName(lang, ld.day));
            }
        }
    }

    const uint16_t numW = gfx::measureDisplayNumerals(timeStr, gfx::DisplayNumeralSize::kLarge);
    const int16_t nx = static_cast<int16_t>(content.x + (content.w - static_cast<int16_t>(numW)) / 2);
    const int16_t ny = static_cast<int16_t>(content.y + content.h / 2 - 26);
    gfx::drawDisplayNumerals(canvas, nx, ny, timeStr, gfx::DisplayNumeralSize::kLarge, true);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    char sub[88];
    if (lunarStr[0]) {
        std::snprintf(sub, sizeof(sub), "%s  %s", dateStr, lunarStr);
    } else {
        std::snprintf(sub, sizeof(sub), "%s", dateStr);
    }
    font.drawTextCentered(canvas, 4, static_cast<int16_t>(ny + 40),
                          static_cast<uint16_t>(viewport.w - 8), sub, true);

    if (state_ && state_->indoorValid) {
        char env[48];
        std::snprintf(env, sizeof(env), "%s %.1fC  %.0f%%",
                      tr(lang, StrId::kClockIndoor),
                      static_cast<double>(state_->indoorTempC),
                      static_cast<double>(state_->indoorHumiPct));
        font.drawTextCentered(canvas, 4, static_cast<int16_t>(viewport.h - 16),
                              static_cast<uint16_t>(viewport.w - 8), env, true);
    }
    font.setTargetPixelSize(prevPx);
}

// --- WeatherScreen ---
const char* WeatherScreen::barTitle() const {
    return services::i18n::tr(activeLang(config_), services::i18n::StrId::kWeatherTitle);
}

void WeatherScreen::onEnter(runtime::ScreenContext& ctx) {
    state_ = &ctx.state;
    config_ = &ctx.config;
}

void WeatherScreen::onEvent(const core::Event& ev, runtime::ScreenContext& ctx) {
    state_ = &ctx.state;
    config_ = &ctx.config;
    if (ev.type == core::EventType::kAction && ev.data.action == core::Action::kBack) {
        ctx.commands.push(core::Command::simple(core::CommandType::kPopScreen));
    }
}

void WeatherScreen::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                           core::Rect viewport, core::Rect /*damage*/) {
    const auto lang = activeLang(config_);
    using services::i18n::StrId;
    using services::i18n::tr;
    const core::Rect content{0, compositor::SystemBar::kHeight, viewport.w,
                             static_cast<int16_t>(viewport.h - compositor::SystemBar::kHeight)};
    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);

    if (!state_ || !state_->weather.hasData()) {
        font.drawTextCentered(canvas, 8, static_cast<int16_t>(content.y + content.h / 2 - 12),
                              static_cast<uint16_t>(viewport.w - 16),
                              tr(lang, StrId::kWeatherNoData), true);
        font.drawTextCentered(canvas, 8, static_cast<int16_t>(content.y + content.h / 2 + 6),
                              static_cast<uint16_t>(viewport.w - 16),
                              tr(lang, StrId::kWeatherSyncHint), true);
        font.setTargetPixelSize(prevPx);
        return;
    }

    const auto& w = state_->weather;
    const uint8_t* icon = gfx::icons::kSun24;
    switch (static_cast<services::WeatherCondCode>(w.condCode)) {
        case services::WeatherCondCode::kCloudy:
        case services::WeatherCondCode::kOvercast:
            icon = gfx::icons::kCloud24;
            break;
        case services::WeatherCondCode::kRain:
        case services::WeatherCondCode::kDrizzle:
        case services::WeatherCondCode::kHeavyRain:
        case services::WeatherCondCode::kShowers:
            icon = gfx::icons::kCloudRain24;
            break;
        case services::WeatherCondCode::kSnow:
        case services::WeatherCondCode::kSnowShowers:
            icon = gfx::icons::kCloudSnow24;
            break;
        case services::WeatherCondCode::kStorm:
            icon = gfx::icons::kCloudLightning24;
            break;
        case services::WeatherCondCode::kWindy:
            icon = gfx::icons::kWind24;
            break;
        default:
            break;
    }

    canvas.drawBitmap1BppProgmem(12, static_cast<int16_t>(content.y + 10), icon, 24, 24, true);
    const char* condOverride = w.condCode != 0u
                                   ? services::i18n::weatherConditionName(lang, w.condCode)
                                   : nullptr;
    char detail[80];
    services::WeatherStore::formatDetail(w, detail, sizeof(detail), false,
                                         (condOverride && condOverride[0]) ? condOverride : nullptr);
    font.drawTextEllipsis(canvas, 44, static_cast<int16_t>(content.y + 16),
                          static_cast<uint16_t>(viewport.w - 52), detail, true);

    // 3-day forecast strip
    if (w.forecastCount > 0u) {
        const int16_t colW = static_cast<int16_t>((viewport.w - 16) / w.forecastCount);
        const int16_t rowY = static_cast<int16_t>(content.y + 46);
        for (uint8_t i = 0; i < w.forecastCount; ++i) {
            const int16_t cx = static_cast<int16_t>(8 + i * colW);
            const char* dayLbl = w.dayLabelSlots[i] != 0u
                                     ? services::i18n::weatherDaySlotName(lang, w.dayLabelSlots[i])
                                     : w.days[i].label;
            if (!dayLbl || !dayLbl[0]) dayLbl = w.days[i].label;
            char dayLine[32];
            std::snprintf(dayLine, sizeof(dayLine), "%s  %d/%dC", dayLbl,
                          static_cast<int>(w.days[i].lowC), static_cast<int>(w.days[i].highC));
            font.drawTextEllipsis(canvas, cx, rowY, static_cast<uint16_t>(colW - 4), dayLine, true);
        }
    }
    font.setTargetPixelSize(prevPx);
}

// --- TransferScreen ---
const char* TransferScreen::barTitle() const {
    return services::i18n::tr(activeLang(config_), services::i18n::StrId::kTransferTitle);
}

runtime::TransferWorkspace* TransferScreen::workspace() const {
    return arenaRef_ ? arenaRef_->resolve(wsHandle_) : nullptr;
}

void TransferScreen::onEnter(runtime::ScreenContext& ctx) {
    config_ = &ctx.config;
    arenaRef_ = &ctx.arena;
    runtime::TransferWorkspace* ws = ctx.arena.acquireTransfer(core::AppId::kTransfer, &wsHandle_);
    if (ws && ws->pairingPin[0] == '\0') {
        std::snprintf(ws->apSsid, sizeof(ws->apSsid), "InkSlip-AP");
        std::snprintf(ws->url, sizeof(ws->url), "http://192.168.4.1");
        std::snprintf(ws->pairingPin, sizeof(ws->pairingPin), "000000");
        ws->isApMode = true;
    }
    showWifiQr_ = false;
}

void TransferScreen::onSuspend(runtime::ScreenContext& ctx) {
    (void)ctx.arena.release(wsHandle_);
    arenaRef_ = nullptr;
}

void TransferScreen::onResume(runtime::ScreenContext& ctx) {
    onEnter(ctx);
}

void TransferScreen::onExit(runtime::ScreenContext& ctx) {
    (void)ctx.arena.release(wsHandle_);
    arenaRef_ = nullptr;
}

void TransferScreen::onEvent(const core::Event& ev, runtime::ScreenContext& ctx) {
    config_ = &ctx.config;
    if (ev.type != core::EventType::kAction) return;
    runtime::TransferWorkspace* ws = workspace();
    if (ev.data.action == core::Action::kNext || ev.data.action == core::Action::kPrev) {
        if (ws && ws->isApMode) {
            showWifiQr_ = !showWifiQr_;
            ctx.compositor.invalidate(ctx.compositor.contentRect());
        }
    } else if (ev.data.action == core::Action::kBack) {
        ctx.commands.push(core::Command::simple(core::CommandType::kExitTransfer));
    }
}

void TransferScreen::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                            core::Rect viewport, core::Rect /*damage*/) {
    const auto lang = activeLang(config_);
    using services::i18n::StrId;
    using services::i18n::tr;
    const core::Rect content{0, compositor::SystemBar::kHeight, viewport.w,
                             static_cast<int16_t>(viewport.h - compositor::SystemBar::kHeight - 16)};
    const int16_t qrW = content.h < content.w / 2 ? content.h : static_cast<int16_t>(content.w / 2);
    const core::Rect qrArea{4, content.y, qrW, content.h};

    if (const runtime::TransferWorkspace* ws = workspace()) {
        char buf[96];
        if (showWifiQr_ && ws->isApMode) {
            gfx::QrCode::formatWifiPayload(ws->apSsid, ws->apPass, buf, sizeof(buf));
        } else {
            std::snprintf(buf, sizeof(buf), "%s", ws->url);
        }
        uikit::drawQrCard(canvas, font, qrArea, buf);

        const int16_t infoX = static_cast<int16_t>(qrArea.right() + 8);
        const uint16_t infoW = static_cast<uint16_t>(viewport.w - infoX - 6);
        const uint8_t prevPx = font.pixelSize();
        font.setTargetPixelSize(12);
        std::snprintf(buf, sizeof(buf), "%s: %s",
                      tr(lang, ws->isApMode ? StrId::kTransferApLabel : StrId::kTransferLanLabel),
                      ws->isApMode ? ws->apSsid : ws->staIp);
        font.drawTextEllipsis(canvas, infoX, static_cast<int16_t>(content.y + 8), infoW, buf, true);
        font.drawTextEllipsis(canvas, infoX, static_cast<int16_t>(content.y + 26), infoW, ws->url, true);
        std::snprintf(buf, sizeof(buf), "%s: %s", tr(lang, StrId::kTransferPinLabel), ws->pairingPin);
        font.drawTextEllipsis(canvas, infoX, static_cast<int16_t>(content.y + 46), infoW, buf, true);
        font.setTargetPixelSize(prevPx);
    }

    uikit::drawKeyHintBar(canvas, font, {0, static_cast<int16_t>(viewport.h - 16), viewport.w, 16},
                          tr(lang, StrId::kTransferSwitchHint));
}

// --- SettingsScreen ---
const char* SettingsScreen::barTitle() const {
    return services::i18n::tr(activeLang(cfg_), services::i18n::StrId::kSettingsTitle);
}

void SettingsScreen::onEnter(runtime::ScreenContext& ctx) {
    cfg_ = &ctx.config;
    autoTurn_ = &ctx.autoTurn;
    syncList(ctx.compositor.viewport());
}

void SettingsScreen::onResume(runtime::ScreenContext& ctx) {
    cfg_ = &ctx.config;
    autoTurn_ = &ctx.autoTurn;
    syncList(ctx.compositor.viewport());
}

void SettingsScreen::syncList(core::Rect viewport) {
    lastViewport_ = viewport;
    const int16_t top = compositor::SystemBar::kHeight;
    list_.configure({0, top, viewport.w, static_cast<int16_t>(viewport.h - top - 16)}, kItemCount, 20);
}

void SettingsScreen::onEvent(const core::Event& ev, runtime::ScreenContext& ctx) {
    cfg_ = &ctx.config;
    autoTurn_ = &ctx.autoTurn;
    const auto lang = activeLang(cfg_);
    using services::i18n::StrId;
    using services::i18n::tr;

    if (ev.type == core::EventType::kDialogResult) {
        if (!ev.data.dialog.accepted) return;
        const int16_t v = ev.data.dialog.value;
        switch (ev.data.dialog.requestId) {
            case kDlgLanguage:
                if (v >= 0 && v < static_cast<int16_t>(services::i18n::Lang::kCount)) {
                    ctx.config.locale = static_cast<uint8_t>(v);
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                }
                break;
            case kDlgFontSize:
                if (v >= 0 && static_cast<size_t>(v) < services::kReaderFontSizeCount) {
                    ctx.config.fontPixelSize = services::kReaderFontSizes[v];
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                }
                break;
            case kDlgStandby:
                if (v >= 0 && v <= 3) {
                    ctx.config.standbyMode = static_cast<uint8_t>(v);
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                }
                break;
            case kDlgAutoSleep:
                ctx.config.autoSleepMinutes = static_cast<uint16_t>(v >= 0 ? v : 0);
                ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                break;
            case kDlgAutoTurn:
                if (v >= 0 && static_cast<size_t>(v) < services::AutoTurnController::kPresetCount) {
                    ctx.autoTurn.setIntervalSeconds(services::AutoTurnController::kPresets[v],
                                                    ctx.state.nowMs);
                    ctx.compositor.invalidate(ctx.compositor.contentRect());
                }
                break;
            case kDlgReset:
                ctx.commands.push(core::Command::simple(core::CommandType::kResetConfig));
                ctx.commands.push(core::Command::toast(tr(lang, StrId::kSettingsDefaultsRestored)));
                break;
            case kDlgStorageClear:
                ctx.commands.push(core::Command::simple(core::CommandType::kStorageClear));
                break;
            default:
                break;
        }
        return;
    }

    if (ev.type != core::EventType::kAction) return;
    switch (ev.data.action) {
        case core::Action::kPrev: {
            const auto d = list_.moveFocus(-1);
            if (d.changed) ctx.compositor.invalidate(d.damage);
            break;
        }
        case core::Action::kNext: {
            const auto d = list_.moveFocus(1);
            if (d.changed) ctx.compositor.invalidate(d.damage);
            break;
        }
        case core::Action::kConfirm:
            switch (list_.selected()) {
                case 0: {  // Language
                    const uint8_t count = static_cast<uint8_t>(services::i18n::Lang::kCount);
                    const char* langs[4]{};
                    for (uint8_t i = 0; i < count && i < 4u; ++i) {
                        langs[i] = services::i18n::localeNativeName(static_cast<services::i18n::Lang>(i));
                    }
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgLanguage, tr(lang, StrId::kSettingsLanguage), langs, count,
                        ctx.config.locale < count ? ctx.config.locale : 0u));
                    break;
                }
                case 1: {  // Font Size
                    const char* sizes[] = {"12px", "14px", "16px", "18px", "20px", "24px"};
                    uint8_t cur = 0;
                    for (uint8_t i = 0; i < services::kReaderFontSizeCount; ++i) {
                        if (services::kReaderFontSizes[i] == ctx.config.fontPixelSize) cur = i;
                    }
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgFontSize, tr(lang, StrId::kSettingsFontSize), sizes, 6u, cur));
                    break;
                }
                case 2:  // Orientation
                    ctx.config.orientation = ctx.config.orientation == 0u ? 1u : 0u;
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                    break;
                case 3:  // System Bar
                    ctx.config.showSystemBar = !ctx.config.showSystemBar;
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                    break;
                case 4:  // Invert Display
                    ctx.config.invertDisplay = !ctx.config.invertDisplay;
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                    break;
                case 5: {  // Standby Mode
                    const char* modes[] = {
                        tr(lang, StrId::kSettingsStandbyCard),
                        tr(lang, StrId::kSettingsStandbyFreeze),
                        tr(lang, StrId::kSettingsStandbyMemo),
                        tr(lang, StrId::kSettingsStandbyWallpaper),
                    };
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgStandby, tr(lang, StrId::kSettingsStandbyMode), modes, 4u, ctx.config.standbyMode));
                    break;
                }
                case 6:  // Auto Sleep
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::StepperDialog>(
                        kDlgAutoSleep, tr(lang, StrId::kSettingsAutoSleep),
                        static_cast<int16_t>(ctx.config.autoSleepMinutes), 0, 120, 5, "min"));
                    break;
                case 7: {  // Auto Turn
                    char optBuf[services::AutoTurnController::kPresetCount][16]{};
                    const char* opts[services::AutoTurnController::kPresetCount]{};
                    uint8_t cur = 0u;
                    const uint16_t curSec = ctx.autoTurn.intervalSeconds();
                    for (size_t i = 0; i < services::AutoTurnController::kPresetCount; ++i) {
                        const uint16_t sec = services::AutoTurnController::kPresets[i];
                        if (sec == 0u) {
                            std::snprintf(optBuf[i], sizeof(optBuf[i]), "%s", tr(lang, StrId::kCommonOff));
                        } else {
                            std::snprintf(optBuf[i], sizeof(optBuf[i]), tr(lang, StrId::kCommonSecondsFmt),
                                          static_cast<unsigned>(sec));
                        }
                        opts[i] = optBuf[i];
                        if (sec == curSec) cur = static_cast<uint8_t>(i);
                    }
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgAutoTurn, tr(lang, StrId::kSettingsAutoTurn), opts,
                        static_cast<uint8_t>(services::AutoTurnController::kPresetCount), cur));
                    break;
                }
                case 8:  // Clear Cache
                    ctx.commands.push(core::Command::simple(core::CommandType::kClearCache));
                    break;
                case 9:  // Storage Clear
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::ConfirmDialog>(
                        kDlgStorageClear, tr(lang, StrId::kSettingsStorageClearTitle),
                        tr(lang, StrId::kSettingsStorageClearMsg),
                        tr(lang, StrId::kCommonCancel), tr(lang, StrId::kSettingsStorageClearOk), false));
                    break;
                case 10:  // Reset Defaults
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::ConfirmDialog>(
                        kDlgReset, tr(lang, StrId::kSettingsResetTitle), tr(lang, StrId::kSettingsResetMsg),
                        tr(lang, StrId::kCommonCancel), tr(lang, StrId::kSettingsResetOk), false));
                    break;
            }
            break;
        case core::Action::kBack:
            ctx.commands.push(core::Command::simple(core::CommandType::kPopScreen));
            break;
        default:
            break;
    }
}

void SettingsScreen::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                            core::Rect viewport, core::Rect damage) {
    if (viewport != lastViewport_) syncList(viewport);
    const auto lang = activeLang(cfg_);
    using services::i18n::StrId;
    using services::i18n::tr;
    char valBuf[24] = {};
    list_.render(canvas, font, damage, [&](uint16_t idx) -> uikit::ListItemView {
        valBuf[0] = '\0';
        switch (idx) {
            case 0:
                return {tr(lang, StrId::kSettingsLanguage), services::i18n::localeNativeName(lang),
                        gfx::icons::kInfo16};
            case 1:
                std::snprintf(valBuf, sizeof(valBuf), tr(lang, StrId::kCommonFontSizeFmt),
                              static_cast<unsigned>(cfg_ ? cfg_->fontPixelSize : 12u));
                return {tr(lang, StrId::kSettingsFontSize), valBuf, gfx::icons::kType16};
            case 2:
                return {tr(lang, StrId::kSettingsOrientation),
                        (cfg_ && cfg_->orientation == 1u) ? tr(lang, StrId::kSettingsOrientPort)
                                                          : tr(lang, StrId::kSettingsOrientLand),
                        gfx::icons::kRotateCcw16};
            case 3:
                return {tr(lang, StrId::kSettingsSystemBar),
                        (cfg_ && cfg_->showSystemBar) ? tr(lang, StrId::kCommonOn) : tr(lang, StrId::kCommonOff),
                        gfx::icons::kList16};
            case 4:
                return {tr(lang, StrId::kSettingsInvertDisplay),
                        (cfg_ && cfg_->invertDisplay) ? tr(lang, StrId::kCommonOn) : tr(lang, StrId::kCommonOff),
                        gfx::icons::kMoon16};
            case 5: {
                const StrId modeIds[4] = {
                    StrId::kSettingsStandbyCard, StrId::kSettingsStandbyFreeze,
                    StrId::kSettingsStandbyMemo, StrId::kSettingsStandbyWallpaper,
                };
                const uint8_t m = (cfg_ && cfg_->standbyMode < 4u) ? cfg_->standbyMode : 0u;
                return {tr(lang, StrId::kSettingsStandbyMode), tr(lang, modeIds[m]), gfx::icons::kPower16};
            }
            case 6: {
                const uint16_t mins = cfg_ ? cfg_->autoSleepMinutes : 10u;
                if (mins == 0u) {
                    return {tr(lang, StrId::kSettingsAutoSleep), tr(lang, StrId::kCommonOff), gfx::icons::kClock16};
                }
                std::snprintf(valBuf, sizeof(valBuf), tr(lang, StrId::kCommonMinutesFmt),
                              static_cast<unsigned>(mins));
                return {tr(lang, StrId::kSettingsAutoSleep), valBuf, gfx::icons::kClock16};
            }
            case 7: {
                const uint16_t sec = autoTurn_ ? autoTurn_->intervalSeconds() : 0u;
                if (sec == 0u) {
                    return {tr(lang, StrId::kSettingsAutoTurn), tr(lang, StrId::kCommonOff), gfx::icons::kClock16};
                }
                std::snprintf(valBuf, sizeof(valBuf), tr(lang, StrId::kCommonSecondsFmt),
                              static_cast<unsigned>(sec));
                return {tr(lang, StrId::kSettingsAutoTurn), valBuf, gfx::icons::kClock16};
            }
            case 8:
                return {tr(lang, StrId::kSettingsClearCache), "/var/cache", gfx::icons::kTrash16};
            case 9:
                return {tr(lang, StrId::kSettingsStorageClear), tr(lang, StrId::kCommonRun), gfx::icons::kInfo16};
            default:
                return {tr(lang, StrId::kSettingsResetConfig), nullptr, gfx::icons::kRotateCcw16};
        }
    });
    uikit::drawKeyHintBar(canvas, font, {0, static_cast<int16_t>(viewport.h - 16), viewport.w, 16},
                          tr(lang, StrId::kSettingsHint));
}

}  // namespace apps

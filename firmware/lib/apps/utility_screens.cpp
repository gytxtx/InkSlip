#include "utility_screens.h"
#include "display_numerals.h"
#include "icons.h"
#include "lunar_calendar.h"
#include "qr_code.h"
#include "system_bar.h"
#include "widgets.h"

#include <cstdio>

namespace apps {

// --- ClockScreen ---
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
    const core::Rect content{0, compositor::SystemBar::kHeight, viewport.w,
                             static_cast<int16_t>(viewport.h - compositor::SystemBar::kHeight)};
    char timeStr[8] = "--:--";
    char dateStr[48] = "Time not synced";
    char lunarStr[32] = "";

    if (state_ && state_->timeValid) {
        const int16_t tzMin = config_ ? config_->utcOffsetMinutes : 0;
        const uint32_t localSec = static_cast<uint32_t>(
            static_cast<int64_t>(state_->utcSeconds) + static_cast<int64_t>(tzMin) * 60);
        const telemetry::DateTime dt = telemetry::DateTime::fromSeconds(localSec);
        std::snprintf(timeStr, sizeof(timeStr), "%02u:%02u",
                      static_cast<unsigned>(dt.hour), static_cast<unsigned>(dt.minute));
        std::snprintf(dateStr, sizeof(dateStr), "%04u-%02u-%02u",
                      static_cast<unsigned>(dt.year), static_cast<unsigned>(dt.month),
                      static_cast<unsigned>(dt.day));
        const services::LunarDate ld = services::gregorianToLunar(dt);
        if (ld.valid) {
            services::formatLunar(ld, lunarStr, sizeof(lunarStr),
                                  config_ && config_->locale == static_cast<uint8_t>(services::LocaleId::kEn));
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
        std::snprintf(env, sizeof(env), "Indoor %.1fC  %.0f%%",
                      static_cast<double>(state_->indoorTempC),
                      static_cast<double>(state_->indoorHumiPct));
        font.drawTextCentered(canvas, 4, static_cast<int16_t>(viewport.h - 16),
                              static_cast<uint16_t>(viewport.w - 8), env, true);
    }
    font.setTargetPixelSize(prevPx);
}

// --- WeatherScreen ---
void WeatherScreen::onEnter(runtime::ScreenContext& ctx) {
    state_ = &ctx.state;
}

void WeatherScreen::onEvent(const core::Event& ev, runtime::ScreenContext& ctx) {
    state_ = &ctx.state;
    if (ev.type == core::EventType::kAction && ev.data.action == core::Action::kBack) {
        ctx.commands.push(core::Command::simple(core::CommandType::kPopScreen));
    }
}

void WeatherScreen::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                           core::Rect viewport, core::Rect /*damage*/) {
    const core::Rect content{0, compositor::SystemBar::kHeight, viewport.w,
                             static_cast<int16_t>(viewport.h - compositor::SystemBar::kHeight)};
    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);

    if (!state_ || !state_->weather.hasData()) {
        font.drawTextCentered(canvas, 8, static_cast<int16_t>(content.y + content.h / 2 - 12),
                              static_cast<uint16_t>(viewport.w - 16),
                              "No weather data", true);
        font.drawTextCentered(canvas, 8, static_cast<int16_t>(content.y + content.h / 2 + 6),
                              static_cast<uint16_t>(viewport.w - 16),
                              "Push via Web Console /api/weather", true);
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
    char detail[80];
    services::WeatherStore::formatDetail(w, detail, sizeof(detail));
    font.drawTextEllipsis(canvas, 44, static_cast<int16_t>(content.y + 16),
                          static_cast<uint16_t>(viewport.w - 52), detail, true);

    // 3-day forecast strip
    if (w.forecastCount > 0u) {
        const int16_t colW = static_cast<int16_t>((viewport.w - 16) / w.forecastCount);
        const int16_t rowY = static_cast<int16_t>(content.y + 46);
        for (uint8_t i = 0; i < w.forecastCount; ++i) {
            const int16_t cx = static_cast<int16_t>(8 + i * colW);
            char dayLine[32];
            std::snprintf(dayLine, sizeof(dayLine), "%s  %d/%dC", w.days[i].label,
                          static_cast<int>(w.days[i].lowC), static_cast<int>(w.days[i].highC));
            font.drawTextEllipsis(canvas, cx, rowY, static_cast<uint16_t>(colW - 4), dayLine, true);
        }
    }
    font.setTargetPixelSize(prevPx);
}

// --- TransferScreen ---
runtime::TransferWorkspace* TransferScreen::workspace() const {
    return arenaRef_ ? arenaRef_->resolve(wsHandle_) : nullptr;
}

void TransferScreen::onEnter(runtime::ScreenContext& ctx) {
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
    const core::Rect content{0, compositor::SystemBar::kHeight, viewport.w,
                             static_cast<int16_t>(viewport.h - compositor::SystemBar::kHeight - 16)};
    const int16_t qrW = content.h < content.w / 2 ? content.h : static_cast<int16_t>(content.w / 2);
    const core::Rect qrArea{4, content.y, qrW, content.h};

    if (const runtime::TransferWorkspace* ws = workspace()) {
        char qrPayload[96];
        if (showWifiQr_ && ws->isApMode) {
            gfx::QrCode::formatWifiPayload(ws->apSsid, "", qrPayload, sizeof(qrPayload));
        } else {
            std::snprintf(qrPayload, sizeof(qrPayload), "%s", ws->url);
        }
        uikit::drawQrCard(canvas, font, qrArea, qrPayload);

        const int16_t infoX = static_cast<int16_t>(qrArea.right() + 8);
        const uint16_t infoW = static_cast<uint16_t>(viewport.w - infoX - 6);
        const uint8_t prevPx = font.pixelSize();
        font.setTargetPixelSize(12);
        char line[64];
        std::snprintf(line, sizeof(line), "%s: %s", ws->isApMode ? "AP" : "LAN",
                      ws->isApMode ? ws->apSsid : ws->staIp);
        font.drawTextEllipsis(canvas, infoX, static_cast<int16_t>(content.y + 8), infoW, line, true);
        font.drawTextEllipsis(canvas, infoX, static_cast<int16_t>(content.y + 26), infoW, ws->url, true);
        std::snprintf(line, sizeof(line), "PIN: %s", ws->pairingPin);
        font.drawTextEllipsis(canvas, infoX, static_cast<int16_t>(content.y + 46), infoW, line, true);
        font.setTargetPixelSize(prevPx);
    }

    uikit::drawKeyHintBar(canvas, font, {0, static_cast<int16_t>(viewport.h - 16), viewport.w, 16},
                          "Short: QR  Long Back: Stop");
}

// --- SettingsScreen ---
void SettingsScreen::onEnter(runtime::ScreenContext& ctx) {
    cfg_ = &ctx.config;
    syncList(ctx.compositor.viewport());
}

void SettingsScreen::onResume(runtime::ScreenContext& ctx) {
    cfg_ = &ctx.config;
    syncList(ctx.compositor.viewport());
}

void SettingsScreen::syncList(core::Rect viewport) {
    lastViewport_ = viewport;
    const int16_t top = compositor::SystemBar::kHeight;
    list_.configure({0, top, viewport.w, static_cast<int16_t>(viewport.h - top - 16)}, kItemCount, 20);
}

void SettingsScreen::onEvent(const core::Event& ev, runtime::ScreenContext& ctx) {
    cfg_ = &ctx.config;
    if (ev.type == core::EventType::kDialogResult) {
        if (!ev.data.dialog.accepted) return;
        const int16_t v = ev.data.dialog.value;
        switch (ev.data.dialog.requestId) {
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
            case kDlgReset:
                ctx.commands.push(core::Command::simple(core::CommandType::kResetConfig));
                ctx.commands.push(core::Command::toast("Defaults restored"));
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
                case 0: {
                    const char* sizes[] = {"12px", "14px", "16px", "18px", "20px", "24px"};
                    uint8_t cur = 0;
                    for (uint8_t i = 0; i < services::kReaderFontSizeCount; ++i) {
                        if (services::kReaderFontSizes[i] == ctx.config.fontPixelSize) cur = i;
                    }
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgFontSize, "Font Size", sizes, 6u, cur));
                    break;
                }
                case 1:
                    ctx.config.orientation = ctx.config.orientation == 0u ? 1u : 0u;
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                    break;
                case 2:
                    ctx.config.showSystemBar = !ctx.config.showSystemBar;
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                    break;
                case 3:
                    ctx.config.invertDisplay = !ctx.config.invertDisplay;
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                    break;
                case 4: {
                    const char* modes[] = {"Progress Card", "Freeze Page", "Memo Slip", "Wallpaper"};
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgStandby, "Standby Mode", modes, 4u, ctx.config.standbyMode));
                    break;
                }
                case 5:
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::StepperDialog>(
                        kDlgAutoSleep, "Auto Sleep", static_cast<int16_t>(ctx.config.autoSleepMinutes),
                        0, 120, 5, "min"));
                    break;
                case 6:
                    ctx.commands.push(core::Command::simple(core::CommandType::kClearCache));
                    break;
                case 7:
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::ConfirmDialog>(
                        kDlgStorageClear, "Storage Clear", "Clear screen to white for storage?",
                        "Cancel", "Clear", false));
                    break;
                case 8:
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::ConfirmDialog>(
                        kDlgReset, "Reset Defaults", "Reset all reading & display settings?",
                        "Cancel", "Reset", false));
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
    char valBuf[20] = {};
    list_.render(canvas, font, damage, [&](uint16_t idx) -> uikit::ListItemView {
        valBuf[0] = '\0';
        switch (idx) {
            case 0:
                std::snprintf(valBuf, sizeof(valBuf), "%upx", cfg_ ? cfg_->fontPixelSize : 12u);
                return {"Font Size", valBuf, gfx::icons::kType16};
            case 1:
                return {"Orientation", (cfg_ && cfg_->orientation == 1u) ? "Portrait" : "Landscape",
                        gfx::icons::kRotateCcw16};
            case 2:
                return {"System Bar", (cfg_ && cfg_->showSystemBar) ? "On" : "Off", gfx::icons::kList16};
            case 3:
                return {"Invert Display", (cfg_ && cfg_->invertDisplay) ? "On" : "Off", gfx::icons::kMoon16};
            case 4: {
                const char* names[] = {"Card", "Freeze", "Memo", "Wall"};
                const uint8_t m = (cfg_ && cfg_->standbyMode < 4u) ? cfg_->standbyMode : 0u;
                return {"Standby Mode", names[m], gfx::icons::kPower16};
            }
            case 5:
                std::snprintf(valBuf, sizeof(valBuf), "%um", cfg_ ? cfg_->autoSleepMinutes : 10u);
                return {"Auto Sleep", valBuf, gfx::icons::kClock16};
            case 6:
                return {"Clear Cache", "/var/cache", gfx::icons::kTrash16};
            case 7:
                return {"Storage Clear", "White", gfx::icons::kInfo16};
            default:
                return {"Reset Defaults", nullptr, gfx::icons::kRotateCcw16};
        }
    });
    uikit::drawKeyHintBar(canvas, font, {0, static_cast<int16_t>(viewport.h - 16), viewport.w, 16},
                          "Short: Move  Long: Edit");
}

}  // namespace apps

#include "utility_screens.h"
#include "display_numerals.h"
#include "fhs_paths.h"
#include "i18n_generated.h"
#include "icons.h"
#include "lunar_calendar.h"
#include "qr_code.h"
#include "system_bar.h"
#include "widgets.h"

#include <cstdio>
#include <cstring>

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

const uint8_t* weatherIconByCode(uint8_t condCode, bool size24) {
    switch (static_cast<services::WeatherCondCode>(condCode)) {
        case services::WeatherCondCode::kClear:
            return size24 ? gfx::icons::kSun24 : gfx::icons::kSun16;
        case services::WeatherCondCode::kOvercast:
        case services::WeatherCondCode::kFog:
            return size24 ? gfx::icons::kCloud24 : gfx::icons::kCloud16;
        case services::WeatherCondCode::kDrizzle:
        case services::WeatherCondCode::kRain:
        case services::WeatherCondCode::kHeavyRain:
        case services::WeatherCondCode::kShowers:
            return size24 ? gfx::icons::kCloudRain24 : gfx::icons::kCloudRain16;
        case services::WeatherCondCode::kSnow:
        case services::WeatherCondCode::kSnowShowers:
            return size24 ? gfx::icons::kCloudSnow24 : gfx::icons::kCloudSnow16;
        case services::WeatherCondCode::kStorm:
            return size24 ? gfx::icons::kCloudLightning24 : gfx::icons::kCloudLightning16;
        case services::WeatherCondCode::kWindy:
            return size24 ? gfx::icons::kWind24 : gfx::icons::kWind16;
        case services::WeatherCondCode::kCloudy:
        default:
            return size24 ? gfx::icons::kWeather24 : gfx::icons::kCloudSun16;
    }
}

void formatUtcZone(char* out, size_t cap, int16_t minutes) {
    const unsigned mag = minutes < 0 ? static_cast<unsigned>(-minutes) : static_cast<unsigned>(minutes);
    std::snprintf(out, cap, "UTC%c%02u:%02u", minutes < 0 ? '-' : '+', mag / 60u, mag % 60u);
}

void formatTempDigits(float tempC, char* out, size_t cap) {
    const int tenths = static_cast<int>(tempC >= 0.0f ? (tempC * 10.0f + 0.5f) : (tempC * 10.0f - 0.5f));
    services::WeatherStore::formatTenths(static_cast<int16_t>(tenths), out, cap, "");
}
}  // namespace

// --- ClockScreen ---
void ClockScreen::refreshHeaderTitle() {
    const auto lang = activeLang(config_);
    if (!state_ || !state_->timeValid) {
        std::snprintf(headerTitle_, sizeof(headerTitle_), "%s",
                      services::i18n::tr(lang, services::i18n::StrId::kClockTitle));
        return;
    }
    const int16_t tzMin = config_ ? config_->utcOffsetMinutes : 0;
    const uint32_t localSec = static_cast<uint32_t>(
        static_cast<int64_t>(state_->utcSeconds) + static_cast<int64_t>(tzMin) * 60);
    const telemetry::DateTime dt = telemetry::DateTime::fromSeconds(localSec);
    const char* wd = services::i18n::weekdayName(lang, dt.weekday());
    char lunarStr[24]{};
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
    if (lunarStr[0]) {
        std::snprintf(headerTitle_, sizeof(headerTitle_), "%02u-%02u %s  %.18s",
                      static_cast<unsigned>(dt.month), static_cast<unsigned>(dt.day), wd, lunarStr);
    } else {
        std::snprintf(headerTitle_, sizeof(headerTitle_), "%04u-%02u-%02u %s",
                      static_cast<unsigned>(dt.year), static_cast<unsigned>(dt.month),
                      static_cast<unsigned>(dt.day), wd);
    }
}

const char* ClockScreen::barTitle() const {
    return headerTitle_[0] ? headerTitle_
                           : services::i18n::tr(activeLang(config_), services::i18n::StrId::kClockTitle);
}

void ClockScreen::onEnter(runtime::ScreenContext& ctx) {
    state_ = &ctx.state;
    config_ = &ctx.config;
    refreshHeaderTitle();
}

void ClockScreen::onEvent(const core::Event& ev, runtime::ScreenContext& ctx) {
    state_ = &ctx.state;
    config_ = &ctx.config;
    if (ev.type == core::EventType::kTick) {
        const uint32_t minute = ctx.state.utcSeconds / 60u;
        if (minute != lastMinute_) {
            lastMinute_ = minute;
            refreshHeaderTitle();
            ctx.compositor.invalidateFull(false);
        }
    } else if (ev.type == core::EventType::kAction) {
        if (ev.data.action == core::Action::kBack) {
            ctx.commands.push(core::Command::simple(core::CommandType::kPopScreen));
        } else if (ev.data.action == core::Action::kConfirm) {
            // In-place toggle between Clock and Weather (ADR-0022).
            ctx.commands.push(core::Command::replaceApp(core::AppId::kWeather));
        }
    }
}

void ClockScreen::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                         core::Rect viewport, core::Rect /*damage*/) {
    const auto lang = activeLang(config_);
    using services::i18n::StrId;
    using services::i18n::tr;

    const int16_t top = compositor::SystemBar::heightFor(viewport);
    const core::Rect content{0, top, viewport.w, static_cast<int16_t>(viewport.h - top)};
    const bool large = (viewport.h >= 200);
    const int16_t splitX = static_cast<int16_t>((viewport.w * 58) / 100);

    char timeStr[8] = "--:--";
    if (state_ && state_->timeValid) {
        const int16_t tzMin = config_ ? config_->utcOffsetMinutes : 0;
        const uint32_t localSec = static_cast<uint32_t>(
            static_cast<int64_t>(state_->utcSeconds) + static_cast<int64_t>(tzMin) * 60);
        const telemetry::DateTime dt = telemetry::DateTime::fromSeconds(localSec);
        std::snprintf(timeStr, sizeof(timeStr), "%02u:%02u",
                      static_cast<unsigned>(dt.hour), static_cast<unsigned>(dt.minute));
    }

    // Left hero clock zone: centered 44px numerals + dotted rule + UTC & Weather switch hint
    const int16_t leftRuleY = static_cast<int16_t>(viewport.h - (large ? 38 : 28));
    const int16_t clockZoneH = static_cast<int16_t>(leftRuleY - content.y);
    const uint16_t numW = gfx::measureDisplayNumerals(timeStr, gfx::DisplayNumeralSize::kLarge);
    const int16_t nx = static_cast<int16_t>((splitX - static_cast<int16_t>(numW)) / 2);
    const int16_t ny = static_cast<int16_t>(content.y + (clockZoneH - 38) / 2);
    gfx::drawDisplayNumerals(canvas, nx > 4 ? nx : 4, ny > content.y + 2 ? ny : static_cast<int16_t>(content.y + 2),
                             timeStr, gfx::DisplayNumeralSize::kLarge, true);

    canvas.drawDottedHLine(10, leftRuleY, static_cast<int16_t>(splitX - 20), 2, true);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    const int16_t footY = static_cast<int16_t>(leftRuleY + (large ? 12 : 8));
    char zone[16];
    formatUtcZone(zone, sizeof(zone), config_ ? config_->utcOffsetMinutes : 0);
    font.drawText(canvas, 10, footY, zone, true);

    const char* swHint = tr(lang, StrId::kClockToWeatherHint);
    const uint16_t swW = font.measureText(swHint);
    const int16_t swX = static_cast<int16_t>(splitX - 10 - static_cast<int16_t>(swW));
    if (swX > 76) {
        font.drawText(canvas, swX, footY, swHint, true);
    }

    // Crisp 1px vertical divider separating clock from indoor/outdoor telemetry (ADR-0022)
    canvas.drawVLine(splitX, static_cast<int16_t>(content.y + 6),
                     static_cast<int16_t>(content.h - 12), true);

    const int16_t rightX = static_cast<int16_t>(splitX + (large ? 12 : 6));
    const int16_t rightEnd = static_cast<int16_t>(viewport.w - (large ? 12 : 6));
    const int16_t midY = static_cast<int16_t>(content.y + content.h / 2);

    // Right-top: Indoor sensor (SHT30)
    const int16_t inLabelY = static_cast<int16_t>(content.y + (large ? 18 : 6));
    canvas.drawBitmap1BppProgmem(rightX, inLabelY, gfx::icons::kThermometer16, 16, 16, true);
    font.drawText(canvas, static_cast<int16_t>(rightX + 18), static_cast<int16_t>(inLabelY + 2),
                  tr(lang, StrId::kClockIndoor), true);

    const int16_t inValY = static_cast<int16_t>(inLabelY + (large ? 30 : 20));
    if (state_ && state_->indoorValid) {
        char tempNum[16];
        formatTempDigits(state_->indoorTempC, tempNum, sizeof(tempNum));
        gfx::drawDisplayNumerals(canvas, static_cast<int16_t>(rightX + 2), inValY,
                                 tempNum, gfx::DisplayNumeralSize::kMedium, true);
        char humi[12];
        std::snprintf(humi, sizeof(humi), "%.0f%%", static_cast<double>(state_->indoorHumiPct));
        const uint16_t hw = font.measureText(humi);
        font.drawText(canvas, static_cast<int16_t>(rightEnd - static_cast<int16_t>(hw)),
                      static_cast<int16_t>(inValY + 5), humi, true);
    } else {
        font.drawText(canvas, static_cast<int16_t>(rightX + 2), static_cast<int16_t>(inValY + 2),
                      "--", true);
    }

    // Dotted horizontal separator between Indoor and Outdoor
    canvas.drawDottedHLine(static_cast<int16_t>(splitX + 8), midY,
                           static_cast<int16_t>(viewport.w - splitX - 16), 2, true);

    // Right-bottom: Outdoor weather
    const int16_t outLabelY = static_cast<int16_t>(midY + (large ? 14 : 5));
    const bool hasOut = state_ && state_->weather.hasData();
    canvas.drawBitmap1BppProgmem(rightX, outLabelY,
                                 weatherIconByCode(hasOut ? state_->weather.condCode : 0u, false),
                                 16, 16, true);
    font.drawText(canvas, static_cast<int16_t>(rightX + 18), static_cast<int16_t>(outLabelY + 2),
                  tr(lang, StrId::kClockOutdoor), true);

    const int16_t outValY = static_cast<int16_t>(outLabelY + (large ? 30 : 20));
    if (hasOut) {
        char outTemp[16];
        services::WeatherStore::formatTenths(state_->weather.tempTenths, outTemp, sizeof(outTemp), "");
        gfx::drawDisplayNumerals(canvas, static_cast<int16_t>(rightX + 2), outValY,
                                 outTemp, gfx::DisplayNumeralSize::kMedium, true);
        const char* cond = state_->weather.condCode != 0u
                               ? services::i18n::weatherConditionName(lang, state_->weather.condCode)
                               : state_->weather.condition;
        if (cond && cond[0]) {
            const uint16_t cw = font.measureText(cond);
            const int16_t cx = static_cast<int16_t>(rightEnd - static_cast<int16_t>(cw));
            if (cx > rightX + 46) {
                font.drawTextEllipsis(canvas, cx, static_cast<int16_t>(outValY + 5),
                                      static_cast<uint16_t>(rightEnd - cx), cond, true);
            }
        }
    } else {
        font.drawText(canvas, static_cast<int16_t>(rightX + 2), static_cast<int16_t>(outValY + 2),
                      "--", true);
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
    if (ev.type == core::EventType::kAction) {
        if (ev.data.action == core::Action::kBack) {
            ctx.commands.push(core::Command::simple(core::CommandType::kPopScreen));
        } else if (ev.data.action == core::Action::kConfirm) {
            ctx.commands.push(core::Command::replaceApp(core::AppId::kClock));
        }
    }
}

void WeatherScreen::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                           core::Rect viewport, core::Rect /*damage*/) {
    const auto lang = activeLang(config_);
    using services::i18n::StrId;
    using services::i18n::tr;

    const int16_t top = compositor::SystemBar::heightFor(viewport);
    const bool large = (viewport.h >= 200);
    const int16_t marginX = large ? 10 : 6;
    const int16_t indoorH = large ? 32 : 24;
    const int16_t bottomRuleY = static_cast<int16_t>(viewport.h - indoorH);
    const int16_t upperH = static_cast<int16_t>(bottomRuleY - top);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);

    if (!state_ || !state_->weather.hasData()) {
        canvas.drawBitmap1BppProgmem(static_cast<int16_t>(marginX + 6),
                                     static_cast<int16_t>(top + upperH / 2 - 12),
                                     gfx::icons::kWeather24, 24, 24, true);
        font.drawTextEllipsis(canvas, static_cast<int16_t>(marginX + 38),
                              static_cast<int16_t>(top + upperH / 2 - 12),
                              static_cast<uint16_t>(viewport.w - marginX * 2 - 42),
                              tr(lang, StrId::kWeatherNoData), true);
        font.drawTextEllipsis(canvas, static_cast<int16_t>(marginX + 38),
                              static_cast<int16_t>(top + upperH / 2 + 6),
                              static_cast<uint16_t>(viewport.w - marginX * 2 - 42),
                              tr(lang, StrId::kWeatherSyncHint), true);
    } else {
        const auto& w = state_->weather;
        const int16_t splitX = static_cast<int16_t>((viewport.w * 45) / 100);

        // Left current-weather panel: 24px icon + medium bold temp + condition/city + range/humi
        const int16_t curY = static_cast<int16_t>(top + (large ? 22 : 8));
        canvas.drawBitmap1BppProgmem(marginX, curY, weatherIconByCode(w.condCode, true), 24, 24, true);

        char tempNum[16];
        services::WeatherStore::formatTenths(w.tempTenths, tempNum, sizeof(tempNum), "");
        gfx::drawDisplayNumerals(canvas, static_cast<int16_t>(marginX + 30),
                                 static_cast<int16_t>(curY + 2),
                                 tempNum, gfx::DisplayNumeralSize::kMedium, true);

        const char* condStr = w.condCode != 0u
                                  ? services::i18n::weatherConditionName(lang, w.condCode)
                                  : w.condition;
        char line1[48]{};
        if (w.city[0] && condStr && condStr[0]) {
            std::snprintf(line1, sizeof(line1), "%.18s  %.18s", condStr, w.city);
        } else if (condStr && condStr[0]) {
            std::snprintf(line1, sizeof(line1), "%.36s", condStr);
        } else {
            std::snprintf(line1, sizeof(line1), "%.36s", w.city);
        }
        const int16_t leftW = static_cast<int16_t>(splitX - marginX - 6);
        font.drawTextEllipsis(canvas, marginX, static_cast<int16_t>(curY + (large ? 40 : 32)),
                              static_cast<uint16_t>(leftW > 8 ? leftW : 8), line1, true);

        char line2[40]{};
        if (w.minTenths != services::WeatherSnapshot::kTempUnset &&
            w.maxTenths != services::WeatherSnapshot::kTempUnset) {
            std::snprintf(line2, sizeof(line2), "%d/%dC",
                          services::WeatherStore::roundTenths(w.minTenths),
                          services::WeatherStore::roundTenths(w.maxTenths));
            if (w.humidityPct <= 100u) {
                char humiPart[16];
                std::snprintf(humiPart, sizeof(humiPart), "  %u%%", static_cast<unsigned>(w.humidityPct));
                std::strncat(line2, humiPart, sizeof(line2) - std::strlen(line2) - 1u);
            }
        } else if (w.humidityPct <= 100u) {
            std::snprintf(line2, sizeof(line2), tr(lang, StrId::kWeatherHumiFmt),
                          static_cast<unsigned>(w.humidityPct));
        }
        if (line2[0]) {
            font.drawTextEllipsis(canvas, marginX, static_cast<int16_t>(curY + (large ? 62 : 48)),
                                  static_cast<uint16_t>(leftW > 8 ? leftW : 8), line2, true);
        }

        // Crisp 1px vertical divider separating current weather from 3-day forecast
        canvas.drawVLine(splitX, static_cast<int16_t>(top + 6),
                         static_cast<int16_t>(upperH - 12), true);

        // Right 3-day forecast rows
        const int16_t rx = static_cast<int16_t>(splitX + (large ? 10 : 6));
        const int16_t rightEnd = static_cast<int16_t>(viewport.w - marginX);
        if (w.forecastCount == 0u) {
            font.drawTextEllipsis(canvas, rx, static_cast<int16_t>(top + upperH / 2 - 6),
                                  static_cast<uint16_t>(rightEnd - rx),
                                  tr(lang, StrId::kWeatherNoData), true);
        } else {
            const uint8_t rows = w.forecastCount > 3u ? 3u : w.forecastCount;
            const int16_t rowStep = static_cast<int16_t>((upperH - 10) / 3);
            for (uint8_t i = 0; i < rows; ++i) {
                const int16_t ry = static_cast<int16_t>(top + 6 + i * rowStep);
                const char* dayLbl = w.dayLabelSlots[i] != 0u
                                         ? services::i18n::weatherDaySlotName(lang, w.dayLabelSlots[i])
                                         : w.days[i].label;
                if (!dayLbl || !dayLbl[0]) dayLbl = w.days[i].label;
                font.drawTextEllipsis(canvas, rx, static_cast<int16_t>(ry + 2), 34, dayLbl, true);
                canvas.drawBitmap1BppProgmem(static_cast<int16_t>(rx + 36), ry,
                                             weatherIconByCode(w.dayCondCodes[i], false),
                                             16, 16, true);
                char rangeBuf[16];
                std::snprintf(rangeBuf, sizeof(rangeBuf), "%d/%dC",
                              static_cast<int>(w.days[i].lowC), static_cast<int>(w.days[i].highC));
                const uint16_t rw = font.measureText(rangeBuf);
                const int16_t rangeX = static_cast<int16_t>(rightEnd - static_cast<int16_t>(rw));
                font.drawText(canvas, rangeX, static_cast<int16_t>(ry + 2), rangeBuf, true);

                const char* dCond = w.dayCondCodes[i] != 0u
                                        ? services::i18n::weatherConditionName(lang, w.dayCondCodes[i])
                                        : w.days[i].cond;
                const int16_t condX = static_cast<int16_t>(rx + 56);
                if (dCond && dCond[0] && rangeX > condX + 12) {
                    font.drawTextEllipsis(canvas, condX, static_cast<int16_t>(ry + 2),
                                          static_cast<uint16_t>(rangeX - condX - 4), dCond, true);
                }
                if (i + 1u < rows) {
                    canvas.drawDottedHLine(rx, static_cast<int16_t>(ry + rowStep - 2),
                                           static_cast<int16_t>(rightEnd - rx), 3, true);
                }
            }
        }
    }

    // Bottom horizontal divider + indoor sensor strip
    canvas.drawHLine(marginX, bottomRuleY, static_cast<int16_t>(viewport.w - marginX * 2), true);
    const int16_t stripY = static_cast<int16_t>(bottomRuleY + (indoorH - 16) / 2);
    canvas.drawBitmap1BppProgmem(marginX, stripY, gfx::icons::kThermometer16, 16, 16, true);
    char inBuf[64];
    if (state_ && state_->indoorValid) {
        std::snprintf(inBuf, sizeof(inBuf), "%s %.1fC  %.0f%%",
                      tr(lang, StrId::kClockIndoor),
                      static_cast<double>(state_->indoorTempC),
                      static_cast<double>(state_->indoorHumiPct));
    } else {
        std::snprintf(inBuf, sizeof(inBuf), "%s --", tr(lang, StrId::kClockIndoor));
    }
    font.drawTextEllipsis(canvas, static_cast<int16_t>(marginX + 20),
                          static_cast<int16_t>(bottomRuleY + (indoorH - 12) / 2),
                          static_cast<uint16_t>(viewport.w - marginX * 2 - 20), inBuf, true);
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

    const int16_t top = compositor::SystemBar::heightFor(viewport);
    const core::Rect content{0, top, viewport.w, static_cast<int16_t>(viewport.h - top)};
    const bool large = (viewport.h >= 200);
    const int16_t marginX = large ? 10 : 6;

    const int16_t maxQrW = static_cast<int16_t>((viewport.w * 40) / 100);
    const int16_t qrSide = content.h < maxQrW ? content.h : maxQrW;
    const int16_t divX = static_cast<int16_t>(viewport.w - qrSide - 4);
    const core::Rect qrArea{static_cast<int16_t>(divX + 2), content.y, qrSide, content.h};

    if (const runtime::TransferWorkspace* ws = workspace()) {
        // Vertical 1px divider separating left info from right QR zone (ADR-0022).
        canvas.drawVLine(divX, static_cast<int16_t>(content.y + 4),
                         static_cast<int16_t>(content.h - 8), true);

        char payload[96];
        if (showWifiQr_ && ws->isApMode) {
            gfx::QrCode::formatWifiPayload(ws->apSsid, ws->apPass, payload, sizeof(payload));
        } else {
            std::snprintf(payload, sizeof(payload), "%s", ws->url);
        }
        const bool invertQr = config_ && config_->invertDisplay;
        uikit::drawQrCard(canvas, font, qrArea, payload, nullptr, invertQr);

        const uint16_t infoW = static_cast<uint16_t>(divX > marginX + 16 ? divX - marginX - 6 : 16);
        const uint8_t prevPx = font.pixelSize();
        font.setTargetPixelSize(12);

        const int16_t stepY = large ? 26 : 18;
        int16_t cy = static_cast<int16_t>(content.y + (large ? 18 : 6));

        const char* modeBadge = ws->isApMode
                                    ? tr(lang, showWifiQr_ ? StrId::kTransferQrWifi : StrId::kTransferQrWebAp)
                                    : tr(lang, StrId::kTransferQrWebSta);
        font.drawTextEllipsis(canvas, marginX, cy, infoW, modeBadge, true);
        cy = static_cast<int16_t>(cy + stepY);

        char line[96];
        std::snprintf(line, sizeof(line), "%s: %s",
                      tr(lang, ws->isApMode ? StrId::kTransferApLabel : StrId::kTransferLanLabel),
                      ws->isApMode ? ws->apSsid : ws->staIp);
        font.drawTextEllipsis(canvas, marginX, cy, infoW, line, true);
        cy = static_cast<int16_t>(cy + stepY);

        font.drawTextEllipsis(canvas, marginX, cy, infoW, ws->url, true);
        cy = static_cast<int16_t>(cy + stepY);

        // Grouped 6-digit Pairing PIN ("123 456") for effortless reading.
        char pinFmt[16]{};
        if (std::strlen(ws->pairingPin) == 6u) {
            std::snprintf(pinFmt, sizeof(pinFmt), "%.3s %.3s", ws->pairingPin, ws->pairingPin + 3);
        } else {
            std::snprintf(pinFmt, sizeof(pinFmt), "%s", ws->pairingPin);
        }
        std::snprintf(line, sizeof(line), "%s: %s", tr(lang, StrId::kTransferPinLabel), pinFmt);
        font.drawTextEllipsis(canvas, marginX, cy, infoW, line, true);

        const int16_t hintY = static_cast<int16_t>(viewport.h - (large ? 22 : 16));
        if (hintY > cy + 16) {
            canvas.drawDottedHLine(marginX, static_cast<int16_t>(hintY - 4),
                                   static_cast<int16_t>(infoW), 2, true);
            font.drawTextEllipsis(canvas, marginX, hintY, infoW,
                                  tr(lang, ws->isApMode ? StrId::kTransferSwitchHint : StrId::kTransferBackHint),
                                  true);
        }
        font.setTargetPixelSize(prevPx);
    }
}

// --- SettingsScreen ---
namespace {
struct SettingsGroupDef {
    services::i18n::StrId titleId;
    const uint8_t* icon16;
    const SettingsScreen::SettingId* items;
    uint8_t count;
};

constexpr SettingsScreen::SettingId kGrpReadingItems[] = {
    SettingsScreen::SettingId::kFontSize,
    SettingsScreen::SettingId::kLayout,
    SettingsScreen::SettingId::kOrientation,
    SettingsScreen::SettingId::kSystemBar,
    SettingsScreen::SettingId::kAutoTurn,
};
constexpr SettingsScreen::SettingId kGrpDisplayItems[] = {
    SettingsScreen::SettingId::kInvertDisplay,
    SettingsScreen::SettingId::kManualClean,
    SettingsScreen::SettingId::kStorageClear,
};
constexpr SettingsScreen::SettingId kGrpPowerItems[] = {
    SettingsScreen::SettingId::kStandbyMode,
    SettingsScreen::SettingId::kAutoSleep,
};
constexpr SettingsScreen::SettingId kGrpSystemItems[] = {
    SettingsScreen::SettingId::kLanguage,
    SettingsScreen::SettingId::kClearCache,
    SettingsScreen::SettingId::kDeviceInfo,
    SettingsScreen::SettingId::kResetDefaults,
};

constexpr SettingsGroupDef kSettingsGroups[4] = {
    {services::i18n::StrId::kSettingsGrpReading, gfx::icons::kType16, kGrpReadingItems, 5u},
    {services::i18n::StrId::kSettingsGrpDisplay, gfx::icons::kMoon16, kGrpDisplayItems, 3u},
    {services::i18n::StrId::kSettingsGrpPower, gfx::icons::kPower16, kGrpPowerItems, 2u},
    {services::i18n::StrId::kSettingsGrpSystem, gfx::icons::kInfo16, kGrpSystemItems, 4u},
};

const char* settingsLayoutLabel(uint8_t layoutVal, services::i18n::Lang lang) {
    using services::i18n::StrId;
    using services::i18n::tr;
    switch (static_cast<services::LayoutPreset>(layoutVal)) {
        case services::LayoutPreset::kCompact: return tr(lang, StrId::kSettingsLayoutCmp);
        case services::LayoutPreset::kComfort: return tr(lang, StrId::kSettingsLayoutCmf);
        case services::LayoutPreset::kLarge: return tr(lang, StrId::kSettingsLayoutLrg);
        case services::LayoutPreset::kStandard:
        default: return tr(lang, StrId::kSettingsLayoutStd);
    }
}
}  // namespace

const char* SettingsScreen::barTitle() const {
    const auto lang = activeLang(cfg_);
    if (activeGroup_ >= 0 && activeGroup_ < static_cast<int8_t>(kGroupCount)) {
        return services::i18n::tr(lang, kSettingsGroups[activeGroup_].titleId);
    }
    return services::i18n::tr(lang, services::i18n::StrId::kSettingsTitle);
}

uint16_t SettingsScreen::activeItemCount() const {
    if (activeGroup_ >= 0 && activeGroup_ < static_cast<int8_t>(kGroupCount)) {
        return kSettingsGroups[activeGroup_].count;
    }
    return kGroupCount;
}

SettingsScreen::SettingId SettingsScreen::settingAt(uint16_t index) const {
    if (activeGroup_ < 0 || activeGroup_ >= static_cast<int8_t>(kGroupCount)) {
        return SettingId::kLanguage;
    }
    const auto& grp = kSettingsGroups[activeGroup_];
    return grp.items[index < grp.count ? index : 0u];
}

void SettingsScreen::onEnter(runtime::ScreenContext& ctx) {
    cfg_ = &ctx.config;
    autoTurn_ = &ctx.autoTurn;
    activeGroup_ = -1;
    savedGroupFocus_ = 0u;
    syncList(ctx.compositor.viewport());
    list_.setSelected(0u);
}

void SettingsScreen::onResume(runtime::ScreenContext& ctx) {
    cfg_ = &ctx.config;
    autoTurn_ = &ctx.autoTurn;
    syncList(ctx.compositor.viewport());
}

void SettingsScreen::syncList(core::Rect viewport) {
    lastViewport_ = viewport;
    const int16_t top = compositor::SystemBar::heightFor(viewport);
    const int16_t rowH = viewport.h >= 200 ? 24 : 21;
    list_.configure({0, top, viewport.w, static_cast<int16_t>(viewport.h - top)},
                    activeItemCount(), rowH);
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
            if (activeGroup_ < 0) {
                savedGroupFocus_ = list_.selected();
                activeGroup_ = static_cast<int8_t>(savedGroupFocus_ < kGroupCount ? savedGroupFocus_ : 0u);
                syncList(ctx.compositor.viewport());
                list_.setSelected(0u);
                ctx.compositor.invalidateFull(false);
                break;
            }
            switch (settingAt(list_.selected())) {
                case SettingId::kLanguage: {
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
                case SettingId::kFontSize: {
                    const char* sizes[] = {"12px", "14px", "16px", "18px", "20px", "24px"};
                    uint8_t cur = 0;
                    for (uint8_t i = 0; i < services::kReaderFontSizeCount; ++i) {
                        if (services::kReaderFontSizes[i] == ctx.config.fontPixelSize) cur = i;
                    }
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgFontSize, tr(lang, StrId::kSettingsFontSize), sizes, 6u, cur));
                    break;
                }
                case SettingId::kLayout:
                    ctx.config.layout = static_cast<uint8_t>((ctx.config.layout + 1u) % 4u);
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                    ctx.compositor.invalidate(list_.rowRect(list_.selected()));
                    break;
                case SettingId::kOrientation:
                    ctx.config.orientation = ctx.config.orientation == 0u ? 1u : 0u;
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                    ctx.compositor.invalidate(list_.rowRect(list_.selected()));
                    break;
                case SettingId::kSystemBar:
                    ctx.config.showSystemBar = !ctx.config.showSystemBar;
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                    ctx.compositor.invalidate(list_.rowRect(list_.selected()));
                    break;
                case SettingId::kInvertDisplay:
                    ctx.config.invertDisplay = !ctx.config.invertDisplay;
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                    ctx.compositor.invalidate(list_.rowRect(list_.selected()));
                    break;
                case SettingId::kManualClean:
                    ctx.commands.push(core::Command::simple(core::CommandType::kFullRefresh));
                    break;
                case SettingId::kStandbyMode: {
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
                case SettingId::kAutoSleep:
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::StepperDialog>(
                        kDlgAutoSleep, tr(lang, StrId::kSettingsAutoSleep),
                        static_cast<int16_t>(ctx.config.autoSleepMinutes), 0, 120, 5, "min"));
                    break;
                case SettingId::kAutoTurn: {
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
                case SettingId::kClearCache:
                    ctx.commands.push(core::Command::simple(core::CommandType::kClearCache));
                    break;
                case SettingId::kStorageClear:
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::ConfirmDialog>(
                        kDlgStorageClear, tr(lang, StrId::kSettingsStorageClearTitle),
                        tr(lang, StrId::kSettingsStorageClearMsg),
                        tr(lang, StrId::kCommonCancel), tr(lang, StrId::kSettingsStorageClearOk), false,
                        gfx::icons::kInfo16));
                    break;
                case SettingId::kResetDefaults:
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::ConfirmDialog>(
                        kDlgReset, tr(lang, StrId::kSettingsResetTitle), tr(lang, StrId::kSettingsResetMsg),
                        tr(lang, StrId::kCommonCancel), tr(lang, StrId::kSettingsResetOk), false,
                        gfx::icons::kRotateCcw16));
                    break;
                case SettingId::kDeviceInfo: {
                    const char* fontName = ctx.config.activeFontPath[0]
                                               ? vfs::baseName(ctx.config.activeFontPath)
                                               : (ctx.vfs.stat(vfs::kSystemDefaultFont).exists
                                                      ? vfs::baseName(vfs::kSystemDefaultFont)
                                                      : tr(lang, StrId::kDeviceFontEmergency));
                    const char* sdState = tr(lang, ctx.state.sdMounted ? StrId::kDeviceSdReady
                                                                       : StrId::kDeviceSdNone);
                    char body[116]{};
                    if (ctx.state.batteryValid) {
                        std::snprintf(body, sizeof(body), "%s: v2  SD: %s\n%s: %.24s\n%s: %u%% (%.2fV)",
                                      tr(lang, StrId::kDeviceTagFw), sdState,
                                      tr(lang, StrId::kDeviceTagFont), fontName,
                                      tr(lang, StrId::kDeviceTagBat),
                                      static_cast<unsigned>(ctx.state.batteryPct),
                                      static_cast<double>(ctx.state.batteryVolts));
                    } else {
                        std::snprintf(body, sizeof(body), "%s: v2  SD: %s\n%s: %.24s",
                                      tr(lang, StrId::kDeviceTagFw), sdState,
                                      tr(lang, StrId::kDeviceTagFont), fontName);
                    }
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::MessageBox>(
                        kDlgDeviceInfo, tr(lang, StrId::kDeviceTitle), body,
                        tr(lang, StrId::kCommonOk), gfx::icons::kInfo16));
                    break;
                }
            }
            break;
        case core::Action::kBack:
            if (activeGroup_ >= 0) {
                activeGroup_ = -1;
                syncList(ctx.compositor.viewport());
                list_.setSelected(savedGroupFocus_);
                ctx.compositor.invalidateFull(false);
            } else {
                ctx.commands.push(core::Command::simple(core::CommandType::kPopScreen));
            }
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

    if (activeGroup_ < 0) {
        list_.render(canvas, font, damage, [&](uint16_t idx) -> uikit::ListItemView {
            const auto& grp = kSettingsGroups[idx < kGroupCount ? idx : 0u];
            std::snprintf(valBuf, sizeof(valBuf), "%u", static_cast<unsigned>(grp.count));
            return {tr(lang, grp.titleId), valBuf, grp.icon16, false, true};
        });
        return;
    }

    list_.render(canvas, font, damage, [&](uint16_t idx) -> uikit::ListItemView {
        valBuf[0] = '\0';
        switch (settingAt(idx)) {
            case SettingId::kLanguage:
                return {tr(lang, StrId::kSettingsLanguage), services::i18n::localeNativeName(lang),
                        gfx::icons::kInfo16, false, true};
            case SettingId::kFontSize:
                std::snprintf(valBuf, sizeof(valBuf), tr(lang, StrId::kCommonFontSizeFmt),
                              static_cast<unsigned>(cfg_ ? cfg_->fontPixelSize : 12u));
                return {tr(lang, StrId::kSettingsFontSize), valBuf, gfx::icons::kType16, false, true};
            case SettingId::kLayout:
                return {tr(lang, StrId::kSettingsLayout),
                        settingsLayoutLabel(cfg_ ? cfg_->layout : 0u, lang),
                        gfx::icons::kList16, false, false};
            case SettingId::kOrientation:
                return {tr(lang, StrId::kSettingsOrientation),
                        (cfg_ && cfg_->orientation == 1u) ? tr(lang, StrId::kSettingsOrientPort)
                                                          : tr(lang, StrId::kSettingsOrientLand),
                        gfx::icons::kRotateCcw16, false, false};
            case SettingId::kSystemBar: {
                const bool on = cfg_ && cfg_->showSystemBar;
                return {tr(lang, StrId::kSettingsSystemBar),
                        on ? tr(lang, StrId::kCommonOn) : tr(lang, StrId::kCommonOff),
                        gfx::icons::kList16, on, false};
            }
            case SettingId::kInvertDisplay: {
                const bool on = cfg_ && cfg_->invertDisplay;
                return {tr(lang, StrId::kSettingsInvertDisplay),
                        on ? tr(lang, StrId::kCommonOn) : tr(lang, StrId::kCommonOff),
                        gfx::icons::kMoon16, on, false};
            }
            case SettingId::kManualClean:
                return {tr(lang, StrId::kSettingsManualClean), tr(lang, StrId::kCommonRun),
                        gfx::icons::kRotateCcw16, false, false};
            case SettingId::kStandbyMode: {
                const StrId modeIds[4] = {
                    StrId::kSettingsStandbyCard, StrId::kSettingsStandbyFreeze,
                    StrId::kSettingsStandbyMemo, StrId::kSettingsStandbyWallpaper,
                };
                const uint8_t m = (cfg_ && cfg_->standbyMode < 4u) ? cfg_->standbyMode : 0u;
                return {tr(lang, StrId::kSettingsStandbyMode), tr(lang, modeIds[m]),
                        gfx::icons::kPower16, false, true};
            }
            case SettingId::kAutoSleep: {
                const uint16_t mins = cfg_ ? cfg_->autoSleepMinutes : 10u;
                if (mins == 0u) {
                    return {tr(lang, StrId::kSettingsAutoSleep), tr(lang, StrId::kCommonOff),
                            gfx::icons::kClock16, false, true};
                }
                std::snprintf(valBuf, sizeof(valBuf), tr(lang, StrId::kCommonMinutesFmt),
                              static_cast<unsigned>(mins));
                return {tr(lang, StrId::kSettingsAutoSleep), valBuf, gfx::icons::kClock16, false, true};
            }
            case SettingId::kAutoTurn: {
                const uint16_t sec = autoTurn_ ? autoTurn_->intervalSeconds() : 0u;
                if (sec == 0u) {
                    return {tr(lang, StrId::kSettingsAutoTurn), tr(lang, StrId::kCommonOff),
                            gfx::icons::kClock16, false, true};
                }
                std::snprintf(valBuf, sizeof(valBuf), tr(lang, StrId::kCommonSecondsFmt),
                              static_cast<unsigned>(sec));
                return {tr(lang, StrId::kSettingsAutoTurn), valBuf, gfx::icons::kClock16, true, true};
            }
            case SettingId::kClearCache:
                return {tr(lang, StrId::kSettingsClearCache), "/var/cache",
                        gfx::icons::kTrash16, false, false};
            case SettingId::kStorageClear:
                return {tr(lang, StrId::kSettingsStorageClear), tr(lang, StrId::kCommonRun),
                        gfx::icons::kInfo16, false, false};
            case SettingId::kResetDefaults:
                return {tr(lang, StrId::kSettingsResetConfig), nullptr,
                        gfx::icons::kRotateCcw16, false, false};
            case SettingId::kDeviceInfo:
            default:
                return {tr(lang, StrId::kSettingsDeviceInfo), nullptr,
                        gfx::icons::kInfo16, false, true};
        }
    });
}

}  // namespace apps

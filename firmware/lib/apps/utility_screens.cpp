#include "utility_screens.h"
#include "api_contract_generated.h"
#include "progmem.h"
#include <cstdio>
#include "config_generated.h"
#include "display_numerals.h"
#include "display_time.h"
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
    const auto dt = services::localTime(*config_, state_->utcSeconds);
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
    validTime_ = ctx.state.timeValid;
    lastCleanMinute_ = lastMinute_ = ctx.state.utcSeconds / 60u;
    refreshHeaderTitle();
}

void ClockScreen::onEvent(const core::Event& ev, runtime::ScreenContext& ctx) {
    state_ = &ctx.state;
    config_ = &ctx.config;
    if (ev.type == core::EventType::kTick) {
        const uint32_t minute = ctx.state.utcSeconds / 60u;
        if (minute != lastMinute_ || validTime_ != ctx.state.timeValid) {
            validTime_ = ctx.state.timeValid;
            lastMinute_ = minute;
            const bool clean = minute - lastCleanMinute_ >= ctx.config.clockFullCleanMinutes;
            if (clean) lastCleanMinute_ = minute;
            refreshHeaderTitle();
            ctx.compositor.invalidateFull(clean);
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
    const int16_t marginX = compositor::SystemBar::marginXFor(viewport);
    const bool minimal = config_ && config_->clockMinimalEnabled;
    const int16_t splitX = minimal ? viewport.w : static_cast<int16_t>((viewport.w * 56) / 100);

    char timeStr[9] = "--:--";
    int16_t offset = config_ ? config_->utcOffsetMinutes : 0;
    if (state_ && state_->timeValid && config_) {
        services::formatTime(*config_, state_->utcSeconds, timeStr);
        timeStr[5] = '\0'; // AM/PM is drawn using the small font below the digits.
        offset = services::displayOffset(*config_, telemetry::DateTime::fromSeconds(state_->utcSeconds));
    }

    // Left hero clock zone: centered 44px numerals + dotted rule + UTC & Weather switch hint
    const int16_t leftRuleY = static_cast<int16_t>(viewport.h - (large ? 38 : 26));
    const int16_t clockZoneH = static_cast<int16_t>(leftRuleY - content.y);
    const uint16_t numW = gfx::measureDisplayNumerals(timeStr, gfx::DisplayNumeralSize::kLarge);
    const uint8_t numH = gfx::displayNumeralsHeight(gfx::DisplayNumeralSize::kLarge);
    const int16_t nx = static_cast<int16_t>((splitX - static_cast<int16_t>(numW)) / 2);
    const int16_t ny = static_cast<int16_t>(content.y + (clockZoneH - static_cast<int16_t>(numH)) / 2);
    gfx::drawDisplayNumerals(canvas, nx > 4 ? nx : 4, ny > content.y + 2 ? ny : static_cast<int16_t>(content.y + 2),
                             timeStr, gfx::DisplayNumeralSize::kLarge, true);

    canvas.drawDottedHLine(marginX, leftRuleY, static_cast<int16_t>(splitX - marginX * 2), 2, true);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    const int16_t footY = static_cast<int16_t>(leftRuleY + (large ? 12 : 7));
    char zone[16];
    formatUtcZone(zone, sizeof(zone), offset);
    font.drawText(canvas, marginX, footY, zone, true);

    const char* swHint = timeStr[6] ? timeStr + 6 : tr(lang, StrId::kClockToWeatherHint);
    const uint16_t swW = font.measureText(swHint);
    const int16_t swX = static_cast<int16_t>(splitX - marginX - static_cast<int16_t>(swW));
    if (swX > marginX + 66) {
        font.drawText(canvas, swX, footY, swHint, true);
    }

    if (minimal) {
        font.setTargetPixelSize(prevPx);
        return;
    }
    // Crisp 1px vertical divider separating clock from indoor/outdoor telemetry (ADR-0022)
    canvas.drawVLine(splitX, static_cast<int16_t>(content.y + 6),
                     static_cast<int16_t>(content.h - 12), true);

    const int16_t rightX = static_cast<int16_t>(splitX + (large ? 12 : 7));
    const int16_t rightEnd = static_cast<int16_t>(viewport.w - marginX);
    const int16_t midY = static_cast<int16_t>(content.y + content.h / 2);
    const uint8_t medH = gfx::displayNumeralsHeight(gfx::DisplayNumeralSize::kMedium);

    // Right-top: Indoor sensor (SHT30)
    const int16_t halfH = static_cast<int16_t>(content.h / 2);
    const int16_t blockGap = large ? 26 : 20;
    const int16_t blockH = static_cast<int16_t>(blockGap + static_cast<int16_t>(medH));
    const int16_t inLabelY = large ? static_cast<int16_t>(content.y + (halfH - blockH) / 2)
                                   : static_cast<int16_t>(content.y + 5);
    canvas.drawBitmap1BppProgmem(rightX, inLabelY, gfx::icons::kThermometer16, 16, 16, true);
    font.drawText(canvas, static_cast<int16_t>(rightX + 18), static_cast<int16_t>(inLabelY + 2),
                  tr(lang, StrId::kClockIndoor), true);

    const int16_t inValY = static_cast<int16_t>(inLabelY + blockGap);
    if (state_ && state_->indoorValid) {
        char tempNum[16];
        formatTempDigits(state_->indoorTempC, tempNum, sizeof(tempNum));
        const uint16_t tw = gfx::drawDisplayNumerals(canvas, static_cast<int16_t>(rightX + 2), inValY,
                                                     tempNum, gfx::DisplayNumeralSize::kMedium, true);
        const int16_t unitX = static_cast<int16_t>(rightX + 4 + static_cast<int16_t>(tw));
        const int16_t baseY = static_cast<int16_t>(inValY + static_cast<int16_t>(medH) - 12);
        const uint16_t uw = uikit::drawDegreeC(canvas, font, unitX, baseY, true);
        char humi[12];
        std::snprintf(humi, sizeof(humi), "%.0f%%", static_cast<double>(state_->indoorHumiPct));
        const uint16_t hw = font.measureText(humi);
        const int16_t hx = static_cast<int16_t>(rightEnd - static_cast<int16_t>(hw));
        if (hx > unitX + static_cast<int16_t>(uw) + 4) {
            font.drawText(canvas, hx, baseY, humi, true);
        }
    } else {
        font.drawText(canvas, static_cast<int16_t>(rightX + 2), static_cast<int16_t>(inValY + 2),
                      "--", true);
    }

    // Dotted horizontal separator between Indoor and Outdoor
    canvas.drawDottedHLine(rightX, midY, static_cast<int16_t>(rightEnd - rightX), 2, true);

    // Right-bottom: Outdoor weather
    const int16_t outLabelY = large ? static_cast<int16_t>(midY + (halfH - blockH) / 2)
                                    : static_cast<int16_t>(midY + 5);
    const bool hasOut = state_ && state_->weather.hasData();
    canvas.drawBitmap1BppProgmem(rightX, outLabelY,
                                 weatherIconByCode(hasOut ? state_->weather.condCode : 0u, false),
                                 16, 16, true);
    font.drawText(canvas, static_cast<int16_t>(rightX + 18), static_cast<int16_t>(outLabelY + 2),
                  tr(lang, StrId::kClockOutdoor), true);

    const int16_t outValY = static_cast<int16_t>(outLabelY + blockGap);
    if (hasOut) {
        char outTemp[16];
        services::WeatherStore::formatTenths(state_->weather.tempTenths, outTemp, sizeof(outTemp), "");
        const uint16_t tw = gfx::drawDisplayNumerals(canvas, static_cast<int16_t>(rightX + 2), outValY,
                                                     outTemp, gfx::DisplayNumeralSize::kMedium, true);
        const int16_t unitX = static_cast<int16_t>(rightX + 4 + static_cast<int16_t>(tw));
        const int16_t baseY = static_cast<int16_t>(outValY + static_cast<int16_t>(medH) - 12);
        const uint16_t uw = uikit::drawDegreeC(canvas, font, unitX, baseY, true);
        const char* cond = state_->weather.condCode != 0u
                               ? services::i18n::weatherConditionName(lang, state_->weather.condCode)
                               : state_->weather.condition;
        if (cond && cond[0]) {
            const uint16_t cw = font.measureText(cond);
            const int16_t minCx = static_cast<int16_t>(unitX + static_cast<int16_t>(uw) + 4);
            const int16_t prefCx = static_cast<int16_t>(rightEnd - static_cast<int16_t>(cw));
            const int16_t cx = prefCx > minCx ? prefCx : minCx;
            if (rightEnd > cx + 8) {
                font.drawTextEllipsis(canvas, cx, baseY,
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
    const int16_t marginX = compositor::SystemBar::marginXFor(viewport);
    const int16_t indoorH = large ? 32 : 24;
    const int16_t bottomRuleY = static_cast<int16_t>(viewport.h - indoorH);
    const int16_t upperH = static_cast<int16_t>(bottomRuleY - top);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);

    if (!state_ || !state_->weather.hasData()) {
        // 24x24 icon paired with two 12px lines (line step 16) -> 40px group, centered vertically.
        const int16_t groupTop = static_cast<int16_t>(top + (upperH - 40) / 2);
        canvas.drawBitmap1BppProgmem(marginX, groupTop, gfx::icons::kWeather24, 24, 24, true);
        font.drawTextEllipsis(canvas, static_cast<int16_t>(marginX + 32), groupTop,
                              static_cast<uint16_t>(viewport.w - marginX * 2 - 32),
                              tr(lang, StrId::kWeatherNoData), true);
        font.drawTextEllipsis(canvas, static_cast<int16_t>(marginX + 32),
                              static_cast<int16_t>(groupTop + 16),
                              static_cast<uint16_t>(viewport.w - marginX * 2 - 32),
                              tr(lang, StrId::kWeatherSyncHint), true);
    } else {
        const auto& w = state_->weather;
        const int16_t splitX = static_cast<int16_t>((viewport.w * 45) / 100);

        // Left current-weather panel: 24px icon + medium bold temp + condition/city + range/humi
        const int16_t curY = large ? static_cast<int16_t>(top + (upperH - 76) / 2)
                                   : static_cast<int16_t>(top + 8);
        canvas.drawBitmap1BppProgmem(marginX, curY, weatherIconByCode(w.condCode, true), 24, 24, true);

        char tempNum[16];
        services::WeatherStore::formatTenths(w.tempTenths, tempNum, sizeof(tempNum), "");
        const uint8_t medH = gfx::displayNumeralsHeight(gfx::DisplayNumeralSize::kMedium);
        const uint16_t tw = gfx::drawDisplayNumerals(canvas, static_cast<int16_t>(marginX + 30),
                                                     static_cast<int16_t>(curY + 2),
                                                     tempNum, gfx::DisplayNumeralSize::kMedium, true);
        uikit::drawDegreeC(canvas, font,
                           static_cast<int16_t>(marginX + 32 + static_cast<int16_t>(tw)),
                           static_cast<int16_t>(curY + 2 + static_cast<int16_t>(medH) - 12), true);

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
            std::snprintf(line2, sizeof(line2), "%d/%d" "\xC2\xB0" "C",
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
            const int16_t rowStep = static_cast<int16_t>((upperH - 8) / 3);
            for (uint8_t i = 0; i < rows; ++i) {
                const int16_t slotY = static_cast<int16_t>(top + 4 + i * rowStep);
                const int16_t iconY = static_cast<int16_t>(slotY + (rowStep - 16) / 2);
                const int16_t textY = static_cast<int16_t>(slotY + (rowStep - 12) / 2);
                const char* dayLbl = w.dayLabelSlots[i] != 0u
                                         ? services::i18n::weatherDaySlotName(lang, w.dayLabelSlots[i])
                                         : w.days[i].label;
                if (!dayLbl || !dayLbl[0]) dayLbl = w.days[i].label;
                font.drawTextEllipsis(canvas, rx, textY, 34, dayLbl, true);
                canvas.drawBitmap1BppProgmem(static_cast<int16_t>(rx + 36), iconY,
                                             weatherIconByCode(w.dayCondCodes[i], false),
                                             16, 16, true);
                char rangeBuf[16];
                std::snprintf(rangeBuf, sizeof(rangeBuf), "%d/%d" "\xC2\xB0" "C",
                              static_cast<int>(w.days[i].lowC), static_cast<int>(w.days[i].highC));
                const uint16_t rw = font.measureText(rangeBuf);
                const int16_t rangeX = static_cast<int16_t>(rightEnd - static_cast<int16_t>(rw));
                font.drawText(canvas, rangeX, textY, rangeBuf, true);

                const char* dCond = w.dayCondCodes[i] != 0u
                                        ? services::i18n::weatherConditionName(lang, w.dayCondCodes[i])
                                        : w.days[i].cond;
                const int16_t condX = static_cast<int16_t>(rx + 56);
                if (dCond && dCond[0] && rangeX > condX + 12) {
                    font.drawTextEllipsis(canvas, condX, textY,
                                          static_cast<uint16_t>(rangeX - condX - 4), dCond, true);
                }
                if (i + 1u < rows) {
                    canvas.drawDottedHLine(rx, static_cast<int16_t>(slotY + rowStep - 1),
                                           static_cast<int16_t>(rightEnd - rx), 3, true);
                }
            }
        }
    }

    // Bottom horizontal divider + indoor sensor strip + clock switch cue
    canvas.drawHLine(marginX, bottomRuleY, static_cast<int16_t>(viewport.w - marginX * 2), true);
    const int16_t stripY = static_cast<int16_t>(bottomRuleY + (indoorH - 16) / 2);
    const int16_t stripTextY = static_cast<int16_t>(bottomRuleY + (indoorH - 12) / 2);
    canvas.drawBitmap1BppProgmem(marginX, stripY, gfx::icons::kThermometer16, 16, 16, true);

    int16_t stripRight = static_cast<int16_t>(viewport.w - marginX);
    const char* clkLbl = tr(lang, StrId::kLauncherClock);
    const uint16_t clkW = font.measureText(clkLbl);
    const int16_t clkX = static_cast<int16_t>(stripRight - static_cast<int16_t>(clkW));
    if (clkX > marginX + 110) {
        font.drawText(canvas, clkX, stripTextY, clkLbl, true);
        canvas.drawBitmap1BppProgmem(static_cast<int16_t>(clkX - 18), stripY,
                                     gfx::icons::kClock16, 16, 16, true);
        stripRight = static_cast<int16_t>(clkX - 24);
    }

    char inBuf[64];
    if (state_ && state_->indoorValid) {
        std::snprintf(inBuf, sizeof(inBuf), "%s %.1f" "\xC2\xB0" "C  %.0f%%",
                      tr(lang, StrId::kClockIndoor),
                      static_cast<double>(state_->indoorTempC),
                      static_cast<double>(state_->indoorHumiPct));
    } else {
        std::snprintf(inBuf, sizeof(inBuf), "%s --", tr(lang, StrId::kClockIndoor));
    }
    if (stripRight > marginX + 24) {
        font.drawTextEllipsis(canvas, static_cast<int16_t>(marginX + 20), stripTextY,
                              static_cast<uint16_t>(stripRight - (marginX + 20)), inBuf, true);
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

    const int16_t top = compositor::SystemBar::heightFor(viewport);
    const core::Rect content{0, top, viewport.w, static_cast<int16_t>(viewport.h - top)};
    const bool large = (viewport.h >= 200);
    const int16_t marginX = compositor::SystemBar::marginXFor(viewport);

    const int16_t maxQrW = static_cast<int16_t>((viewport.w * 40) / 100);
    const int16_t qrSide = content.h < maxQrW ? content.h : maxQrW;
    const int16_t divX = static_cast<int16_t>(viewport.w - qrSide - 4);
    const core::Rect qrArea{static_cast<int16_t>(divX + 2), content.y, qrSide, content.h};

    if (const runtime::TransferWorkspace* ws = workspace()) {
        if (ws->staConnecting) {
            const uint8_t prev = font.pixelSize();
            font.setTargetPixelSize(12);
            font.drawTextCentered(canvas, content.x, content.y + content.h / 2 - 6, content.w,
                                  tr(lang, StrId::kTransferConnecting), true);
            font.setTargetPixelSize(prev);
            return;
        }
        // Vertical 1px divider separating left info from right QR zone (ADR-0022).
        canvas.drawVLine(divX, static_cast<int16_t>(content.y + 4),
                         static_cast<int16_t>(content.h - 8), true);

        char payload[96];
        if (showWifiQr_ && ws->isApMode) {
            gfx::QrCode::formatWifiPayload(ws->apSsid, ws->apPass, payload, sizeof(payload));
        } else {
            std::snprintf(payload, sizeof(payload), "%s", ws->url);
        }
        const bool invertQr = config_ && config_->invertDisplayEnabled;
        const char* qrCaption = large ? (showWifiQr_ && ws->isApMode ? "Wi-Fi" : "Web") : nullptr;
        uikit::drawQrCard(canvas, font, qrArea, payload, qrCaption, invertQr);

        const uint16_t infoW = static_cast<uint16_t>(divX > marginX + 16 ? divX - marginX - 6 : 16);
        const uint8_t prevPx = font.pixelSize();
        font.setTargetPixelSize(12);

        // High-contrast inverted mode header strip with Lucide icon. Balance the left info block
        // vertically against the centered QR code, reserving space for the bottom hint strip.
        const int16_t badgeH = large ? 22 : 18;
        const int16_t medH = static_cast<int16_t>(
            gfx::displayNumeralsHeight(gfx::DisplayNumeralSize::kMedium));
        const int16_t infoBlockH = static_cast<int16_t>(badgeH + (large ? 14 : 6) + 15 + (large ? 26 : 18) + medH);
        const int16_t bandBottom = static_cast<int16_t>(viewport.h - (large ? 34 : 24));
        const int16_t availableInfoH = static_cast<int16_t>(bandBottom - content.y);
        const int16_t infoOffsetY = availableInfoH > infoBlockH ? (availableInfoH - infoBlockH) / 2 : 0;
        int16_t cy = static_cast<int16_t>(content.y + infoOffsetY);
        const core::Rect badgeRect{marginX, cy, static_cast<int16_t>(infoW), badgeH};
        canvas.fillRect(badgeRect, true);
        const uint8_t* modeIcon = (showWifiQr_ && ws->isApMode) ? gfx::icons::kWifi16 : gfx::icons::kLink16;
        canvas.drawBitmap1BppProgmem(static_cast<int16_t>(badgeRect.x + 4),
                                     static_cast<int16_t>(badgeRect.y + (badgeH - 16) / 2),
                                     modeIcon, 16, 16, false);
        const char* modeBadge = ws->isApMode
                                    ? tr(lang, showWifiQr_ ? StrId::kTransferQrWifi : StrId::kTransferQrWebAp)
                                    : tr(lang, StrId::kTransferQrWebSta);
        if (infoW > 28) {
            font.drawTextEllipsis(canvas, static_cast<int16_t>(badgeRect.x + 24),
                                  static_cast<int16_t>(badgeRect.y + (badgeH - 12) / 2),
                                  static_cast<uint16_t>(infoW - 28), modeBadge, false);
        }
        cy = static_cast<int16_t>(cy + badgeH + (large ? 14 : 6));

        char line[96];
        std::snprintf(line, sizeof(line), "%s: %s",
                      tr(lang, ws->isApMode ? StrId::kTransferApLabel : StrId::kTransferLanLabel),
                      ws->isApMode ? ws->apSsid : ws->staIp);
        font.drawTextEllipsis(canvas, marginX, cy, infoW, line, true);
        cy = static_cast<int16_t>(cy + (large ? 22 : 15));

        font.drawTextEllipsis(canvas, marginX, cy, infoW, ws->url, true);
        cy = static_cast<int16_t>(cy + (large ? 26 : 18));

        // Grouped 6-digit Pairing PIN rendered in bold display numerals for instant scanning.
        char pinFmt[16]{};
        if (std::strlen(ws->pairingPin) == 6u) {
            std::snprintf(pinFmt, sizeof(pinFmt), "%.3s %.3s", ws->pairingPin, ws->pairingPin + 3);
        } else {
            std::snprintf(pinFmt, sizeof(pinFmt), "%s", ws->pairingPin);
        }
        const char* pinLbl = tr(lang, StrId::kTransferPinLabel);
        const uint16_t lblW = font.measureText(pinLbl);
        const uint16_t pinW = gfx::measureDisplayNumerals(pinFmt, gfx::DisplayNumeralSize::kMedium);
        if (large) {
            font.drawText(canvas, marginX, cy, pinLbl, true);
            cy = static_cast<int16_t>(cy + 16);
            gfx::drawDisplayNumerals(canvas, marginX, cy, pinFmt, gfx::DisplayNumeralSize::kMedium, true);
            cy = static_cast<int16_t>(cy + medH);
        } else if (static_cast<uint16_t>(lblW + 8u + pinW) <= infoW) {
            font.drawText(canvas, marginX, static_cast<int16_t>(cy + medH - 12), pinLbl, true);
            gfx::drawDisplayNumerals(canvas, static_cast<int16_t>(marginX + static_cast<int16_t>(lblW) + 8),
                                     cy, pinFmt, gfx::DisplayNumeralSize::kMedium, true);
            cy = static_cast<int16_t>(cy + medH);
        } else {
            std::snprintf(line, sizeof(line), "%s: %s", pinLbl, pinFmt);
            font.drawTextEllipsis(canvas, marginX, cy, infoW, line, true);
            cy = static_cast<int16_t>(cy + 14);
        }

        const int16_t hintY = static_cast<int16_t>(viewport.h - (large ? 22 : 15));
        if (hintY > cy + 8) {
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

    template <size_t N>
    constexpr SettingsGroupDef(services::i18n::StrId title, const uint8_t* icon,
                               const SettingsScreen::SettingId (&entries)[N])
        : titleId(title), icon16(icon), items(entries), count(N) {
        static_assert(N <= 255, "Too many settings in one group");
    }
};

constexpr SettingsScreen::SettingId kGrpReadingItems[] INKSLIP_PROGMEM = {
    SettingsScreen::SettingId::kFontSize,
    SettingsScreen::SettingId::kExternalFont,
    SettingsScreen::SettingId::kUiFont,
    SettingsScreen::SettingId::kLayout,
    SettingsScreen::SettingId::kOrientation,
    SettingsScreen::SettingId::kSystemBar,
    SettingsScreen::SettingId::kKinsoku,
    SettingsScreen::SettingId::kWordWrap,
    SettingsScreen::SettingId::kAutoTurn,
    SettingsScreen::SettingId::kTurnCustom,
};
constexpr SettingsScreen::SettingId kGrpDisplayItems[] INKSLIP_PROGMEM = {
    SettingsScreen::SettingId::kFullCleanEvery,
    SettingsScreen::SettingId::kInvertDisplay,
    SettingsScreen::SettingId::kBatteryDisplay,
    SettingsScreen::SettingId::kBarClock,
    SettingsScreen::SettingId::kBarStorage,
    SettingsScreen::SettingId::kBarNetwork,
    SettingsScreen::SettingId::kBarBattery,
    SettingsScreen::SettingId::kManualClean,
    SettingsScreen::SettingId::kStorageClear,
};
constexpr SettingsScreen::SettingId kGrpTimeItems[] INKSLIP_PROGMEM = {
    SettingsScreen::SettingId::kRegion,
    SettingsScreen::SettingId::kTimeZone,
    SettingsScreen::SettingId::kClockFormat,
    SettingsScreen::SettingId::kClockMinimal,
    SettingsScreen::SettingId::kClockClean,
    SettingsScreen::SettingId::kAutoSync,
    SettingsScreen::SettingId::kManualTime,
};
constexpr SettingsScreen::SettingId kGrpPowerItems[] INKSLIP_PROGMEM = {
    SettingsScreen::SettingId::kStandbyMode,
    SettingsScreen::SettingId::kAutoSleep,
    SettingsScreen::SettingId::kLowPowerIdle,
    SettingsScreen::SettingId::kSleepNow,
};
constexpr SettingsScreen::SettingId kGrpSystemItems[] INKSLIP_PROGMEM = {
    SettingsScreen::SettingId::kLanguage,
    SettingsScreen::SettingId::kStartupScreen,
    SettingsScreen::SettingId::kFileManagerMode,
    SettingsScreen::SettingId::kQuickHold,
    SettingsScreen::SettingId::kRightKeyPin,
    SettingsScreen::SettingId::kRtcChip,
    SettingsScreen::SettingId::kSdEnabled,
    SettingsScreen::SettingId::kSdMaxFreq,
    SettingsScreen::SettingId::kBatteryCal,
    SettingsScreen::SettingId::kClearCache,
    SettingsScreen::SettingId::kHardwareInfo,
    SettingsScreen::SettingId::kSoftwareInfo,
    SettingsScreen::SettingId::kResetDefaults,
};

constexpr SettingsGroupDef kSettingsGroups[5] INKSLIP_PROGMEM = {
    {services::i18n::StrId::kSettingsGrpReading, gfx::icons::kType16, kGrpReadingItems},
    {services::i18n::StrId::kSettingsGrpDisplay, gfx::icons::kMoon16, kGrpDisplayItems},
    {services::i18n::StrId::kSettingsGrpTime, gfx::icons::kClock16, kGrpTimeItems},
    {services::i18n::StrId::kSettingsGrpPower, gfx::icons::kPower16, kGrpPowerItems},
    {services::i18n::StrId::kSettingsGrpSystem, gfx::icons::kInfo16, kGrpSystemItems},
};

SettingsGroupDef readSettingsGroup(uint8_t idx) {
    SettingsGroupDef grp{services::i18n::StrId::kSettingsTitle, nullptr, kGrpSystemItems};
    INKSLIP_PGM_MEMCPY(&grp, &kSettingsGroups[idx], sizeof(SettingsGroupDef));
    return grp;
}

SettingsScreen::SettingId readSettingsGroupItem(const SettingsGroupDef& grp, uint16_t index) {
    static_assert(sizeof(SettingsScreen::SettingId) == 1u, "SettingId must be 1 byte for PGM read");
    const uint16_t clamped = index < grp.count ? index : 0u;
    return static_cast<SettingsScreen::SettingId>(
        INKSLIP_PGM_READ_U8(reinterpret_cast<const uint8_t*>(grp.items) + clamped));
}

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

const char* batteryDisplayLabel(uint8_t val, services::i18n::Lang lang) {
    using services::i18n::StrId;
    using services::i18n::tr;
    switch (static_cast<services::BatteryDisplay>(val)) {
        case services::BatteryDisplay::kIcon: return tr(lang, StrId::kSettingsBatteryIcon);
        case services::BatteryDisplay::kPercent: return tr(lang, StrId::kSettingsBatteryPercent);
        case services::BatteryDisplay::kVoltage: return tr(lang, StrId::kSettingsBatteryVoltage);
        default: return tr(lang, StrId::kSettingsBatteryBoth);
    }
}

const char* settingsQuickHoldLabel(uint8_t val, services::i18n::Lang lang) {
    using services::i18n::StrId;
    using services::i18n::tr;
    switch (static_cast<services::QuickHoldAction>(val)) {
        case services::QuickHoldAction::kTransfer: return tr(lang, StrId::kSettingsQuickTransfer);
        case services::QuickHoldAction::kFullClean: return tr(lang, StrId::kSettingsQuickClean);
        case services::QuickHoldAction::kSleep:
        default: return tr(lang, StrId::kSettingsQuickSleep);
    }
}

const char* settingsRightKeyPinLabel(uint8_t val, services::i18n::Lang lang) {
    switch (static_cast<services::RightKeyPin>(val)) {
        case services::RightKeyPin::kGpio3: return "GPIO3";
        case services::RightKeyPin::kGpio5: return "GPIO5";
        case services::RightKeyPin::kAuto:
        default: return services::i18n::tr(lang, services::i18n::StrId::kCommonAuto);
    }
}

const char* settingsSdMaxFreqLabel(uint8_t val, services::i18n::Lang lang) {
    using services::i18n::StrId;
    using services::i18n::tr;
    switch (static_cast<services::SdMaxFrequency>(val)) {
        case services::SdMaxFrequency::k1MHz: return tr(lang, StrId::kSettingsSdFreq1MHz);
        case services::SdMaxFrequency::k400kHz: return tr(lang, StrId::kSettingsSdFreq400kHz);
        case services::SdMaxFrequency::k4MHz:
        default: return tr(lang, StrId::kSettingsSdFreq4MHz);
    }
}

const char* settingsFileManagerModeLabel(uint8_t val, services::i18n::Lang lang) {
    return val == static_cast<uint8_t>(services::FileManagerMode::kSimple)
               ? services::i18n::tr(lang, services::i18n::StrId::kSettingsFmSimple)
               : services::i18n::tr(lang, services::i18n::StrId::kSettingsFmDirectory);
}

const char* resetReasonLabel(services::i18n::Lang lang, uint8_t code) {
    using services::i18n::StrId;
    using services::i18n::tr;
    switch (static_cast<services::ResetReason>(code)) {
        case services::ResetReason::kPowerOn: return tr(lang, StrId::kDeviceRstPower);
        case services::ResetReason::kDeepSleepWake: return tr(lang, StrId::kDeviceRstDeep);
        case services::ResetReason::kSoftwareReset: return tr(lang, StrId::kDeviceRstSoft);
        case services::ResetReason::kWatchdog: return tr(lang, StrId::kDeviceRstWdt);
        case services::ResetReason::kException: return tr(lang, StrId::kDeviceRstExc);
        case services::ResetReason::kExternalReset: return tr(lang, StrId::kDeviceRstExt);
        default: return tr(lang, StrId::kDeviceRstUnknown);
    }
}

void formatKbSize(char* out, size_t cap, uint32_t bytes) {
    std::snprintf(out, cap, "%lu KB", static_cast<unsigned long>(bytes / 1024u));
}

void formatMbSize(char* out, size_t cap, uint64_t bytes) {
    const uint32_t mb = static_cast<uint32_t>(bytes / (1024u * 1024u));
    std::snprintf(out, cap, "%lu MB", static_cast<unsigned long>(mb));
}

// Deterministic bounded scan of user/SD external font files (each local buffer <= 256 B).
// Visits (index 1..maxOpts-1, fullPath) for each discovered .rfnt file plus activePath if custom.
template <typename Visitor>
void visitExternalFontCandidates(const vfs::MountTable& vfs, const core::ISdStorage* sdStorage,
                                 const char* activePath, Visitor&& visit) {
    uint8_t idx = 1u;
    bool activeSeen = (!activePath || activePath[0] == '\0');
    core::VfsDirEntry entries[3]{};  // 3 * ~72 B = 216 B (< 256 B stack limit)
    char fullPath[96]{};

    auto scanDir = [&](const char* dir) {
        if (idx >= uikit::OptionPicker::kMaxOptions) return;
        const size_t n = vfs.listDir(dir, entries, 3u);
        for (size_t i = 0; i < n && idx < uikit::OptionPicker::kMaxOptions; ++i) {
            if (entries[i].isDir || !vfs::hasExtensionIgnoreCase(entries[i].name, ".rfnt")) continue;
            if (!vfs::joinPath(dir, entries[i].name, fullPath, sizeof(fullPath))) continue;
            if (!activeSeen && std::strcmp(activePath, fullPath) == 0) activeSeen = true;
            visit(idx, fullPath);
            ++idx;
        }
    };
    scanDir(vfs::kFontsDir);
    if (sdStorage) {
        const uint8_t count = sdStorage->partitionCount();
        for (uint8_t i = 0u; i < count && idx < uikit::OptionPicker::kMaxOptions; ++i) {
            core::PartitionInfo info{};
            if (!sdStorage->partitionAt(i, info) || info.state != core::PartitionState::kMounted) continue;
            char sdFonts[48]{};
            if (std::snprintf(sdFonts, sizeof(sdFonts), "%s/fonts", info.path) > 0) scanDir(sdFonts);
        }
    }
    if (!activeSeen && idx < uikit::OptionPicker::kMaxOptions) {
        visit(idx, activePath);
    }
}
}  // namespace

const char* SettingsScreen::barTitle() const {
    const auto lang = activeLang(cfg_);
    if (infoPage_ == 1u) return services::i18n::tr(lang, services::i18n::StrId::kDeviceHwTitle);
    if (infoPage_ == 2u) return services::i18n::tr(lang, services::i18n::StrId::kDeviceSwTitle);
    if (activeGroup_ >= 0 && activeGroup_ < static_cast<int8_t>(kGroupCount)) {
        return services::i18n::tr(lang, readSettingsGroup(static_cast<uint8_t>(activeGroup_)).titleId);
    }
    return services::i18n::tr(lang, services::i18n::StrId::kSettingsTitle);
}

uint16_t SettingsScreen::activeItemCount() const {
    if (infoPage_ == 1u) return 19u;
    if (infoPage_ == 2u) return 17u;
    if (infoPage_ != 0u) return 0u;
    if (activeGroup_ >= 0 && activeGroup_ < static_cast<int8_t>(kGroupCount)) {
        return readSettingsGroup(static_cast<uint8_t>(activeGroup_)).count;
    }
    return kGroupCount;
}

SettingsScreen::SettingId SettingsScreen::settingAt(uint16_t index) const {
    if (infoPage_ != 0u || activeGroup_ < 0 || activeGroup_ >= static_cast<int8_t>(kGroupCount)) {
        return SettingId::kLanguage;
    }
    const auto grp = readSettingsGroup(static_cast<uint8_t>(activeGroup_));
    return readSettingsGroupItem(grp, index);
}

void SettingsScreen::onEnter(runtime::ScreenContext& ctx) {
    cfg_ = &ctx.config;
    autoTurn_ = &ctx.autoTurn;
    state_ = &ctx.state;
    sdStorage_ = ctx.sdStorage;
    activeGroup_ = -1;
    infoPage_ = 0u;
    savedGroupFocus_ = 0u;
    syncList(ctx.compositor.viewport());
    list_.setSelected(0u);
    refreshInfoStats(ctx);
}

void SettingsScreen::onResume(runtime::ScreenContext& ctx) {
    cfg_ = &ctx.config;
    autoTurn_ = &ctx.autoTurn;
    state_ = &ctx.state;
    sdStorage_ = ctx.sdStorage;
    syncList(ctx.compositor.viewport());
    refreshInfoStats(ctx);
}

void SettingsScreen::refreshInfoStats(runtime::ScreenContext& ctx) {
    uptimeSecs_ = ctx.state.nowMs / 1000u;
    services::DiagnosticsSnapshot snap{};
    if (ctx.updateDiagnostics(snap)) {
        resetReason_ = static_cast<uint8_t>(snap.resetReason);
        freeHeapKb_ = snap.memory.freeHeapBytes / 1024u;
        maxBlockKb_ = snap.memory.largestFreeBlockBytes / 1024u;
        minHeapKb_ = snap.memory.minFreeHeapBytes / 1024u;
        stackKb_ = snap.memory.stackHeadroomBytes / 1024u;
        heapValid_ = snap.memory.heapValid;
        stackValid_ = snap.memory.stackValid;
        partialRefreshes_ = snap.partialRefreshes;
        fullRefreshes_ = snap.fullRefreshes;
        panelFailures_ = snap.panelFailures;
        cmdOverflows_ = snap.commandQueueOverflows;
    }

    partCount_ = 0u;
    uint64_t sdTotalBytes = 0u;
    uint64_t sdFreeBytes = 0u;
    if (sdStorage_) {
        sdStorage_->refreshStorageStats();
        partCount_ = sdStorage_->partitionCount();
        const uint8_t limit = partCount_ > 4u ? 4u : partCount_;
        for (uint8_t i = 0u; i < limit; ++i) {
            core::PartitionInfo info{};
            if (sdStorage_->partitionAt(i, info) &&
                info.state == core::PartitionState::kMounted) {
                sdTotalBytes += info.totalBytes;
                sdFreeBytes += info.freeBytes;
            }
        }
    }
    sdTotalMb_ = static_cast<uint32_t>(sdTotalBytes / (1024u * 1024u));
    sdFreeMb_ = static_cast<uint32_t>(sdFreeBytes / (1024u * 1024u));
    const core::StorageStats lfs = ctx.vfs.storageStats("/");
    lfsTotalKb_ = lfs.mounted ? static_cast<uint32_t>(lfs.totalBytes / 1024u) : 0u;
    lfsFreeKb_ = (lfs.mounted && lfs.totalBytes >= lfs.usedBytes)
                     ? static_cast<uint32_t>((lfs.totalBytes - lfs.usedBytes) / 1024u) : 0u;
}

void SettingsScreen::enterInfoPage(uint8_t page, runtime::ScreenContext& ctx) {
    savedGroupFocus_ = list_.selected();
    infoPage_ = page;
    list_.configure({}, 0u);
    syncList(ctx.compositor.viewport());
    list_.setSelected(0u);
    refreshInfoStats(ctx);
    ctx.compositor.invalidateFull(false);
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
    state_ = &ctx.state;
    sdStorage_ = ctx.sdStorage;
    const auto lang = activeLang(cfg_);
    using services::i18n::StrId;
    using services::i18n::tr;

    if (infoPage_ != 0u) {
        if (ev.type != core::EventType::kAction) return;
        if (ev.data.action == core::Action::kPrev || ev.data.action == core::Action::kNext) {
            const auto d = list_.moveFocus(ev.data.action == core::Action::kNext ? 1 : -1);
            if (d.changed) ctx.compositor.invalidate(d.damage);
        } else if (ev.data.action == core::Action::kConfirm) {
            refreshInfoStats(ctx);
            ctx.compositor.invalidate(list_.area());
        } else if (ev.data.action == core::Action::kBack) {
            const uint8_t closedPage = infoPage_;
            infoPage_ = 0u;
            activeGroup_ = static_cast<int8_t>(kGroupCount - 1u);
            syncList(ctx.compositor.viewport());
            uint16_t target = 0u;
            for (uint16_t i = 0u; i < activeItemCount(); ++i) {
                const SettingId id = settingAt(i);
                if ((closedPage == 1u && id == SettingId::kHardwareInfo) ||
                    (closedPage == 2u && id == SettingId::kSoftwareInfo)) {
                    target = i;
                    break;
                }
            }
            list_.setSelected(target);
            ctx.compositor.invalidateFull(false);
        }
        return;
    }

    auto save = [&]() {
        if (!ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig))) {
            ctx.compositor.showToast(tr(lang, StrId::kErrorSaveFailed), ctx.state.nowMs);
        }
    };
    auto stepper = [&](uint16_t id, StrId label, int16_t value, int16_t lo, int16_t hi,
                       int16_t step = 1, const char* unit = "") {
        ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::StepperDialog>(
            id, tr(lang, label), value, lo, hi, step, unit));
    };
    if (ev.type == core::EventType::kDialogResult) {
        if (!ev.data.dialog.accepted) return;
        const int16_t v = ev.data.dialog.value;
        switch (ev.data.dialog.requestId) {
            case kDlgLanguage:
                if (v >= 0 && v < static_cast<int16_t>(services::i18n::Lang::kCount)) {
                    ctx.config.locale = static_cast<uint8_t>(v);
                    save();
                }
                break;
            case kDlgLayout:
                if (v >= 0 && v <= 3 && v != ctx.config.readingLayout) {
                    ctx.config.readingLayout = static_cast<uint8_t>(v);
                    save();
                }
                break;
            case kDlgOrientation:
                if (v >= 0 && v <= 1 && v != ctx.config.readingOrientation) {
                    ctx.config.readingOrientation = static_cast<uint8_t>(v);
                    save();
                }
                break;
            case kDlgStartupScreen:
                if (v >= 0 && v <= 2 && v != ctx.config.startupScreen) {
                    ctx.config.startupScreen = static_cast<uint8_t>(v);
                    save();
                }
                break;
            case kDlgRegion:
                if (v >= 0 && v <= 2 && v != ctx.config.timeRegion) {
                    ctx.config.timeRegion = static_cast<uint8_t>(v);
                    save();
                }
                break;
            case kDlgRtcChip:
                if (v >= 0 && v <= 1 && v != ctx.config.rtcChip) {
                    ctx.config.rtcChip = static_cast<uint8_t>(v);
                    save();
                }
                break;
            case kDlgClockFormat:
                if (v >= 0 && v <= 1) {
                    const bool use12h = v == 1;
                    if (use12h != ctx.config.clock12HourEnabled) {
                        ctx.config.clock12HourEnabled = use12h;
                        save();
                    }
                }
                break;
            case kDlgFontSize:
                if (v >= 0 && static_cast<size_t>(v) < services::kReaderFontSizeCount) {
                    ctx.config.readingFontSizePx = services::kReaderFontSizes[v];
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                }
                break;
            case kDlgExternalFont:
                if (v == 0) {
                    ctx.config.readingFontPath[0] = '\0';
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                } else if (v > 0) {
                    char picked[sizeof(ctx.config.readingFontPath)]{};
                    visitExternalFontCandidates(ctx.vfs, ctx.sdStorage, ctx.config.readingFontPath,
                                                [&](uint8_t idx, const char* path) {
                                                    if (static_cast<int16_t>(idx) == v) {
                                                        std::snprintf(picked, sizeof(picked), "%s", path);
                                                    }
                                                });
                    if (picked[0] != '\0') {
                        std::snprintf(ctx.config.readingFontPath, sizeof(ctx.config.readingFontPath),
                                      "%s", picked);
                        ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                    }
                }
                break;
            case kDlgUiFont:
                if (v == 0) {
                    ctx.config.uiFontPath[0] = '\0';
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                } else if (v > 0) {
                    char picked[sizeof(ctx.config.uiFontPath)]{};
                    visitExternalFontCandidates(ctx.vfs, ctx.sdStorage, ctx.config.uiFontPath,
                                                [&](uint8_t idx, const char* path) {
                                                    if (static_cast<int16_t>(idx) == v) {
                                                        std::snprintf(picked, sizeof(picked), "%s", path);
                                                    }
                                                });
                    if (picked[0] != '\0') {
                        std::snprintf(ctx.config.uiFontPath, sizeof(ctx.config.uiFontPath),
                                      "%s", picked);
                        ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                    }
                }
                break;
            case kDlgFullCleanEvery:
                if (v >= 1 && v <= 100) {
                    ctx.config.fullCleanIntervalPages = static_cast<uint16_t>(v);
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
            case kDlgTimeZone:
                if (v >= -720 && v <= 840) {
                    ctx.config.utcOffsetMinutes = v;
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                }
                break;
            case kDlgQuickHold:
                if (v >= 0 && v <= 2) {
                    ctx.config.quickHoldAction = static_cast<uint8_t>(v);
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                }
                break;
            case kDlgRightKeyPin:
                if (v >= 0 && v <= 2) {
                    ctx.config.rightKeyPin = static_cast<uint8_t>(v);
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                }
                break;
            case kDlgSdMaxFreq:
                if (v >= 0 && v <= 2) {
                    ctx.config.sdMaxFrequency = static_cast<uint8_t>(v);
                    save();
                }
                break;
            case kDlgFileManagerMode:
                if (v >= 0 && v <= 1) {
                    ctx.config.fileManagerMode = static_cast<uint8_t>(v);
                    save();
                }
                break;
            case kDlgBatteryDisplay:
                if (v >= 0 && v < 4 && v != ctx.config.batteryDisplay) {
                    ctx.config.batteryDisplay = static_cast<uint8_t>(v);
                    if (!ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig))) {
                        ctx.compositor.showToast(tr(lang, StrId::kErrorSaveFailed), ctx.state.nowMs);
                    }
                }
                break;
            case kDlgBatteryCal:
                if (v >= -500 && v <= 500) {
                    ctx.config.batteryCalibrationMv = v;
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                }
                break;
            case kDlgClockClean:
                if (v >= 1 && v <= 120 && v != ctx.config.clockFullCleanMinutes) {
                    ctx.config.clockFullCleanMinutes = static_cast<uint8_t>(v);
                    save();
                }
                break;
            case kDlgYear:
                editUtc_.year = v;
                stepper(kDlgMonth, StrId::kSettingsMonth, editUtc_.month, 1, 12);
                break;
            case kDlgMonth: {
                editUtc_.month = v;
                const auto day = editUtc_.day;
                editUtc_.day = 31;
                while (editUtc_.day > 28 && !editUtc_.valid()) --editUtc_.day;
                const auto maxDay = editUtc_.day;
                stepper(kDlgDay, StrId::kSettingsDay, day > maxDay ? maxDay : day, 1, maxDay);
                break;
            }
            case kDlgDay:
                editUtc_.day = v;
                stepper(kDlgHour, StrId::kSettingsHour, editUtc_.hour, 0, 23);
                break;
            case kDlgHour:
                editUtc_.hour = v;
                stepper(kDlgMinute, StrId::kSettingsMinute, editUtc_.minute, 0, 59);
                break;
            case kDlgMinute: {
                editUtc_.minute = v;
                editUtc_.second = 0;
                auto command = core::Command::simple(core::CommandType::kSetUtc);
                if (editUtc_.valid()) command.utcSeconds = editUtc_.seconds();
                if (!editUtc_.valid() || !ctx.commands.push(command)) {
                    ctx.compositor.showToast(tr(lang, StrId::kSettingsSyncFailed), ctx.state.nowMs);
                }
                break;
            }
            case kDlgTurnCustom:
            case kDlgAutoTurn: {
                if (ev.data.dialog.requestId == kDlgAutoTurn &&
                    (v < 0 || static_cast<size_t>(v) >= services::AutoTurnController::kPresetCount)) break;
                const auto sec = ev.data.dialog.requestId == kDlgTurnCustom
                                     ? v : services::AutoTurnController::kPresets[v];
                if (sec != ctx.config.autoTurnIntervalSeconds && (sec == 0 || (sec >= 10 && sec <= 120 && sec % 5 == 0))) {
                    ctx.config.autoTurnIntervalSeconds = static_cast<uint8_t>(sec);
                    save();
                }
                break;
            }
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
                        if (services::kReaderFontSizes[i] == ctx.config.readingFontSizePx) cur = i;
                    }
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgFontSize, tr(lang, StrId::kSettingsFontSize), sizes, 6u, cur));
                    break;
                }
                case SettingId::kExternalFont: {
                    char optBuf[uikit::OptionPicker::kMaxOptions][20]{};
                    const char* opts[uikit::OptionPicker::kMaxOptions]{};
                    std::snprintf(optBuf[0], sizeof(optBuf[0]), "%s",
                                  tr(lang, StrId::kSettingsFontDefault));
                    opts[0] = optBuf[0];
                    uint8_t count = 1u;
                    uint8_t cur = 0u;
                    visitExternalFontCandidates(ctx.vfs, ctx.sdStorage, ctx.config.readingFontPath,
                                                [&](uint8_t idx, const char* path) {
                                                    if (idx < uikit::OptionPicker::kMaxOptions) {
                                                        std::snprintf(optBuf[idx], sizeof(optBuf[idx]),
                                                                      "%s", vfs::baseName(path));
                                                        opts[idx] = optBuf[idx];
                                                        if (ctx.config.readingFontPath[0] != '\0' &&
                                                            std::strcmp(ctx.config.readingFontPath, path) == 0) {
                                                            cur = idx;
                                                        }
                                                        if (idx + 1u > count) count = static_cast<uint8_t>(idx + 1u);
                                                    }
                                                });
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgExternalFont, tr(lang, StrId::kSettingsFont), opts, count, cur));
                    break;
                }
                case SettingId::kUiFont: {
                    char optBuf[uikit::OptionPicker::kMaxOptions][20]{};
                    const char* opts[uikit::OptionPicker::kMaxOptions]{};
                    std::snprintf(optBuf[0], sizeof(optBuf[0]), "%s",
                                  tr(lang, StrId::kSettingsFontDefault));
                    opts[0] = optBuf[0];
                    uint8_t count = 1u;
                    uint8_t cur = 0u;
                    visitExternalFontCandidates(ctx.vfs, ctx.sdStorage, ctx.config.uiFontPath,
                                                [&](uint8_t idx, const char* path) {
                                                    if (idx < uikit::OptionPicker::kMaxOptions) {
                                                        std::snprintf(optBuf[idx], sizeof(optBuf[idx]),
                                                                      "%s", vfs::baseName(path));
                                                        opts[idx] = optBuf[idx];
                                                        if (ctx.config.uiFontPath[0] != '\0' &&
                                                            std::strcmp(ctx.config.uiFontPath, path) == 0) {
                                                            cur = idx;
                                                        }
                                                        if (idx + 1u > count) count = static_cast<uint8_t>(idx + 1u);
                                                    }
                                                });
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgUiFont, tr(lang, StrId::kSettingsUiFont), opts, count, cur));
                    break;
                }
                case SettingId::kLayout: {
                    const char* labels[4];
                    for (uint8_t i = 0; i < 4u; ++i) labels[i] = settingsLayoutLabel(i, lang);
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgLayout, tr(lang, StrId::kSettingsLayout), labels, 4u,
                        ctx.config.readingLayout < 4u ? ctx.config.readingLayout : 0u));
                    break;
                }
                case SettingId::kOrientation: {
                    const char* labels[2] = {
                        tr(lang, StrId::kSettingsOrientLand),
                        tr(lang, StrId::kSettingsOrientPort),
                    };
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgOrientation, tr(lang, StrId::kSettingsOrientation), labels, 2u,
                        ctx.config.readingOrientation < 2u ? ctx.config.readingOrientation : 0u));
                    break;
                }
                case SettingId::kSystemBar:
                    ctx.config.readerStatusBarEnabled = !ctx.config.readerStatusBarEnabled;
                    save();
                    ctx.compositor.invalidate(list_.rowRect(list_.selected()));
                    break;
                case SettingId::kKinsoku:
                    ctx.config.kinsokuEnabled = !ctx.config.kinsokuEnabled;
                    save();
                    ctx.compositor.invalidate(list_.rowRect(list_.selected()));
                    break;
                case SettingId::kWordWrap:
                    ctx.config.asciiWordWrapEnabled = !ctx.config.asciiWordWrapEnabled;
                    save();
                    ctx.compositor.invalidate(list_.rowRect(list_.selected()));
                    break;
                case SettingId::kFullCleanEvery:
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::StepperDialog>(
                        kDlgFullCleanEvery, tr(lang, StrId::kSettingsFullClean),
                        static_cast<int16_t>(ctx.config.fullCleanIntervalPages), 1, 100, 5, "p"));
                    break;
                case SettingId::kInvertDisplay:
                    ctx.config.invertDisplayEnabled = !ctx.config.invertDisplayEnabled;
                    save();
                    ctx.compositor.invalidate(list_.rowRect(list_.selected()));
                    break;
                case SettingId::kBatteryDisplay: {
                    const char* labels[4];
                    for (uint8_t i = 0; i < 4; ++i) labels[i] = batteryDisplayLabel(i, lang);
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgBatteryDisplay, tr(lang, StrId::kSettingsBatteryDisplay),
                        labels, 4u, ctx.config.batteryDisplay));
                    break;
                }
                case SettingId::kSleepNow:
                    if (!ctx.commands.push(core::Command::sleep(core::SleepReason::kManual))) {
                        ctx.compositor.showToast(tr(lang, StrId::kErrorStandbyFailed), ctx.state.nowMs);
                    }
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
                case SettingId::kLowPowerIdle:
                    ctx.config.lowPowerIdleEnabled = !ctx.config.lowPowerIdleEnabled;
                    save();
                    ctx.compositor.invalidate(list_.rowRect(list_.selected()));
                    break;
                case SettingId::kTimeZone:
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::StepperDialog>(
                        kDlgTimeZone, tr(lang, StrId::kSettingsTimeZone),
                        ctx.config.utcOffsetMinutes, -720, 840, 30, "",
                        uikit::StepperFormat::kUtcOffset));
                    break;
                case SettingId::kQuickHold: {
                    const char* actions[] = {
                        tr(lang, StrId::kSettingsQuickSleep),
                        tr(lang, StrId::kSettingsQuickTransfer),
                        tr(lang, StrId::kSettingsQuickClean),
                    };
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgQuickHold, tr(lang, StrId::kSettingsQuickHold), actions, 3u,
                        ctx.config.quickHoldAction < 3u ? ctx.config.quickHoldAction : 0u));
                    break;
                }
                case SettingId::kRightKeyPin: {
                    const char* pins[] = {
                        tr(lang, StrId::kCommonAuto),
                        "GPIO3",
                        "GPIO5",
                    };
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgRightKeyPin, tr(lang, StrId::kSettingsRightKeyPin), pins, 3u,
                        ctx.config.rightKeyPin < 3u ? ctx.config.rightKeyPin : 0u));
                    break;
                }
                case SettingId::kRtcChip: {
                    const char* chips[2] = {"BL8025T", "RX8025T"};
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgRtcChip, tr(lang, StrId::kSettingsRtcChip), chips, 2u,
                        ctx.config.rtcChip < 2u ? ctx.config.rtcChip : 0u));
                    break;
                }
                case SettingId::kSdEnabled:
                    ctx.config.sdEnabled = !ctx.config.sdEnabled;
                    save();
                    ctx.compositor.invalidate(list_.rowRect(list_.selected()));
                    break;
                case SettingId::kSdMaxFreq: {
                    const char* freqs[] = {
                        tr(lang, StrId::kSettingsSdFreq4MHz),
                        tr(lang, StrId::kSettingsSdFreq1MHz),
                        tr(lang, StrId::kSettingsSdFreq400kHz),
                    };
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgSdMaxFreq, tr(lang, StrId::kSettingsSdMaxFreq), freqs, 3u,
                        ctx.config.sdMaxFrequency < 3u ? ctx.config.sdMaxFrequency : 0u));
                    break;
                }
                case SettingId::kFileManagerMode: {
                    const char* modes[] = {
                        tr(lang, StrId::kSettingsFmDirectory),
                        tr(lang, StrId::kSettingsFmSimple),
                    };
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgFileManagerMode, tr(lang, StrId::kSettingsFileManagerMode), modes, 2u,
                        ctx.config.fileManagerMode < 2u ? ctx.config.fileManagerMode : 0u));
                    break;
                }
                case SettingId::kBatteryCal:
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::StepperDialog>(
                        kDlgBatteryCal, tr(lang, StrId::kSettingsBatteryCal),
                        ctx.config.batteryCalibrationMv, -500, 500, 10, "mV",
                        uikit::StepperFormat::kSigned));
                    break;
                case SettingId::kBarClock:
                    ctx.config.systemBarClockEnabled = !ctx.config.systemBarClockEnabled;
                    save();
                    break;
                case SettingId::kBarStorage:
                    ctx.config.systemBarSdEnabled = !ctx.config.systemBarSdEnabled;
                    save();
                    break;
                case SettingId::kBarNetwork:
                    ctx.config.systemBarNetworkEnabled = !ctx.config.systemBarNetworkEnabled;
                    save();
                    break;
                case SettingId::kBarBattery:
                    ctx.config.systemBarBatteryEnabled = !ctx.config.systemBarBatteryEnabled;
                    save();
                    break;
                case SettingId::kClockFormat: {
                    const char* formats[2] = {"24h", "12h"};
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgClockFormat, tr(lang, StrId::kSettingsClockFormat), formats, 2u,
                        ctx.config.clock12HourEnabled ? 1u : 0u));
                    break;
                }
                case SettingId::kClockMinimal:
                    ctx.config.clockMinimalEnabled = !ctx.config.clockMinimalEnabled;
                    save();
                    break;
                case SettingId::kAutoSync:
                    ctx.config.autoTimeSyncEnabled = !ctx.config.autoTimeSyncEnabled;
                    save();
                    break;
                case SettingId::kManualTime:
                    editUtc_ = ctx.state.timeValid ? telemetry::DateTime::fromSeconds(ctx.state.utcSeconds)
                                                    : telemetry::DateTime{2026, 1, 1};
                    stepper(kDlgYear, StrId::kSettingsYear, editUtc_.year, 2020, 2099);
                    break;
                case SettingId::kTurnCustom:
                    stepper(kDlgTurnCustom, StrId::kSettingsTurnCustom,
                            ctx.config.autoTurnIntervalSeconds ? ctx.config.autoTurnIntervalSeconds : 15, 10, 120, 5, "s");
                    break;
                case SettingId::kClockClean:
                    stepper(kDlgClockClean, StrId::kSettingsClockClean, ctx.config.clockFullCleanMinutes,
                            1, 120, 1, "min");
                    break;
                case SettingId::kRegion: {
                    const char* regions[3] = {
                        tr(lang, StrId::kSettingsFixed),
                        tr(lang, StrId::kSettingsShanghai),
                        tr(lang, StrId::kSettingsBerlin),
                    };
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgRegion, tr(lang, StrId::kSettingsRegion), regions, 3u,
                        ctx.config.timeRegion < 3u ? ctx.config.timeRegion : 0u));
                    break;
                }
                case SettingId::kStartupScreen: {
                    const char* modes[3] = {
                        tr(lang, StrId::kSettingsStartupLauncher),
                        tr(lang, StrId::kSettingsStartupReader),
                        tr(lang, StrId::kSettingsStartupLast),
                    };
                    ctx.compositor.setOverlay(ctx.overlaySlot.emplace<uikit::OptionPicker>(
                        kDlgStartupScreen, tr(lang, StrId::kSettingsStartupScreen), modes, 3u,
                        ctx.config.startupScreen < 3u ? ctx.config.startupScreen : 0u));
                    break;
                }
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
                case SettingId::kHardwareInfo:
                    enterInfoPage(1u, ctx);
                    break;
                case SettingId::kSoftwareInfo:
                    enterInfoPage(2u, ctx);
                    break;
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
    if (infoPage_ != 0u) {
        // Buffers must outlive the lambda call: ListView::drawRow dereferences the returned pointers
        // after the fetch callback has returned.
        char valBuf[40] = {};
        char auxBuf[32] = {};
        list_.render(canvas, font, damage, [&](uint16_t idx) -> uikit::ListItemView {
            return infoItem(idx, valBuf, sizeof(valBuf), auxBuf, sizeof(auxBuf));
        });
        return;
    }

    char valBuf[36] = {};

    if (activeGroup_ < 0) {
        list_.render(canvas, font, damage, [&](uint16_t idx) -> uikit::ListItemView {
            const auto grp = readSettingsGroup(static_cast<uint8_t>(idx < kGroupCount ? idx : 0u));
            valBuf[0] = '\0';
            switch (idx) {
                case 0:
                    std::snprintf(valBuf, sizeof(valBuf), "%upx / %s",
                                  static_cast<unsigned>(cfg_ ? cfg_->readingFontSizePx : 12u),
                                  settingsLayoutLabel(cfg_ ? cfg_->readingLayout : 0u, lang));
                    break;
                case 1:
                    std::snprintf(valBuf, sizeof(valBuf), tr(lang, StrId::kCommonEveryPagesFmt),
                                  static_cast<unsigned>(cfg_ ? cfg_->fullCleanIntervalPages : 10u));
                    break;
                case 2:
                    if (cfg_ && cfg_->timeRegion != static_cast<uint8_t>(services::TimeRegion::kFixed)) {
                        const bool shanghai = cfg_->timeRegion == static_cast<uint8_t>(services::TimeRegion::kShanghai);
                        std::snprintf(valBuf, sizeof(valBuf), "%s",
                                      tr(lang, shanghai ? StrId::kSettingsShanghai : StrId::kSettingsBerlin));
                    } else {
                        formatUtcZone(valBuf, sizeof(valBuf), cfg_ ? cfg_->utcOffsetMinutes : 0);
                    }
                    break;
                case 3: {
                    const uint16_t mins = cfg_ ? cfg_->autoSleepMinutes : 10u;
                    if (mins == 0u) {
                        std::snprintf(valBuf, sizeof(valBuf), "%s", tr(lang, StrId::kCommonOff));
                    } else {
                        std::snprintf(valBuf, sizeof(valBuf), tr(lang, StrId::kCommonMinutesFmt),
                                      static_cast<unsigned>(mins));
                    }
                    break;
                }
                case 4:
                default:
                    std::snprintf(valBuf, sizeof(valBuf), "%s", services::i18n::localeNativeName(lang));
                    break;
            }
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
                              static_cast<unsigned>(cfg_ ? cfg_->readingFontSizePx : 12u));
                return {tr(lang, StrId::kSettingsFontSize), valBuf, gfx::icons::kType16, false, true};
            case SettingId::kExternalFont:
                if (cfg_ && cfg_->readingFontPath[0] != '\0') {
                    std::snprintf(valBuf, sizeof(valBuf), "%.20s", vfs::baseName(cfg_->readingFontPath));
                } else {
                    std::snprintf(valBuf, sizeof(valBuf), "%s", tr(lang, StrId::kSettingsFontDefault));
                }
                return {tr(lang, StrId::kSettingsFont), valBuf, gfx::icons::kType16,
                        cfg_ && cfg_->readingFontPath[0] != '\0', true};
            case SettingId::kUiFont:
                if (cfg_ && cfg_->uiFontPath[0] != '\0') {
                    std::snprintf(valBuf, sizeof(valBuf), "%.20s", vfs::baseName(cfg_->uiFontPath));
                } else {
                    std::snprintf(valBuf, sizeof(valBuf), "%s", tr(lang, StrId::kSettingsFontDefault));
                }
                return {tr(lang, StrId::kSettingsUiFont), valBuf, gfx::icons::kType16,
                        cfg_ && cfg_->uiFontPath[0] != '\0', true};
            case SettingId::kLayout:
                return {tr(lang, StrId::kSettingsLayout),
                        settingsLayoutLabel(cfg_ ? cfg_->readingLayout : 0u, lang),
                        gfx::icons::kList16, false, true};
            case SettingId::kOrientation:
                return {tr(lang, StrId::kSettingsOrientation),
                        (cfg_ && cfg_->readingOrientation == 1u) ? tr(lang, StrId::kSettingsOrientPort)
                                                          : tr(lang, StrId::kSettingsOrientLand),
                        gfx::icons::kRotateCcw16, false, true};
            case SettingId::kSystemBar: {
                const bool on = cfg_ && cfg_->readerStatusBarEnabled;
                return {tr(lang, StrId::kSettingsSystemBar),
                        on ? tr(lang, StrId::kCommonOn) : tr(lang, StrId::kCommonOff),
                        gfx::icons::kList16, on, false};
            }
            case SettingId::kKinsoku: {
                const bool on = cfg_ && cfg_->kinsokuEnabled;
                return {tr(lang, StrId::kSettingsKinsoku),
                        on ? tr(lang, StrId::kCommonOn) : tr(lang, StrId::kCommonOff),
                        gfx::icons::kType16, on, false};
            }
            case SettingId::kWordWrap: {
                const bool keep = cfg_ && cfg_->asciiWordWrapEnabled;
                return {tr(lang, StrId::kSettingsWordWrap),
                        keep ? tr(lang, StrId::kSettingsWordKeep)
                             : tr(lang, StrId::kSettingsWordSplit),
                        gfx::icons::kType16, keep, false};
            }
            case SettingId::kFullCleanEvery:
                std::snprintf(valBuf, sizeof(valBuf), tr(lang, StrId::kCommonPagesFmt),
                              static_cast<unsigned>(cfg_ ? cfg_->fullCleanIntervalPages : 10u));
                return {tr(lang, StrId::kSettingsFullClean), valBuf, gfx::icons::kRotateCcw16, false, true};
            case SettingId::kInvertDisplay: {
                const bool on = cfg_ && cfg_->invertDisplayEnabled;
                return {tr(lang, StrId::kSettingsInvertDisplay),
                        on ? tr(lang, StrId::kCommonOn) : tr(lang, StrId::kCommonOff),
                        gfx::icons::kMoon16, on, false};
            }
            case SettingId::kManualClean:
                return {tr(lang, StrId::kSettingsManualClean), tr(lang, StrId::kCommonRun),
                        gfx::icons::kRotateCcw16, false, false};
            case SettingId::kBatteryDisplay:
                return {tr(lang, StrId::kSettingsBatteryDisplay),
                        batteryDisplayLabel(cfg_ ? cfg_->batteryDisplay : 0u, lang),
                        gfx::icons::kPower16, false, true};
            case SettingId::kSleepNow:
                return {tr(lang, StrId::kSettingsSleepNow), tr(lang, StrId::kCommonRun),
                        gfx::icons::kMoon16, false, false};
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
            case SettingId::kLowPowerIdle: {
                const bool on = cfg_ && cfg_->lowPowerIdleEnabled;
                return {tr(lang, StrId::kSettingsLowPowerIdle),
                        on ? tr(lang, StrId::kCommonOn) : tr(lang, StrId::kCommonOff),
                        gfx::icons::kPower16, on, false};
            }
            case SettingId::kTimeZone:
                formatUtcZone(valBuf, sizeof(valBuf), cfg_ ? cfg_->utcOffsetMinutes : 0);
                return {tr(lang, StrId::kSettingsTimeZone), valBuf, gfx::icons::kClock16, false, true};
            case SettingId::kQuickHold:
                return {tr(lang, StrId::kSettingsQuickHold),
                        settingsQuickHoldLabel(cfg_ ? cfg_->quickHoldAction : 0u, lang),
                        gfx::icons::kPower16, false, true};
            case SettingId::kRightKeyPin:
                return {tr(lang, StrId::kSettingsRightKeyPin),
                        settingsRightKeyPinLabel(cfg_ ? cfg_->rightKeyPin : 0u, lang),
                        gfx::icons::kInfo16, false, true};
            case SettingId::kRtcChip:
                return {tr(lang, StrId::kSettingsRtcChip),
                        (cfg_ && cfg_->rtcChip == 1u) ? "RX8025T" : "BL8025T",
                        gfx::icons::kClock16, false, true};
            case SettingId::kSdEnabled: {
                const bool on = cfg_ && cfg_->sdEnabled;
                return {tr(lang, StrId::kSettingsSdEnabled),
                        on ? tr(lang, StrId::kCommonOn) : tr(lang, StrId::kCommonOff),
                        gfx::icons::kInfo16, on, false};
            }
            case SettingId::kSdMaxFreq:
                return {tr(lang, StrId::kSettingsSdMaxFreq),
                        settingsSdMaxFreqLabel(cfg_ ? cfg_->sdMaxFrequency : 0u, lang),
                        gfx::icons::kClock16, false, true};
            case SettingId::kFileManagerMode:
                return {tr(lang, StrId::kSettingsFileManagerMode),
                        settingsFileManagerModeLabel(cfg_ ? cfg_->fileManagerMode : 0u, lang),
                        gfx::icons::kList16, false, true};
            case SettingId::kBatteryCal: {
                const int16_t mv = cfg_ ? cfg_->batteryCalibrationMv : 0;
                std::snprintf(valBuf, sizeof(valBuf), mv > 0 ? "+%d mV" : "%d mV", static_cast<int>(mv));
                return {tr(lang, StrId::kSettingsBatteryCal), valBuf, gfx::icons::kPower16, mv != 0, true};
            }
            case SettingId::kBarClock: {
                const bool on = cfg_ && cfg_->systemBarClockEnabled;
                return {tr(lang, StrId::kSettingsBarClock),
                        on ? tr(lang, StrId::kCommonOn) : tr(lang, StrId::kCommonOff),
                        gfx::icons::kList16, on, false};
            }
            case SettingId::kBarStorage: {
                const bool on = cfg_ && cfg_->systemBarSdEnabled;
                return {tr(lang, StrId::kSettingsBarStorage),
                        on ? tr(lang, StrId::kCommonOn) : tr(lang, StrId::kCommonOff),
                        gfx::icons::kList16, on, false};
            }
            case SettingId::kBarNetwork: {
                const bool on = cfg_ && cfg_->systemBarNetworkEnabled;
                return {tr(lang, StrId::kSettingsBarNetwork),
                        on ? tr(lang, StrId::kCommonOn) : tr(lang, StrId::kCommonOff),
                        gfx::icons::kList16, on, false};
            }
            case SettingId::kBarBattery: {
                const bool on = cfg_ && cfg_->systemBarBatteryEnabled;
                return {tr(lang, StrId::kSettingsBarBattery),
                        on ? tr(lang, StrId::kCommonOn) : tr(lang, StrId::kCommonOff),
                        gfx::icons::kList16, on, false};
            }
            case SettingId::kClockFormat:
                return {tr(lang, StrId::kSettingsClockFormat),
                        (cfg_ && cfg_->clock12HourEnabled) ? "12h" : "24h",
                        gfx::icons::kClock16, false, true};
            case SettingId::kClockMinimal: {
                const bool on = cfg_ && cfg_->clockMinimalEnabled;
                return {tr(lang, StrId::kSettingsClockMinimal),
                        on ? tr(lang, StrId::kCommonOn) : tr(lang, StrId::kCommonOff),
                        gfx::icons::kClock16, on, false};
            }
            case SettingId::kAutoSync: {
                const bool on = cfg_ && cfg_->autoTimeSyncEnabled;
                return {tr(lang, StrId::kSettingsAutoSync),
                        on ? tr(lang, StrId::kCommonOn) : tr(lang, StrId::kCommonOff),
                        gfx::icons::kClock16, on, false};
            }
            case SettingId::kManualTime:
                return {tr(lang, StrId::kSettingsManualTime), nullptr, gfx::icons::kClock16, false, true};
            case SettingId::kTurnCustom:
                std::snprintf(valBuf, sizeof(valBuf), "%us", static_cast<unsigned>(cfg_->autoTurnIntervalSeconds));
                return {tr(lang, StrId::kSettingsTurnCustom), cfg_->autoTurnIntervalSeconds ? valBuf : tr(lang, StrId::kCommonOff), gfx::icons::kClock16, false, true};
            case SettingId::kClockClean:
                std::snprintf(valBuf, sizeof(valBuf), tr(lang, StrId::kCommonMinutesFmt),
                              static_cast<unsigned>(cfg_->clockFullCleanMinutes));
                return {tr(lang, StrId::kSettingsClockClean), valBuf, gfx::icons::kClock16, false, true};
            case SettingId::kRegion:
                return {tr(lang, StrId::kSettingsRegion),
                        tr(lang, cfg_ && cfg_->timeRegion == 1 ? StrId::kSettingsShanghai :
                                 (cfg_ && cfg_->timeRegion == 2) ? StrId::kSettingsBerlin : StrId::kSettingsFixed),
                        gfx::icons::kClock16, false, true};
            case SettingId::kStartupScreen:
                return {tr(lang, StrId::kSettingsStartupScreen),
                        cfg_ && cfg_->startupScreen == 2u ? tr(lang, StrId::kSettingsStartupLast)
                        : (cfg_ && cfg_->startupScreen == 1u)
                            ? tr(lang, StrId::kSettingsStartupReader)
                            : tr(lang, StrId::kSettingsStartupLauncher),
                        gfx::icons::kBookOpen16, false, true};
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
                return {tr(lang, StrId::kSettingsClearCache), tr(lang, StrId::kCommonRun),
                        gfx::icons::kTrash16, false, false};
            case SettingId::kStorageClear:
                return {tr(lang, StrId::kSettingsStorageClear), tr(lang, StrId::kCommonRun),
                        gfx::icons::kInfo16, false, false};
            case SettingId::kResetDefaults:
                return {tr(lang, StrId::kSettingsResetConfig), nullptr,
                        gfx::icons::kRotateCcw16, false, true};
            case SettingId::kHardwareInfo:
                return {tr(lang, StrId::kDeviceHwTitle), nullptr,
                        gfx::icons::kInfo16, false, true};
            case SettingId::kSoftwareInfo:
            default:
                return {tr(lang, StrId::kDeviceSwTitle), nullptr,
                        gfx::icons::kInfo16, false, true};
        }
    });
}

uikit::ListItemView SettingsScreen::infoItem(uint16_t index, char* valBuf, size_t valCap,
                                               char* auxBuf, size_t auxCap) const {
    const auto lang = activeLang(cfg_);
    using services::i18n::StrId;
    using services::i18n::tr;
    std::snprintf(valBuf, valCap, "--");
    auxBuf[0] = '\0';

    auto copyPgm = [&](const char* pgmSrc, const char* fallback) -> const char* {
        if (!pgmSrc || !pgmSrc[0]) return fallback;
        INKSLIP_PGM_STRNCPY(auxBuf, pgmSrc, auxCap - 1u);
        auxBuf[auxCap - 1u] = '\0';
        return auxBuf;
    };

    if (infoPage_ == 1u) {
        const auto& bi = state_ ? state_->boardInfo : runtime::BoardInfo{};
        const uint8_t hw = bi.hwFeatures;
        auto yesNo = [&](uint8_t bit) {
            return tr(lang, (hw & bit) ? StrId::kDevicePresent : StrId::kDeviceAbsent);
        };
        switch (index) {
            case 0:
                return {tr(lang, StrId::kDeviceBoard), copyPgm(bi.boardName, "--"), nullptr, false, false};
            case 1:
                return {tr(lang, StrId::kDeviceMcu), copyPgm(bi.mcuName, "--"), nullptr, false, false};
            case 2:
                std::snprintf(valBuf, valCap, tr(lang, StrId::kDeviceFmtMhz),
                              static_cast<unsigned>(bi.cpuFreqMhz));
                return {tr(lang, StrId::kDeviceCpuFreq), valBuf, nullptr, false, false};
            case 3:
                formatMbSize(valBuf, valCap, bi.flashBytes);
                return {tr(lang, StrId::kDeviceFlash), valBuf, nullptr, false, false};
            case 4:
                std::snprintf(valBuf, valCap, tr(lang, StrId::kDeviceFmtMhz),
                              static_cast<unsigned>(bi.flashSpeedHz / 1000000u));
                return {tr(lang, StrId::kDeviceFlashFreq), valBuf, nullptr, false, false};
            case 5:
                std::snprintf(valBuf, valCap, "%ux%u", static_cast<unsigned>(bi.panelWidth),
                              static_cast<unsigned>(bi.panelHeight));
                return {tr(lang, StrId::kDevicePanel), valBuf, nullptr, false, false};
            case 6:
                std::snprintf(valBuf, valCap, "%ux%u", static_cast<unsigned>(bi.panelPhysWidth),
                              static_cast<unsigned>(bi.panelPhysHeight));
                return {tr(lang, StrId::kDevicePanelPhys), valBuf, nullptr, false, false};
            case 7:
                return {tr(lang, StrId::kDevicePanelDriver),
                        copyPgm(bi.panelDriver, "--"), nullptr, false, false};
            case 8:
                return {tr(lang, StrId::kDeviceRtc),
                        cfg_ && cfg_->rtcChip == static_cast<uint8_t>(services::RtcChip::kRx8025t)
                            ? "RX8025T" : "BL8025T", nullptr, false, false};
            case 9: return {tr(lang, StrId::kDevicePeriphSd), yesNo(runtime::kHwSdSlot), nullptr, false, false};
            case 10: return {tr(lang, StrId::kDevicePeriphRtc), yesNo(runtime::kHwRtc), nullptr, false, false};
            case 11: return {tr(lang, StrId::kDevicePeriphTemp), yesNo(runtime::kHwTempHumi), nullptr, false, false};
            case 12: return {tr(lang, StrId::kDevicePeriphAdc), yesNo(runtime::kHwBatteryAdc), nullptr, false, false};
            case 13:
                return {tr(lang, StrId::kDeviceSdCard),
                        tr(lang, state_ && state_->sdMounted ? StrId::kDeviceCardPresent
                                                             : StrId::kDeviceCardAbsent),
                        nullptr, false, false};
            case 14:
                std::snprintf(valBuf, valCap, "%u", static_cast<unsigned>(partCount_));
                return {tr(lang, StrId::kDeviceSdParts), valBuf, nullptr, false, false};
            case 15:
                std::snprintf(valBuf, valCap, "%.1f MB", static_cast<double>(lfsTotalKb_) / 1024.0);
                return {tr(lang, StrId::kDeviceLfsTotal), valBuf, nullptr, false, false};
            case 16:
                std::snprintf(valBuf, valCap, "%.1f MB", static_cast<double>(lfsFreeKb_) / 1024.0);
                return {tr(lang, StrId::kDeviceLfsFree), valBuf, nullptr, false, false};
            case 17:
                if (sdTotalMb_ > 0u) formatMbSize(valBuf, valCap, static_cast<uint64_t>(sdTotalMb_) * 1024u * 1024u);
                return {tr(lang, StrId::kDeviceSdTotal), valBuf, nullptr, false, false};
            default:
                if (sdFreeMb_ > 0u) formatMbSize(valBuf, valCap, static_cast<uint64_t>(sdFreeMb_) * 1024u * 1024u);
                return {tr(lang, StrId::kDeviceSdFree), valBuf, nullptr, false, false};
        }
    }

    auto fontLabel = [&](const char* path) -> const char* {
        if (path && path[0]) return vfs::baseName(path);
        return tr(lang, StrId::kDeviceDefaultFont);
    };
    switch (index) {
        case 0:
            return {tr(lang, StrId::kDeviceFwVersion), "2.0.0-m2", nullptr, false, false};
        case 1:
            return {tr(lang, StrId::kDeviceBuildTime),
                    state_ ? copyPgm(state_->boardInfo.buildTime, "--") : "--", nullptr, false, false};
        case 2:
            std::snprintf(valBuf, valCap, "v%u", static_cast<unsigned>(api::kApiVersion));
            return {tr(lang, StrId::kDeviceApiVersion), valBuf, nullptr, false, false};
        case 3:
            std::snprintf(valBuf, valCap, "v%u", static_cast<unsigned>(services::kConfigSchemaVersion));
            return {tr(lang, StrId::kDeviceSchemaVersion), valBuf, nullptr, false, false};
        case 4:
            return {tr(lang, StrId::kDeviceResetReason),
                    resetReasonLabel(lang, resetReason_), nullptr, false, false};
        case 5: {
            const uint32_t secs = uptimeSecs_;
            if (secs >= 3600u) {
                std::snprintf(valBuf, valCap, tr(lang, StrId::kDeviceFmtDurHms),
                              static_cast<unsigned>(secs / 3600u),
                              static_cast<unsigned>((secs / 60u) % 60u));
            } else {
                std::snprintf(valBuf, valCap, tr(lang, StrId::kDeviceFmtDurMs),
                              static_cast<unsigned>(secs / 60u),
                              static_cast<unsigned>(secs % 60u));
            }
            return {tr(lang, StrId::kDeviceUptime), valBuf, nullptr, false, false};
        }
        case 6:
            if (heapValid_) std::snprintf(valBuf, valCap, "%lu KB", static_cast<unsigned long>(freeHeapKb_));
            return {tr(lang, StrId::kDeviceFreeHeap), valBuf, nullptr, false, false};
        case 7:
            if (heapValid_) std::snprintf(valBuf, valCap, "%lu KB", static_cast<unsigned long>(maxBlockKb_));
            return {tr(lang, StrId::kDeviceMaxBlock), valBuf, nullptr, false, false};
        case 8:
            if (heapValid_) std::snprintf(valBuf, valCap, "%lu KB", static_cast<unsigned long>(minHeapKb_));
            return {tr(lang, StrId::kDeviceMinHeap), valBuf, nullptr, false, false};
        case 9:
            if (stackValid_) std::snprintf(valBuf, valCap, "%lu KB", static_cast<unsigned long>(stackKb_));
            return {tr(lang, StrId::kDeviceStackFree), valBuf, nullptr, false, false};
        case 10:
            std::snprintf(valBuf, valCap, "%lu", static_cast<unsigned long>(partialRefreshes_));
            return {tr(lang, StrId::kDevicePartialRef), valBuf, nullptr, false, false};
        case 11:
            std::snprintf(valBuf, valCap, "%lu", static_cast<unsigned long>(fullRefreshes_));
            return {tr(lang, StrId::kDeviceFullRef), valBuf, nullptr, false, false};
        case 12:
            std::snprintf(valBuf, valCap, "%lu", static_cast<unsigned long>(panelFailures_));
            return {tr(lang, StrId::kDevicePanelFail), valBuf, nullptr, false, false};
        case 13:
            std::snprintf(valBuf, valCap, "%lu", static_cast<unsigned long>(cmdOverflows_));
            return {tr(lang, StrId::kDeviceCmdOverflow), valBuf, nullptr, false, false};
        case 14:
            return {tr(lang, StrId::kDeviceFontReading),
                    fontLabel(cfg_ ? cfg_->readingFontPath : nullptr), nullptr, false, false};
        case 15:
            return {tr(lang, StrId::kDeviceFontUi),
                    fontLabel(cfg_ ? cfg_->uiFontPath : nullptr), nullptr, false, false};
        default:
            return {tr(lang, StrId::kDeviceLang), services::i18n::localeNativeName(lang), nullptr, false, false};
    }
}

}  // namespace apps

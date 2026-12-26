#include "utility_screens.h"
#include "utility_screens_internal.h"

#include <cstdio>
#include <cstring>

#include "display_numerals.h"
#include "display_time.h"
#include "progmem.h"
#include "system_bar.h"

namespace apps {

namespace {
using detail::activeLang;
using detail::formatTempDigits;
using detail::weatherIconByCode;
}  // namespace

// --- WeatherScreen ---
const char* WeatherScreen::barTitle() const {
    return services::i18n::tr(activeLang(config_), services::i18n::StrId::kWeatherTitle);
}

void WeatherScreen::onEnter(runtime::ScreenContext& ctx) {
    state_ = &ctx.state;
    config_ = &ctx.config;
    lastIndoorGen_ = ctx.state.indoorSampleGen;
    lastWeatherGen_ = ctx.state.weatherGen;
    lastStale_ = ctx.state.timeValid && ctx.state.weather.isStale(ctx.state.utcSeconds);
}

void WeatherScreen::onEvent(const core::Event& ev, runtime::ScreenContext& ctx) {
    state_ = &ctx.state;
    config_ = &ctx.config;
    if (ev.type == core::EventType::kTick) {
        const bool stale = ctx.state.timeValid && ctx.state.weather.isStale(ctx.state.utcSeconds);
        if (ctx.state.weatherGen != lastWeatherGen_ || stale != lastStale_) {
            lastWeatherGen_ = ctx.state.weatherGen;
            lastIndoorGen_ = ctx.state.indoorSampleGen;
            lastStale_ = stale;
            ctx.compositor.invalidate(ctx.compositor.contentRect());
        } else if (ctx.state.indoorSampleGen != lastIndoorGen_) {
            lastIndoorGen_ = ctx.state.indoorSampleGen;
            const core::Rect vp = ctx.compositor.viewport();
            const int16_t indoorH = (vp.h >= 200) ? 32 : 24;
            const int16_t bottomRuleY = static_cast<int16_t>(vp.h - indoorH);
            ctx.compositor.invalidate({0, bottomRuleY, vp.w, indoorH});
        }
    } else if (ev.type == core::EventType::kAction) {
        if (ev.data.action == core::Action::kBack) {
            ctx.commands.push(core::Command::simple(core::CommandType::kPopScreen));
        } else if (ev.data.action == core::Action::kConfirm) {
            ctx.commands.push(core::Command::replaceApp(core::AppId::kClock));
        } else if (ev.data.action == core::Action::kNext) {
            ctx.commands.push(core::Command::simple(core::CommandType::kSyncWeather));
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
        const int16_t leftW = static_cast<int16_t>(splitX - marginX * 2);
        font.drawTextEllipsis(canvas, marginX, static_cast<int16_t>(curY + (large ? 40 : 32)),
                              static_cast<uint16_t>(leftW > 8 ? leftW : 8), line1, true);

        char line2[40]{};
        if (w.minTenths != services::WeatherSnapshot::kTempUnset &&
            w.maxTenths != services::WeatherSnapshot::kTempUnset) {
            std::snprintf(line2, sizeof(line2), "%d/%d%s",
                          services::WeatherStore::roundTenths(w.minTenths),
                          services::WeatherStore::roundTenths(w.maxTenths),
                          uikit::kUnitCelsius);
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

        // Freshness / sync status line (ASCII separators, zero overlap with bottom rule)
        char statusLine[32]{};
        if (state_->weatherSync.state == services::WeatherSyncState::kSyncing) {
            INKSLIP_PGM_STRNCPY(statusLine, INKSLIP_PSTR("Sync..."), sizeof(statusLine) - 1u);
        } else if (w.updatedUtcSec != 0u && state_->timeValid && config_) {
            char tBuf[9]{};
            services::formatTime(*config_, w.updatedUtcSec, tBuf);
            tBuf[5] = '\0';
            if (w.isStale(state_->utcSeconds)) {
                INKSLIP_SNPRINTF_P(statusLine, sizeof(statusLine), INKSLIP_PSTR("%s  Stale"), tBuf);
            } else {
                INKSLIP_SNPRINTF_P(statusLine, sizeof(statusLine), INKSLIP_PSTR("%s"), tBuf);
            }
        } else if (state_->weatherSync.state == services::WeatherSyncState::kError &&
                   state_->weatherSync.error != services::WeatherSyncError::kNone) {
            INKSLIP_SNPRINTF_P(statusLine, sizeof(statusLine), INKSLIP_PSTR("Err - %.16s"),
                               services::weatherSyncErrorTag(state_->weatherSync.error));
        }
        if (statusLine[0]) {
            const int16_t stY = static_cast<int16_t>(curY + (large ? 80 : 62));
            if (stY + 12 <= bottomRuleY) {
                font.drawTextEllipsis(canvas, marginX, stY,
                                      static_cast<uint16_t>(leftW > 8 ? leftW : 8), statusLine, true);
            }
        }

        // Crisp 1px vertical divider separating current weather from 3-day forecast
        canvas.drawVLine(splitX, static_cast<int16_t>(top + 6),
                         static_cast<int16_t>(upperH - 12), true);

        // Right 3-day forecast rows
        const int16_t rx = static_cast<int16_t>(splitX + marginX);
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
                std::snprintf(rangeBuf, sizeof(rangeBuf), "%d/%d%s",
                              static_cast<int>(w.days[i].lowC), static_cast<int>(w.days[i].highC),
                              uikit::kUnitCelsius);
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

    char inBuf[72];
    const bool hasSensor = state_ && ((state_->boardCaps & core::kCapTempHumi) != 0u);
    if (!hasSensor) {
        INKSLIP_SNPRINTF_P(inBuf, sizeof(inBuf), INKSLIP_PSTR("%s N/A"), tr(lang, StrId::kClockIndoor));
    } else if (state_->indoorValid) {
        if (state_->indoorRange.hasData()) {
            if (large) {
                INKSLIP_SNPRINTF_P(inBuf, sizeof(inBuf), INKSLIP_PSTR("%s %.1f%s  %.0f%%  %.1f/%.1f%s"),
                                   tr(lang, StrId::kClockIndoor),
                                   static_cast<double>(state_->indoorTempC),
                                   uikit::kUnitCelsius,
                                   static_cast<double>(state_->indoorHumiPct),
                                   static_cast<double>(state_->indoorRange.minTemp()),
                                   static_cast<double>(state_->indoorRange.maxTemp()),
                                   uikit::kUnitCelsius);
            } else {
                const int minC = static_cast<int>(state_->indoorRange.minTemp() >= 0.0f
                                                      ? state_->indoorRange.minTemp() + 0.5f
                                                      : state_->indoorRange.minTemp() - 0.5f);
                const int maxC = static_cast<int>(state_->indoorRange.maxTemp() >= 0.0f
                                                      ? state_->indoorRange.maxTemp() + 0.5f
                                                      : state_->indoorRange.maxTemp() - 0.5f);
                INKSLIP_SNPRINTF_P(inBuf, sizeof(inBuf), INKSLIP_PSTR("%s %.1f%s  %.0f%% (%d/%d)"),
                                   tr(lang, StrId::kClockIndoor),
                                   static_cast<double>(state_->indoorTempC),
                                   uikit::kUnitCelsius,
                                   static_cast<double>(state_->indoorHumiPct),
                                   minC, maxC);
            }
        } else {
            INKSLIP_SNPRINTF_P(inBuf, sizeof(inBuf), INKSLIP_PSTR("%s %.1f%s  %.0f%%"),
                               tr(lang, StrId::kClockIndoor),
                               static_cast<double>(state_->indoorTempC),
                               uikit::kUnitCelsius,
                               static_cast<double>(state_->indoorHumiPct));
        }
    } else {
        INKSLIP_SNPRINTF_P(inBuf, sizeof(inBuf), INKSLIP_PSTR("%s --"), tr(lang, StrId::kClockIndoor));
    }
    if (stripRight > marginX + 24) {
        font.drawTextEllipsis(canvas, static_cast<int16_t>(marginX + 20), stripTextY,
                              static_cast<uint16_t>(stripRight - (marginX + 20)), inBuf, true);
    }
    font.setTargetPixelSize(prevPx);
}


}  // namespace apps

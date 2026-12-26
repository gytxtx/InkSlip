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
using detail::weatherIconByCode;

template <typename... Args>
void formatI18n(char* out, size_t cap, const char* fmt, Args... args) {
    if (cap == 0u) return;
    std::snprintf(out, cap, fmt, args...);
}

void formatWeatherTitle(char* out, size_t cap, const char* title, const char* city) {
    if (!out || cap == 0u) return;
    if (city && city[0] != '\0') {
        std::snprintf(out, cap, "%s - %s", title, city);
        // Avoid splitting a multi-byte UTF-8 sequence at the truncation boundary.
        size_t len = std::strlen(out);
        if (len > 0u && (static_cast<uint8_t>(out[len - 1u]) & 0xC0u) == 0x80u) {
            size_t start = len - 1u;
            while (start > 0u && (static_cast<uint8_t>(out[start]) & 0xC0u) == 0x80u) --start;
            const uint8_t lead = static_cast<uint8_t>(out[start]);
            size_t expected = 1u;
            if ((lead & 0xE0u) == 0xC0u) expected = 2u;
            else if ((lead & 0xF0u) == 0xE0u) expected = 3u;
            else if ((lead & 0xF8u) == 0xF0u) expected = 4u;
            if (start + expected > len) out[start] = '\0';
        } else if (len > 0u && static_cast<uint8_t>(out[len - 1u]) >= 0xC0u) {
            out[len - 1u] = '\0';  // dangling lead byte at buffer end
        }
    } else {
        std::snprintf(out, cap, "%s", title);
    }
}

}  // namespace

int16_t weatherIndoorStripHeight(const runtime::AppState& state, core::Rect viewport) {
    if ((state.boardCaps & core::kCapTempHumi) == 0u) return 0;
    return viewport.h >= 200 ? 32 : 24;
}

// --- WeatherScreen ---
const char* WeatherScreen::barTitle() const {
    return services::i18n::tr(activeLang(config_), services::i18n::StrId::kWeatherTitle);
}

void WeatherScreen::formatBarTitle(char* out, size_t cap) const {
    formatWeatherTitle(out, cap, barTitle(), state_ ? state_->weather.city : nullptr);
}

void WeatherScreen::onEnter(runtime::ScreenContext& ctx) {
    state_ = &ctx.state;
    config_ = &ctx.config;
    lastIndoorGen_ = ctx.state.indoorSampleGen;
    lastWeatherGen_ = ctx.state.weatherGen;
    lastSyncState_ = static_cast<uint8_t>(ctx.state.weatherSync.state);
    lastStale_ = ctx.state.timeValid && ctx.state.weather.isStale(ctx.state.utcSeconds);
}

void WeatherScreen::onEvent(const core::Event& ev, runtime::ScreenContext& ctx) {
    state_ = &ctx.state;
    config_ = &ctx.config;
    if (ev.type == core::EventType::kTick) {
        const bool stale = ctx.state.timeValid && ctx.state.weather.isStale(ctx.state.utcSeconds);
        const uint8_t syncState = static_cast<uint8_t>(ctx.state.weatherSync.state);
        if (ctx.state.weatherGen != lastWeatherGen_ || stale != lastStale_ ||
            syncState != lastSyncState_) {
            lastWeatherGen_ = ctx.state.weatherGen;
            lastIndoorGen_ = ctx.state.indoorSampleGen;
            lastSyncState_ = syncState;
            lastStale_ = stale;
            ctx.compositor.invalidate(ctx.compositor.contentRect());
        } else if (ctx.state.indoorSampleGen != lastIndoorGen_) {
            lastIndoorGen_ = ctx.state.indoorSampleGen;
            const core::Rect vp = ctx.compositor.viewport();
            const int16_t indoorH = weatherIndoorStripHeight(ctx.state, vp);
            if (indoorH > 0) {
                ctx.compositor.invalidate({0, static_cast<int16_t>(vp.h - indoorH), vp.w, indoorH});
            }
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
    const int16_t indoorH = state_ ? weatherIndoorStripHeight(*state_, viewport)
                                   : static_cast<int16_t>(viewport.h >= 200 ? 32 : 24);
    const int16_t bottomRuleY = static_cast<int16_t>(viewport.h - indoorH);
    const int16_t upperH = static_cast<int16_t>(bottomRuleY - top);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);

    // Pre-compose right-side status (inverted tag when syncing/stale, otherwise update HH:MM)
    char statusText[32]{};
    bool statusIsTag = false;
    if (state_) {
        if (state_->weatherSync.state == services::WeatherSyncState::kSyncing) {
            std::snprintf(statusText, sizeof(statusText), "%s", tr(lang, StrId::kWeatherSyncingTag));
            statusIsTag = true;
        } else if (state_->timeValid && state_->weather.hasData() &&
                   state_->weather.isStale(state_->utcSeconds)) {
            std::snprintf(statusText, sizeof(statusText), "%s", tr(lang, StrId::kWeatherStaleTag));
            statusIsTag = true;
        } else if (state_->weather.updatedUtcSec != 0u && state_->timeValid && config_) {
            char tBuf[9]{};
            services::formatTime(*config_, state_->weather.updatedUtcSec, tBuf);
            tBuf[5] = '\0';
            formatI18n(statusText, sizeof(statusText), tr(lang, StrId::kWeatherUpdatedFmt), tBuf);
        }
    }

    auto drawStatusInBand = [&](int16_t leftX, int16_t rightX, int16_t bandTop, int16_t bandH) {
        if (!statusText[0]) return;
        if (statusIsTag) {
            const uint16_t tw = font.measureText(statusText);
            const int16_t bw = static_cast<int16_t>(tw + 8u);
            const int16_t bh = 15;
            int16_t bx = static_cast<int16_t>(rightX - bw);
            if (bx < leftX) bx = leftX;
            const int16_t by = static_cast<int16_t>(bandTop + (bandH - bh) / 2);
            canvas.fillRect(bx, by, bw, bh, true);
            font.drawText(canvas, static_cast<int16_t>(bx + 4), static_cast<int16_t>(by + 1),
                          statusText, false);
        } else {
            const uint16_t tw = font.measureText(statusText);
            int16_t tx = static_cast<int16_t>(rightX - static_cast<int16_t>(tw));
            if (tx < leftX) tx = leftX;
            const int16_t ty = static_cast<int16_t>(bandTop + (bandH - 12) / 2);
            font.drawTextEllipsis(canvas, tx, ty, static_cast<uint16_t>(rightX - tx), statusText, true);
        }
    };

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
        const int16_t splitX = large ? static_cast<int16_t>((viewport.w * 44) / 100) : 124;
        const int16_t leftW = static_cast<int16_t>(splitX - marginX * 2);

        // Row 1: 24px icon + kMedium decimal temp + °C (unchanged visual anchor).
        const int16_t curY = large ? static_cast<int16_t>(top + 14) : static_cast<int16_t>(top + 3);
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

        // Row 2: condition (+ wind scale when known and fits; condition takes priority).
        const char* condStr = w.condCode != 0u
                                  ? services::i18n::weatherConditionName(lang, w.condCode)
                                  : w.condition;
        if (!condStr || !condStr[0]) condStr = w.city;
        const int16_t condY = static_cast<int16_t>(curY + (large ? 36 : 30));
        char condLine[64]{};
        bool drewWindLine = false;
        if (w.windScale <= 17u) {
            formatI18n(condLine, sizeof(condLine), tr(lang, StrId::kWeatherWindFmt),
                       condStr, static_cast<int>(w.windScale));
            if (font.measureText(condLine) <= static_cast<uint16_t>(leftW)) {
                drewWindLine = true;
            } else {
                condLine[0] = '\0';
            }
        }
        font.drawTextEllipsis(canvas, marginX, condY, static_cast<uint16_t>(leftW > 8 ? leftW : 8),
                              drewWindLine ? condLine : condStr, true);

        // Row 3: low/high °C on the left and humidity right-aligned within the left panel.
        const int16_t rangeY = static_cast<int16_t>(condY + (large ? 26 : 17));
        char rangeBuf[24]{};
        char humiBuf[12]{};
        if (w.minTenths != services::WeatherSnapshot::kTempUnset &&
            w.maxTenths != services::WeatherSnapshot::kTempUnset) {
            std::snprintf(rangeBuf, sizeof(rangeBuf), "%d/%d%s",
                          services::WeatherStore::roundTenths(w.minTenths),
                          services::WeatherStore::roundTenths(w.maxTenths),
                          uikit::kUnitCelsius);
        }
        if (w.humidityPct <= 100u) {
            std::snprintf(humiBuf, sizeof(humiBuf), "%u%%", static_cast<unsigned>(w.humidityPct));
        }
        const int16_t rangeW = rangeBuf[0] ? static_cast<int16_t>(font.measureText(rangeBuf)) : 0;
        const int16_t humiW = humiBuf[0] ? static_cast<int16_t>(font.measureText(humiBuf)) : 0;
        const int16_t leftRight = static_cast<int16_t>(splitX - marginX);
        if (rangeW > 0 && humiW > 0 && rangeW + humiW + 6 <= leftW) {
            font.drawText(canvas, marginX, rangeY, rangeBuf, true);
            font.drawText(canvas, static_cast<int16_t>(leftRight - humiW), rangeY, humiBuf, true);
        } else if (rangeW > 0) {
            font.drawTextEllipsis(canvas, marginX, rangeY, static_cast<uint16_t>(leftW), rangeBuf, true);
        } else if (humiW > 0) {
            font.drawText(canvas, marginX, rangeY, humiBuf, true);
        }

        // Optional Row 4 (rain probability today) when vertical room permits without crowding.
        if (w.dayPopPct[0] <= 100u && (large || indoorH == 0)) {
            const int16_t popY = static_cast<int16_t>(rangeY + (large ? 26 : 18));
            const int16_t minBottom = indoorH == 0 ? static_cast<int16_t>(viewport.h - 18)
                                                   : static_cast<int16_t>(bottomRuleY - 2);
            if (popY + 12 <= minBottom) {
                char popBuf[24]{};
                formatI18n(popBuf, sizeof(popBuf), tr(lang, StrId::kWeatherPopFmt),
                           static_cast<unsigned>(w.dayPopPct[0]));
                font.drawTextEllipsis(canvas, marginX, popY, static_cast<uint16_t>(leftW), popBuf, true);
            }
        }

        // Crisp 1px vertical divider separating current weather from 3-day forecast
        canvas.drawVLine(splitX, static_cast<int16_t>(top + 4),
                         static_cast<int16_t>(upperH - 8), true);

        // Right 3-day forecast rows
        const int16_t rx = static_cast<int16_t>(splitX + marginX);
        const int16_t rightEnd = static_cast<int16_t>(viewport.w - marginX);
        if (w.forecastCount == 0u) {
            font.drawTextEllipsis(canvas, rx, static_cast<int16_t>(top + upperH / 2 - 6),
                                  static_cast<uint16_t>(rightEnd - rx),
                                  tr(lang, StrId::kWeatherNoData), true);
        } else {
            const uint8_t rows = w.forecastCount > 3u ? 3u : w.forecastCount;
            const int16_t rowStep = static_cast<int16_t>(upperH / 3);
            const int16_t rightW = static_cast<int16_t>(rightEnd - rx);
            for (uint8_t i = 0; i < rows; ++i) {
                const int16_t slotY = static_cast<int16_t>(top + i * rowStep);
                const int16_t iconY = static_cast<int16_t>(slotY + (rowStep - 16) / 2);
                const int16_t textY = static_cast<int16_t>(slotY + (rowStep - 12) / 2);
                const char* dayLbl = w.dayLabelSlots[i] != 0u
                                         ? services::i18n::weatherDaySlotName(lang, w.dayLabelSlots[i])
                                         : w.days[i].label;
                if (!dayLbl || !dayLbl[0]) dayLbl = w.days[i].label;

                char dayRange[16];
                std::snprintf(dayRange, sizeof(dayRange), "%d/%d%s",
                              static_cast<int>(w.days[i].lowC), static_cast<int>(w.days[i].highC),
                              uikit::kUnitCelsius);
                const int16_t rw = static_cast<int16_t>(font.measureText(dayRange));
                const int16_t rangeX = static_cast<int16_t>(rightEnd - rw);
                font.drawText(canvas, rangeX, textY, dayRange, true);

                // Dynamic horizontal flow: label -> icon -> condition -> right-aligned range.
                // Cap label box only when needed to preserve icon and a minimum condition slot.
                const int16_t labelW = static_cast<int16_t>(font.measureText(dayLbl));
                int16_t maxLabelW = static_cast<int16_t>(rightW - rw - 24 - 8 - 18);
                if (maxLabelW > rightW * 45 / 100) maxLabelW = static_cast<int16_t>(rightW * 45 / 100);
                if (maxLabelW < 12) maxLabelW = 12;
                const int16_t labelBoxW = labelW < maxLabelW ? labelW : maxLabelW;
                font.drawTextEllipsis(canvas, rx, textY, static_cast<uint16_t>(labelBoxW),
                                      dayLbl, true);

                const int16_t iconX = static_cast<int16_t>(rx + labelBoxW + 4);
                canvas.drawBitmap1BppProgmem(iconX, iconY,
                                             weatherIconByCode(w.dayCondCodes[i], false),
                                             16, 16, true);

                const char* dCond = w.dayCondCodes[i] != 0u
                                        ? services::i18n::weatherConditionName(lang, w.dayCondCodes[i])
                                        : w.days[i].cond;
                const int16_t condX = static_cast<int16_t>(iconX + 20);
                const int16_t condAvail = static_cast<int16_t>(rangeX - condX - 4);
                if (dCond && dCond[0] && condAvail >= 18) {
                    font.drawTextEllipsis(canvas, condX, textY,
                                          static_cast<uint16_t>(condAvail), dCond, true);
                }
                if (i + 1u < rows) {
                    canvas.drawDottedHLine(rx, static_cast<int16_t>(slotY + rowStep - 1),
                                           static_cast<int16_t>(rightEnd - rx), 3, true);
                }
            }
        }
    }

    if (indoorH > 0) {
        canvas.drawHLine(marginX, bottomRuleY, static_cast<int16_t>(viewport.w - marginX * 2), true);
        const int16_t stripY = static_cast<int16_t>(bottomRuleY + (indoorH - 16) / 2);
        const int16_t stripTextY = static_cast<int16_t>(bottomRuleY + (indoorH - 12) / 2);
        const int16_t rightEnd = static_cast<int16_t>(viewport.w - marginX);

        // Compute left indoor text width boundary from right status footprint.
        int16_t statusLeft = rightEnd;
        if (statusText[0]) {
            const int16_t reserveW = statusIsTag
                                         ? static_cast<int16_t>(font.measureText(statusText) + 12)
                                         : static_cast<int16_t>(font.measureText(statusText) + 8);
            statusLeft = static_cast<int16_t>(rightEnd - reserveW);
        }
        drawStatusInBand(statusLeft, rightEnd, bottomRuleY, indoorH);
        canvas.drawBitmap1BppProgmem(marginX, stripY, gfx::icons::kThermometer16, 16, 16, true);

        char inBuf[72]{};
        if (!state_ || !state_->indoorValid) {
            INKSLIP_SNPRINTF_P(inBuf, sizeof(inBuf), INKSLIP_PSTR("%s --"),
                               tr(lang, StrId::kClockIndoor));
        } else if (large && state_->indoorRange.hasData()) {
            INKSLIP_SNPRINTF_P(inBuf, sizeof(inBuf), INKSLIP_PSTR("%s %.1f%s  %.0f%%  %.1f/%.1f%s"),
                               tr(lang, StrId::kClockIndoor),
                               static_cast<double>(state_->indoorTempC), uikit::kUnitCelsius,
                               static_cast<double>(state_->indoorHumiPct),
                               static_cast<double>(state_->indoorRange.minTemp()),
                               static_cast<double>(state_->indoorRange.maxTemp()),
                               uikit::kUnitCelsius);
        } else {
            INKSLIP_SNPRINTF_P(inBuf, sizeof(inBuf), INKSLIP_PSTR("%s %.1f%s  %.0f%%"),
                               tr(lang, StrId::kClockIndoor),
                               static_cast<double>(state_->indoorTempC), uikit::kUnitCelsius,
                               static_cast<double>(state_->indoorHumiPct));
        }
        const int16_t textLeft = static_cast<int16_t>(marginX + 20);
        if (statusLeft - textLeft > 16) {
            font.drawTextEllipsis(canvas, textLeft, stripTextY,
                                  static_cast<uint16_t>(statusLeft - textLeft - 4), inBuf, true);
        }
    } else if (state_ && state_->weather.hasData()) {
        // No indoor sensor: status line sits along the bottom edge.
        drawStatusInBand(marginX, static_cast<int16_t>(viewport.w - marginX),
                         static_cast<int16_t>(viewport.h - 18), 18);
    }

    font.setTargetPixelSize(prevPx);
}


}  // namespace apps

#include "utility_screens.h"
#include "utility_screens_internal.h"

#include <cstdio>
#include <cstring>

#include "display_numerals.h"
#include "display_time.h"
#include "lunar_calendar.h"
#include "progmem.h"
#include "system_bar.h"

namespace apps {

namespace {
using detail::activeLang;
using detail::formatTempDigits;
using detail::formatUtcZone;
using detail::weatherIconByCode;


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
        INKSLIP_SNPRINTF_P(headerTitle_, sizeof(headerTitle_), INKSLIP_PSTR("%02u-%02u %s  %.18s"),
                           static_cast<unsigned>(dt.month), static_cast<unsigned>(dt.day), wd, lunarStr);
    } else {
        INKSLIP_SNPRINTF_P(headerTitle_, sizeof(headerTitle_), INKSLIP_PSTR("%04u-%02u-%02u %s"),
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
    lastIndoorGen_ = ctx.state.indoorSampleGen;
    lastWeatherGen_ = ctx.state.weatherGen;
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
            lastIndoorGen_ = ctx.state.indoorSampleGen;
            lastWeatherGen_ = ctx.state.weatherGen;
            const bool clean = minute - lastCleanMinute_ >= ctx.config.clockFullCleanMinutes;
            if (clean) lastCleanMinute_ = minute;
            refreshHeaderTitle();
            ctx.compositor.invalidateFull(clean);
        } else if (!ctx.config.clockMinimalEnabled &&
                   (ctx.state.indoorSampleGen != lastIndoorGen_ ||
                    ctx.state.weatherGen != lastWeatherGen_)) {
            lastIndoorGen_ = ctx.state.indoorSampleGen;
            lastWeatherGen_ = ctx.state.weatherGen;
            ctx.compositor.invalidate(ctx.compositor.contentRect());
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

    const int16_t rightX = static_cast<int16_t>(splitX + marginX);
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
        INKSLIP_SNPRINTF_P(humi, sizeof(humi), INKSLIP_PSTR("%.0f%%"), static_cast<double>(state_->indoorHumiPct));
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


}  // namespace apps

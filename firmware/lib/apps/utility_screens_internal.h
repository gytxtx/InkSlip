#pragma once

#include <cstdio>

#include "config_generated.h"
#include "i18n_generated.h"
#include "icons.h"
#include "progmem.h"
#include "weather_cache.h"

namespace apps::detail {

inline services::i18n::Lang activeLang(const services::Config* cfg) {
    return services::i18n::langFromConfig(cfg ? cfg->locale : 0u);
}

inline const uint8_t* weatherIconByCode(uint8_t condCode, bool size24) {
    switch (static_cast<services::WeatherCondCode>(condCode)) {
        case services::WeatherCondCode::kClear:
            return size24 ? gfx::icons::kSun24 : gfx::icons::kSun16;
        case services::WeatherCondCode::kOvercast:
            return size24 ? gfx::icons::kCloud24 : gfx::icons::kCloud16;
        case services::WeatherCondCode::kFog:
            return size24 ? gfx::icons::kCloud24 : gfx::icons::kCloudFog16;
        case services::WeatherCondCode::kDrizzle:
            return size24 ? gfx::icons::kCloudRain24 : gfx::icons::kCloudDrizzle16;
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

inline void formatUtcZone(char* out, size_t cap, int16_t minutes) {
    const unsigned mag = minutes < 0 ? static_cast<unsigned>(-minutes) : static_cast<unsigned>(minutes);
    INKSLIP_SNPRINTF_P(out, cap, INKSLIP_PSTR("UTC%c%02u:%02u"), minutes < 0 ? '-' : '+', mag / 60u, mag % 60u);
}

inline void formatTempDigits(float tempC, char* out, size_t cap) {
    const int tenths = static_cast<int>(tempC >= 0.0f ? (tempC * 10.0f + 0.5f) : (tempC * 10.0f - 0.5f));
    services::WeatherStore::formatTenths(static_cast<int16_t>(tenths), out, cap, "");
}

}  // namespace apps::detail

import { I18N, WEATHER_COND_KEYS, WEATHER_DAY_KEYS } from '../i18n';
import type { ForecastDayForm, Lang, WeatherForm } from '../types';

// Maps Open-Meteo WMO code to firmware services::WeatherCondCode (1..12).
function wmoToCondCode(code: number): number {
  if (code === 0) return 1;                      // clear
  if (code <= 2) return 2;                       // cloudy
  if (code === 3) return 3;                      // overcast
  if (code === 45 || code === 48) return 4;      // fog
  if (code >= 51 && code <= 57) return 5;        // drizzle
  if (code >= 61 && code <= 63) return 6;        // rain
  if (code >= 65 && code <= 67) return 7;        // heavyRain
  if (code >= 71 && code <= 77) return 8;        // snow
  if (code >= 80 && code <= 82) return 9;        // showers
  if (code >= 85 && code <= 86) return 10;       // snowShowers
  if (code >= 95) return 11;                     // storm
  return 2;                                      // cloudy
}

function condLabelForCode(condCode: number, lang: Lang): string {
  const key = WEATHER_COND_KEYS[condCode - 1] || 'cloudy';
  return I18N[lang].weather.cond[key];
}

function daySlotForIndex(idx: number): number {
  return idx >= 0 && idx < WEATHER_DAY_KEYS.length ? idx + 1 : 0;
}

function dayLabelForIndex(isoDate: string, idx: number, lang: Lang): string {
  const key = WEATHER_DAY_KEYS[idx];
  return key ? I18N[lang].weather.day[key] : isoDate.slice(5, 10);
}

// Browser-side keyless Open-Meteo fetch (zero ESP8266 BearSSL RAM risk).
export async function fetchOpenMeteoWeather(cityQuery: string, lang: Lang): Promise<WeatherForm> {
  const q = cityQuery.trim();
  if (!q) throw new Error('empty_city');

  const geoLang = lang.split('-')[0].toLowerCase();
  const geoUrl =
    `https://geocoding-api.open-meteo.com/v1/search?name=${encodeURIComponent(q)}` +
    `&count=1&language=${encodeURIComponent(geoLang)}&format=json`;
  const geoRes = await fetch(geoUrl);
  if (!geoRes.ok) throw new Error('geo_http');
  const geo = (await geoRes.json()) as {
    results?: Array<{ name: string; latitude: number; longitude: number }>;
  };
  const place = geo.results?.[0];
  if (!place) throw new Error('city_not_found');

  const wxUrl =
    `https://api.open-meteo.com/v1/forecast?latitude=${place.latitude}&longitude=${place.longitude}` +
    '&current=temperature_2m,relative_humidity_2m,weather_code' +
    '&daily=weather_code,temperature_2m_max,temperature_2m_min&timezone=auto&forecast_days=3';
  const wxRes = await fetch(wxUrl);
  if (!wxRes.ok) throw new Error('wx_http');
  const data = (await wxRes.json()) as {
    current?: {
      temperature_2m?: number;
      relative_humidity_2m?: number;
      weather_code?: number;
    };
    daily?: {
      time?: string[];
      weather_code?: number[];
      temperature_2m_min?: number[];
      temperature_2m_max?: number[];
    };
  };

  const cur = data.current;
  const daily = data.daily;
  if (!cur || typeof cur.temperature_2m !== 'number') throw new Error('wx_empty');

  const curCode = wmoToCondCode(cur.weather_code ?? 0);
  const forecast: ForecastDayForm[] = [];
  const count = Math.min(3, daily?.time?.length ?? 0);
  for (let i = 0; i < count; i++) {
    const dayCode = wmoToCondCode(daily?.weather_code?.[i] ?? 0);
    forecast.push({
      label: dayLabelForIndex(daily!.time![i], i, lang),
      cond: condLabelForCode(dayCode, lang),
      low: String(Math.round(daily?.temperature_2m_min?.[i] ?? cur.temperature_2m)),
      high: String(Math.round(daily?.temperature_2m_max?.[i] ?? cur.temperature_2m)),
      labelSlot: daySlotForIndex(i),
      condCode: dayCode,
    });
  }
  while (forecast.length < 3) {
    forecast.push({ label: '', cond: '', low: '', high: '', labelSlot: 0, condCode: 0 });
  }

  return {
    city: place.name.slice(0, 20),
    cond: condLabelForCode(curCode, lang),
    condCode: curCode,
    temp: (Math.round(cur.temperature_2m * 2) / 2).toString(),
    min: forecast[0].low,
    max: forecast[0].high,
    humi: typeof cur.relative_humidity_2m === 'number' ? String(Math.round(cur.relative_humidity_2m)) : '',
    forecast,
  };
}

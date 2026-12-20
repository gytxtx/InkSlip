import type { ForecastDayForm, Lang, WeatherForm } from '../types';

function wmoLabel(code: number, lang: Lang): string {
  const zh = lang === 'zh';
  if (code === 0) return zh ? '晴' : 'Clear';
  if (code <= 2) return zh ? '多云' : 'Cloudy';
  if (code === 3) return zh ? '阴' : 'Overcast';
  if (code === 45 || code === 48) return zh ? '雾' : 'Fog';
  if (code >= 51 && code <= 57) return zh ? '毛毛雨' : 'Drizzle';
  if (code >= 61 && code <= 63) return zh ? '小雨' : 'Rain';
  if (code >= 65 && code <= 67) return zh ? '大雨' : 'HeavyRain';
  if (code >= 71 && code <= 77) return zh ? '雪' : 'Snow';
  if (code >= 80 && code <= 82) return zh ? '阵雨' : 'Showers';
  if (code >= 85 && code <= 86) return zh ? '阵雪' : 'SnowShwr';
  if (code >= 95) return zh ? '雷阵雨' : 'Storm';
  return zh ? '多云' : 'Cloudy';
}

function dayLabel(isoDate: string, idx: number, lang: Lang): string {
  if (idx === 0) return lang === 'zh' ? '今天' : 'Today';
  if (idx === 1) return lang === 'zh' ? '明天' : 'Tmrw';
  if (idx === 2) return lang === 'zh' ? '后天' : 'Day3';
  return isoDate.slice(5, 10);
}

// Browser-side keyless Open-Meteo fetch (zero ESP8266 BearSSL RAM risk).
export async function fetchOpenMeteoWeather(cityQuery: string, lang: Lang): Promise<WeatherForm> {
  const q = cityQuery.trim();
  if (!q) throw new Error('empty_city');

  const geoUrl =
    `https://geocoding-api.open-meteo.com/v1/search?name=${encodeURIComponent(q)}` +
    `&count=1&language=${lang === 'zh' ? 'zh' : 'en'}&format=json`;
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

  const forecast: ForecastDayForm[] = [];
  const count = Math.min(3, daily?.time?.length ?? 0);
  for (let i = 0; i < count; i++) {
    forecast.push({
      label: dayLabel(daily!.time![i], i, lang),
      cond: wmoLabel(daily?.weather_code?.[i] ?? 0, lang),
      low: String(Math.round(daily?.temperature_2m_min?.[i] ?? cur.temperature_2m)),
      high: String(Math.round(daily?.temperature_2m_max?.[i] ?? cur.temperature_2m)),
    });
  }
  while (forecast.length < 3) {
    forecast.push({ label: '', cond: '', low: '', high: '' });
  }

  return {
    city: place.name.slice(0, 20),
    cond: wmoLabel(cur.weather_code ?? 0, lang),
    temp: (Math.round(cur.temperature_2m * 2) / 2).toString(),
    min: forecast[0].low,
    max: forecast[0].high,
    humi: typeof cur.relative_humidity_2m === 'number' ? String(Math.round(cur.relative_humidity_2m)) : '',
    forecast,
  };
}

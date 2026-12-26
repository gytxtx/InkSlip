import type { WeatherStatusResponse } from '../generated/schema';
import type { Messages } from '../generated/i18n';
import { formatUtcDateTime } from './format';
import { weatherSyncErrorText } from './errors';

export function formatIndoorSummary(ws: WeatherStatusResponse | null, t: Messages): string {
  if (!ws || !ws.indoorSupported) return t.weather.indoorUnsupported;
  if (!ws.indoorValid || ws.indoorTempTenths === undefined) return t.weather.indoorInvalid;
  const temp = `${(ws.indoorTempTenths / 10).toFixed(1)}°C`;
  const humi = `${ws.indoorHumiPct ?? '--'}%`;
  const range =
    ws.indoorRangeValid &&
    ws.indoorMinTempTenths !== undefined &&
    ws.indoorMaxTempTenths !== undefined
      ? ` (${(ws.indoorMinTempTenths / 10).toFixed(1)} / ${(ws.indoorMaxTempTenths / 10).toFixed(1)}°C)`
      : '';
  return `${temp} / ${humi}${range}`;
}

export function formatWeatherSyncSummary(
  ws: WeatherStatusResponse | null,
  t: Messages,
  utcOffsetMinutes = 0,
): string {
  if (!ws) return `${t.weather.syncLabel}: --`;
  const w = t.weather;
  let state: string;
  switch (ws.syncState) {
    case 'syncing':
      state = w.syncSyncing;
      break;
    case 'ok':
      state = w.syncOkState;
      break;
    case 'error':
      state = weatherSyncErrorText(t, ws.syncError) || w.syncErrState;
      break;
    default:
      state = w.syncIdle;
  }
  const parts = [`${w.syncLabel}: ${state}`];
  if (ws.stale && ws.hasWeather) parts.push(w.syncStale);
  if (ws.syncLastSuccessUtcSec > 0) {
    parts.push(
      `${w.syncLastSuccess} ${formatUtcDateTime(ws.syncLastSuccessUtcSec, utcOffsetMinutes)}`,
    );
  }
  return parts.join('  |  ');
}

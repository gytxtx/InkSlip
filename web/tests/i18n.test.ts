import assert from 'node:assert/strict';
import test from 'node:test';
import { ApiError } from '../src/api';
import { I18N } from '../src/generated/i18n';
import { apiErrorText, weatherSyncErrorText } from '../src/utils/errors';
import { formatIndoorSummary, formatWeatherSyncSummary } from '../src/utils/weatherStatus';
import type { WeatherStatusResponse } from '../src/generated/schema';

const zh = I18N['zh-CN'];
const en = I18N.en;

test('apiErrorText maps device and transport codes to localized messages', () => {
  assert.equal(apiErrorText(zh, new ApiError(400, 'bad_request'), 'fallback'), zh.errors.badRequest);
  assert.equal(apiErrorText(en, new ApiError(401, 'unauthorized'), 'fallback'), en.errors.unauthorized);
  assert.equal(apiErrorText(en, new ApiError(403, 'forbidden_path'), 'fallback'), en.errors.forbiddenPath);
  assert.equal(apiErrorText(zh, new ApiError(409, 'cross_mount'), 'fallback'), zh.errors.crossMount);
  assert.equal(apiErrorText(zh, new ApiError(0, 'timeout'), 'fallback'), zh.errors.timeout);
  assert.equal(apiErrorText(en, new ApiError(0, 'network_error'), 'fallback'), en.errors.networkError);
  assert.equal(apiErrorText(en, new ApiError(503, 'http_503'), 'fallback'), en.errors.internal);
  assert.equal(
    apiErrorText(en, new ApiError(418, 'http_418'), 'fallback'),
    en.errors.unknown('http_418'),
  );
  assert.equal(apiErrorText(zh, new Error('boom'), '回退原因'), '回退原因');
});

test('weatherSyncErrorText translates all firmware sync error tags', () => {
  const tags = [
    'disabled',
    'missing_config',
    'https_unsupported',
    'no_wifi',
    'wifi_timeout',
    'http_connect',
    'http_status',
    'http_timeout',
    'response_too_large',
    'parse_failed',
    'storage_failed',
    'canceled',
  ];
  for (const tag of tags) {
    const z = weatherSyncErrorText(zh, tag);
    const e = weatherSyncErrorText(en, tag);
    assert.ok(z.length > 0 && z !== tag);
    assert.ok(e.length > 0 && e.toLowerCase() !== tag);
  }
  assert.equal(weatherSyncErrorText(zh, ''), '');
});

const baseWeather: WeatherStatusResponse = {
  hasWeather: true,
  stale: true,
  city: '北京',
  condition: '多云',
  condCode: 2,
  tempTenths: 230,
  minTenths: 180,
  maxTenths: 280,
  humidityPct: 62,
  updatedUtcSec: 1700000000,
  days: [],
  indoorSupported: true,
  indoorValid: true,
  indoorTempTenths: 245,
  indoorHumiPct: 51,
  indoorRangeValid: true,
  indoorMinTempTenths: 220,
  indoorMaxTempTenths: 256,
  indoorMinHumiPct: 45,
  indoorMaxHumiPct: 58,
  syncState: 'error',
  syncError: 'wifi_timeout',
  syncLastAttemptUtcSec: 1700000000,
  syncLastSuccessUtcSec: 1699990000,
};

test('weather summaries localize indoor readings, sync states and errors', () => {
  assert.match(formatIndoorSummary(baseWeather, zh), /24\.5°C \/ 51%/);
  assert.equal(formatIndoorSummary(null, zh), zh.weather.indoorUnsupported);
  assert.equal(
    formatIndoorSummary({ ...baseWeather, indoorValid: false }, en),
    en.weather.indoorInvalid,
  );

  const summary = formatWeatherSyncSummary(baseWeather, zh, 480);
  assert.ok(summary.includes(zh.weather.errWifiTimeout));
  assert.ok(summary.includes(zh.weather.syncStale));
  assert.ok(summary.includes('2023-11-15 03:26'));

  const syncing = formatWeatherSyncSummary({ ...baseWeather, syncState: 'syncing' }, en);
  assert.ok(syncing.includes(en.weather.syncSyncing));
});

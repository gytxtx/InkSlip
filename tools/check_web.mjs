// Verify the firmware's embedded gzipped Preact web client without Wi-Fi or external dependencies.
import { createHash } from 'node:crypto';
import { existsSync, readFileSync } from 'node:fs';
import { gunzipSync } from 'node:zlib';
import assert from 'node:assert/strict';

const appInfo = readFileSync(new URL('../firmware/lib/hal_if/app_info.h', import.meta.url), 'utf8');
const version = appInfo.match(/^#define INKSLIP_VERSION "([^"]+)"/m)?.[1];
assert(version, 'Missing default INKSLIP_VERSION');
const pkg = JSON.parse(readFileSync(new URL('../web/package.json', import.meta.url), 'utf8'));
const lock = JSON.parse(readFileSync(new URL('../web/package-lock.json', import.meta.url), 'utf8'));
assert.equal(pkg.version, version, 'Web mock and firmware versions differ');
assert.equal(lock.version, version, 'Stale package-lock.json version');
assert.equal(lock.packages[''].version, version, 'Stale package-lock.json root package');

const headerPath = new URL('../firmware/src/drivers/web_ui_html.h', import.meta.url);
const distPath = new URL('../web/dist/index.html', import.meta.url);
const header = readFileSync(headerPath, 'utf8');

const etagMatch = header.match(/kWebUiEtag\[\]\s*=\s*"((?:\\.|[^"\\])+)"/);
assert(etagMatch, 'Missing kWebUiEtag in web_ui_html.h');
const etagValue = etagMatch[1].replace(/\\"/g, '"');

const lenMatch = header.match(/kWebUiHtmlGzLen\s*=\s*(\d+)u;/);
assert(lenMatch, 'Missing kWebUiHtmlGzLen in web_ui_html.h');
const expectedLen = Number(lenMatch[1]);

const arrMatch = header.match(/kWebUiHtmlGz\[\d+\]\s+PROGMEM\s*=\s*\{([\s\S]*?)\};/);
assert(arrMatch, 'Missing kWebUiHtmlGz array in web_ui_html.h');

const bytes = arrMatch[1]
  .match(/0x[0-9a-fA-F]{2}/g)
  ?.map((hex) => Number.parseInt(hex, 16));
assert(bytes && bytes.length === expectedLen, `Byte length mismatch: ${bytes?.length} !== ${expectedLen}`);
assert(bytes.length > 1000 && bytes.length < 80 * 1024, `Unexpected gzipped size: ${bytes.length} bytes`);

const gzBuf = Buffer.from(bytes);
const expectedEtag = `"${createHash('sha256').update(gzBuf).digest('hex').slice(0, 12)}"`;
assert.equal(etagValue, expectedEtag, `ETag mismatch: ${etagValue} !== ${expectedEtag}`);
const html = gunzipSync(gzBuf).toString('utf8');

assert(html.toLowerCase().includes('<!doctype html>'), 'Decompressed payload is not HTML');
assert(html.includes('id="app"'), 'Missing #app mount root');
assert(html.includes('<style') && html.includes('<script'), 'Missing inlined CSS/JS');
assert(!/<(?:script|link)\b[^>]+(?:src|href)\s*=\s*["']https?:\/\//i.test(html),
  'External HTTP(S) asset reference found (breaks offline AP mode)');

const requiredTokens = [
  'X-Reader',
  'X-Reader-Token',
  '/api/auth',
  '/api/status',
  '/api/books',
  '/api/book',
  '/api/book/restore',
  '/api/book/bookmarks',
  '/api/book/reset-progress',
  '/api/screen',
  '/api/device/action',
  '/api/sleep/note',
  '/api/sleep/wallpaper',
  '/api/fonts',
  '/api/font',
  '/api/weather',
  '/api/config',
  '/api/config/reset',
  'inkslip-config-v2',
  'readerOrientation',
  'fontSizePx',
  'layoutPreset',
  'showStatusBar',
  'keepAsciiWords',
  'invertDisplay',
  'fullCleanEveryPages',
  'autoSleepMinutes',
  'sleepMode',
  'lowPowerIdle',
  'rightHoldAction',
  'startupPage',
  'batteryCalibrationMv',
  'wifiSsid',
  'wifiPassword',
  '/api/time',
  '/api/upload',
  '/api/upload?sd=',
  'Fusion Pixel',
  '/api/fs/list',
  '/api/fs/upload',
  '/api/fs/download',
  '/api/fs/preview',
  '/api/fs/mkdir',
  '/api/fs/rename',
  '/api/fs/item',
  '/api/fs/restore',
  '/api/wifi/scan',
  '/api/ota',
];
for (const token of requiredTokens) {
  assert(html.includes(token), `Missing expected API token in bundle: ${token}`);
}

if (existsSync(distPath)) {
  const distHtml = readFileSync(distPath, 'utf8');
  assert.equal(html, distHtml, 'web_ui_html.h is out of sync with web/dist/index.html; run `npm run build:fw`');
}

console.log(
  `Embedded Preact web client passed: gzip=${gzBuf.length} B, raw=${html.length} B, etag=${etagValue}, offline-safe, all API endpoints present.`,
);

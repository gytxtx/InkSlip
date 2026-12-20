import { encodeConfigForm } from './deviceConfig';
import type {
  BookBookmarksResult,
  BookItem,
  ConfigForm,
  DeviceActionName,
  DeviceStatus,
  FontItem,
  FsListResult,
  Lang,
  ScreenSnapshot,
  SleepNoteData,
  TimeSyncResult,
  WeatherForm,
  WifiNetwork,
} from './types';
import { triggerBrowserDownload } from './utils/browser';

const TOKEN_KEY = 'eink_web_token';
const DEFAULT_TIMEOUT_MS = 15000;
const WIFI_SCAN_TIMEOUT_MS = 30000;
const UPLOAD_IDLE_TIMEOUT_MS = 30000;

let memoryToken = '';
let authEpoch = 0;

export class AuthRequiredError extends Error {
  constructor() {
    super('PIN authentication required');
    this.name = 'AuthRequiredError';
  }
}

export function getAuthToken(): string {
  if (memoryToken) return memoryToken;
  try {
    memoryToken = sessionStorage.getItem(TOKEN_KEY) || '';
    return memoryToken;
  } catch {
    return '';
  }
}

export function setAuthToken(token: string): void {
  if (token !== memoryToken) authEpoch++;
  memoryToken = token;
  try {
    if (token) sessionStorage.setItem(TOKEN_KEY, token);
    else sessionStorage.removeItem(TOKEN_KEY);
  } catch {
    // keep in-memory token active in restricted WebViews / private mode
  }
}

export function clearAuthToken(): void {
  authEpoch++;
  memoryToken = '';
  try {
    sessionStorage.removeItem(TOKEN_KEY);
  } catch {
    // ignore storage errors in restricted contexts
  }
}

let onUnauthorized: (() => void) | null = null;
export function setUnauthorizedHandler(fn: (() => void) | null): void {
  onUnauthorized = fn;
}

function handleUnauthorized(sentEpoch: number): void {
  if (sentEpoch !== authEpoch) return;
  clearAuthToken();
  onUnauthorized?.();
}

// Serialize all HTTP requests so ESP8266WebServer (single-connection synchronous) never stalls.
let reqChain: Promise<unknown> = Promise.resolve();
function enqueue<T>(fn: () => Promise<T>): Promise<T> {
  const next = reqChain.then(fn, fn);
  reqChain = next.then(
    () => undefined,
    () => undefined,
  );
  return next;
}

async function rawRequest(
  url: string,
  init: RequestInit = {},
  timeoutMs = DEFAULT_TIMEOUT_MS,
  enqueuedEpoch = authEpoch,
): Promise<Response> {
  if (url !== '/api/auth' && enqueuedEpoch !== authEpoch) {
    throw new AuthRequiredError();
  }
  const headers: Record<string, string> = {
    ...(init.headers as Record<string, string> | undefined),
    'X-Reader': '1',
  };
  const token = getAuthToken();
  if (token) headers['X-Reader-Token'] = token;

  const sentEpoch = authEpoch;
  const ctrl = timeoutMs > 0 && typeof AbortController !== 'undefined' ? new AbortController() : null;
  const timer = ctrl ? window.setTimeout(() => ctrl.abort(), timeoutMs) : null;
  try {
    const res = await fetch(url, {
      ...init,
      headers,
      cache: 'no-store',
      signal: ctrl?.signal ?? init.signal,
    });
    if (res.status === 401 && url !== '/api/auth') {
      handleUnauthorized(sentEpoch);
    }
    return res;
  } finally {
    if (timer !== null) window.clearTimeout(timer);
  }
}

function request(
  url: string,
  init: RequestInit = {},
  timeoutMs = DEFAULT_TIMEOUT_MS,
): Promise<Response> {
  const enqueuedEpoch = authEpoch;
  return enqueue(() => rawRequest(url, init, timeoutMs, enqueuedEpoch));
}

async function requestJson<T>(
  url: string,
  init?: RequestInit,
  timeoutMs = DEFAULT_TIMEOUT_MS,
): Promise<T> {
  const res = await request(url, init, timeoutMs);
  if (res.status === 401) throw new AuthRequiredError();
  if (!res.ok) throw new Error(`HTTP ${res.status}`);
  return res.json() as Promise<T>;
}

async function requestOk(url: string, init?: RequestInit): Promise<boolean> {
  try {
    return (await request(url, init)).ok;
  } catch {
    return false;
  }
}

async function requestStatus(
  url: string,
  init?: RequestInit,
): Promise<{ ok: boolean; status: number }> {
  try {
    const res = await request(url, init);
    return { ok: res.ok, status: res.status };
  } catch (err) {
    if (err instanceof AuthRequiredError) return { ok: false, status: 401 };
    return { ok: false, status: 0 };
  }
}

function formPost(fields: Record<string, string> | URLSearchParams): RequestInit {
  return {
    method: 'POST',
    body: fields instanceof URLSearchParams ? fields : new URLSearchParams(fields),
  };
}

function uploadMultipartXhr(
  url: string,
  file: File,
  onProgress?: (pct: number) => void,
): Promise<{ ok: boolean; status: number; text: string }> {
  const enqueuedEpoch = authEpoch;
  return enqueue(
    () =>
      new Promise((resolve) => {
        if (enqueuedEpoch !== authEpoch) {
          resolve({ ok: false, status: 401, text: '' });
          return;
        }
        const xhr = new XMLHttpRequest();
        const sentEpoch = authEpoch;
        let idleTimer: number | null = null;
        const resetIdleTimer = () => {
          if (idleTimer !== null) window.clearTimeout(idleTimer);
          idleTimer = window.setTimeout(() => xhr.abort(), UPLOAD_IDLE_TIMEOUT_MS);
        };
        const clearIdleTimer = () => {
          if (idleTimer !== null) {
            window.clearTimeout(idleTimer);
            idleTimer = null;
          }
        };

        xhr.open('POST', url, true);
        xhr.setRequestHeader('X-Reader', '1');
        const token = getAuthToken();
        if (token) xhr.setRequestHeader('X-Reader-Token', token);

        xhr.upload.onprogress = (ev) => {
          resetIdleTimer();
          if (onProgress && ev.lengthComputable && ev.total > 0) {
            onProgress(Math.min(100, Math.round((ev.loaded * 100) / ev.total)));
          }
        };
        xhr.onload = () => {
          clearIdleTimer();
          if (xhr.status === 401) {
            handleUnauthorized(sentEpoch);
          }
          resolve({
            ok: xhr.status >= 200 && xhr.status < 300,
            status: xhr.status,
            text: xhr.responseText || '',
          });
        };
        xhr.onerror = () => {
          clearIdleTimer();
          resolve({ ok: false, status: 0, text: '' });
        };
        xhr.onabort = () => {
          clearIdleTimer();
          resolve({ ok: false, status: 0, text: 'aborted' });
        };

        resetIdleTimer();
        const fd = new FormData();
        fd.append('file', file, file.name);
        xhr.send(fd);
      }),
  );
}

export interface PinAuthResult {
  ok: boolean;
  status: number;
  retryAfter: number;
}

export async function authenticatePin(pin: string): Promise<PinAuthResult> {
  try {
    const res = await request('/api/auth', formPost({ pin: pin.replace(/\D+/g, '') }));
    const data = (await res.json().catch(() => ({}))) as {
      ok?: boolean;
      token?: string;
      retryAfter?: number;
    };
    if (res.ok && data.ok && data.token) {
      setAuthToken(data.token);
      return { ok: true, status: res.status, retryAfter: 0 };
    }
    return {
      ok: false,
      status: res.status,
      retryAfter: typeof data.retryAfter === 'number' ? data.retryAfter : 0,
    };
  } catch {
    return { ok: false, status: 0, retryAfter: 0 };
  }
}

export const fetchStatus = (): Promise<DeviceStatus> => requestJson('/api/status');
export const fetchBooks = (): Promise<BookItem[]> => requestJson('/api/books');
export const fetchFonts = (): Promise<FontItem[]> => requestJson('/api/fonts');
export const scanWifi = (): Promise<WifiNetwork[]> =>
  requestJson('/api/wifi/scan', undefined, WIFI_SCAN_TIMEOUT_MS);

export const fetchBookBookmarks = (path: string, sd: boolean): Promise<BookBookmarksResult> =>
  requestJson(`/api/book/bookmarks?path=${encodeURIComponent(path)}&sd=${sd ? 1 : 0}`);

export function deleteBookBookmark(path: string, sd: boolean, offset?: number): Promise<boolean> {
  let url = `/api/book/bookmarks?path=${encodeURIComponent(path)}&sd=${sd ? 1 : 0}`;
  if (typeof offset === 'number') url += `&offset=${offset}`;
  return requestOk(url, { method: 'DELETE' });
}

export const resetBookProgress = (path: string, sd: boolean): Promise<boolean> =>
  requestOk('/api/book/reset-progress', formPost({ path, sd: sd ? '1' : '0' }));

export async function fetchScreenSnapshot(): Promise<ScreenSnapshot | null> {
  try {
    const res = await request('/api/screen');
    if (res.status === 401) throw new AuthRequiredError();
    if (!res.ok) return null;
    const buf = await res.arrayBuffer();
    const width = Number(res.headers.get('X-Width') || 296);
    const height = Number(res.headers.get('X-Height') || 128);
    return {
      width: Number.isFinite(width) && width > 0 ? width : 296,
      height: Number.isFinite(height) && height > 0 ? height : 128,
      portrait: res.headers.get('X-Portrait') === '1',
      inverted: res.headers.get('X-Inverted') === '1',
      bytes: new Uint8Array(buf),
    };
  } catch (err) {
    if (err instanceof AuthRequiredError) throw err;
    return null;
  }
}

export const triggerDeviceAction = (action: DeviceActionName): Promise<boolean> =>
  requestOk('/api/device/action', formPost({ action }));

export async function fetchSleepNote(): Promise<SleepNoteData | null> {
  try {
    return await requestJson<SleepNoteData>('/api/sleep/note');
  } catch (err) {
    if (err instanceof AuthRequiredError) throw err;
    return null;
  }
}

export const saveSleepNote = (note: SleepNoteData): Promise<boolean> =>
  requestOk('/api/sleep/note', formPost({ title: note.title, body: note.body, qr: note.qr }));

export async function uploadSleepWallpaper(bytes: Uint8Array): Promise<boolean> {
  const file = new File([bytes.slice()], 'sleep.bin', { type: 'application/octet-stream' });
  return (await uploadMultipartXhr('/api/sleep/wallpaper', file)).ok;
}

export const deleteSleepWallpaper = (): Promise<boolean> =>
  requestOk('/api/sleep/wallpaper', { method: 'DELETE' });

export async function uploadBookFile(
  file: File,
  onProgress?: (pct: number) => void,
  sd?: boolean,
): Promise<{ ok: boolean; status: number }> {
  const url = sd === undefined ? '/api/upload' : `/api/upload?sd=${sd ? 1 : 0}`;
  const res = await uploadMultipartXhr(url, file, onProgress);
  return { ok: res.ok, status: res.status };
}

export const deleteBook = (path: string, sd: boolean): Promise<boolean> =>
  requestOk(`/api/book?path=${encodeURIComponent(path)}&sd=${sd ? 1 : 0}`, { method: 'DELETE' });

export const restoreBook = (path: string, sd: boolean): Promise<boolean> =>
  requestOk(`/api/book/restore?path=${encodeURIComponent(path)}&sd=${sd ? 1 : 0}`, { method: 'POST' });

export const fetchFsList = (sd: boolean, dir: string): Promise<FsListResult> =>
  requestJson(`/api/fs/list?sd=${sd ? 1 : 0}&dir=${encodeURIComponent(dir || '/')}`);

export async function uploadFsFile(
  sd: boolean,
  dir: string,
  file: File,
  onProgress?: (pct: number) => void,
): Promise<{ ok: boolean; status: number }> {
  const url = `/api/fs/upload?sd=${sd ? 1 : 0}&dir=${encodeURIComponent(dir || '/')}`;
  const res = await uploadMultipartXhr(url, file, onProgress);
  return { ok: res.ok, status: res.status };
}

export async function downloadFsFile(sd: boolean, path: string, filename: string): Promise<boolean> {
  try {
    const res = await request(
      `/api/fs/download?sd=${sd ? 1 : 0}&path=${encodeURIComponent(path)}`,
      {},
      0,
    );
    if (!res.ok) return false;
    triggerBrowserDownload(await res.blob(), filename || 'download');
    return true;
  } catch {
    return false;
  }
}

export async function previewFsFile(
  sd: boolean,
  path: string,
): Promise<{ ok: boolean; text: string; truncated: boolean; totalSize: number }> {
  try {
    const res = await request(`/api/fs/preview?sd=${sd ? 1 : 0}&path=${encodeURIComponent(path)}`);
    if (!res.ok) return { ok: false, text: '', truncated: false, totalSize: 0 };
    const text = await res.text();
    return {
      ok: true,
      text,
      truncated: res.headers.get('X-Truncated') === '1',
      totalSize: Number(res.headers.get('X-File-Size') || text.length),
    };
  } catch {
    return { ok: false, text: '', truncated: false, totalSize: 0 };
  }
}

export const mkdirFs = (sd: boolean, path: string): Promise<{ ok: boolean; status: number }> =>
  requestStatus('/api/fs/mkdir', formPost({ sd: sd ? '1' : '0', path }));

export const renameFs = (
  sd: boolean,
  from: string,
  to: string,
): Promise<{ ok: boolean; status: number }> =>
  requestStatus('/api/fs/rename', formPost({ sd: sd ? '1' : '0', from, to }));

export const deleteFsItem = (
  sd: boolean,
  path: string,
  permanent: boolean,
): Promise<{ ok: boolean; status: number }> =>
  requestStatus(
    `/api/fs/item?sd=${sd ? 1 : 0}&path=${encodeURIComponent(path)}&permanent=${permanent ? 1 : 0}`,
    { method: 'DELETE' },
  );

export const restoreFsItem = (sd: boolean, path: string): Promise<boolean> =>
  requestOk('/api/fs/restore', formPost({ sd: sd ? '1' : '0', path }));

export async function uploadOtaFirmware(
  file: File,
  onProgress?: (pct: number) => void,
): Promise<{ ok: boolean; status: number; error?: string }> {
  const res = await uploadMultipartXhr('/api/ota', file, onProgress);
  if (res.ok) return { ok: true, status: res.status };
  try {
    const parsed = JSON.parse(res.text) as { error?: string };
    return { ok: false, status: res.status, error: parsed.error || `HTTP ${res.status}` };
  } catch {
    return { ok: false, status: res.status, error: res.text || `HTTP ${res.status}` };
  }
}

export const selectFont = (path: string): Promise<boolean> =>
  requestOk(`/api/font?path=${encodeURIComponent(path)}`, { method: 'POST' });

export function syncWeather(form: WeatherForm): Promise<boolean> {
  const params = new URLSearchParams({
    city: form.city.trim(),
    cond: form.cond.trim(),
    temp: form.temp.trim(),
    min: form.min.trim(),
    max: form.max.trim(),
  });
  if (typeof form.condCode === 'number' && form.condCode > 0) {
    params.set('condCode', String(form.condCode));
  }
  if (form.humi.trim()) params.set('humi', form.humi.trim());
  for (let i = 0; i < Math.min(3, form.forecast.length); i++) {
    const d = form.forecast[i];
    const lbl = d.label.trim();
    const cond = d.cond.trim();
    const lo = d.low.trim();
    const hi = d.high.trim();
    if (lbl && cond && lo && hi) {
      const slot = typeof d.labelSlot === 'number' && d.labelSlot > 0 ? d.labelSlot : 0;
      const code = typeof d.condCode === 'number' && d.condCode > 0 ? d.condCode : 0;
      params.set(`f${i}`, `${lbl}|${cond}|${lo}|${hi}|${slot}|${code}`);
    }
  }
  return requestOk('/api/weather', formPost(params));
}

export const saveLanguage = (locale: Lang): Promise<boolean> => saveConfig({ locale });

export const saveConfig = (cfg: Partial<ConfigForm>): Promise<boolean> =>
  requestOk('/api/config', formPost(encodeConfigForm(cfg)));

export const resetConfig = (): Promise<boolean> =>
  requestOk('/api/config/reset', { method: 'POST' });

export async function syncTime(now = new Date()): Promise<TimeSyncResult | null> {
  const body = new URLSearchParams({
    year: String(now.getUTCFullYear()),
    month: String(now.getUTCMonth() + 1),
    day: String(now.getUTCDate()),
    hour: String(now.getUTCHours()),
    minute: String(now.getUTCMinutes()),
    second: String(now.getUTCSeconds()),
  });
  try {
    const res = await request('/api/time', formPost(body));
    if (!res.ok) return null;
    return res.json();
  } catch {
    return null;
  }
}

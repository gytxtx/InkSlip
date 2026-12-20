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

const TOKEN_KEY = 'eink_web_token';

export class AuthRequiredError extends Error {
  constructor() {
    super('PIN authentication required');
    this.name = 'AuthRequiredError';
  }
}

export function getAuthToken(): string {
  try {
    return sessionStorage.getItem(TOKEN_KEY) || '';
  } catch {
    return '';
  }
}

export function setAuthToken(token: string): void {
  try {
    if (token) sessionStorage.setItem(TOKEN_KEY, token);
    else sessionStorage.removeItem(TOKEN_KEY);
  } catch {
    // ignore storage errors in restricted contexts
  }
}

export function clearAuthToken(): void {
  setAuthToken('');
}

let onUnauthorized: (() => void) | null = null;
export function setUnauthorizedHandler(fn: (() => void) | null): void {
  onUnauthorized = fn;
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

async function rawRequest(url: string, init: RequestInit = {}): Promise<Response> {
  const headers: Record<string, string> = {
    ...(init.headers as Record<string, string> | undefined),
    'X-Reader': '1',
  };
  const token = getAuthToken();
  if (token) headers['X-Reader-Token'] = token;

  const res = await fetch(url, {
    ...init,
    headers,
    cache: 'no-store',
  });
  if (res.status === 401 && url !== '/api/auth') {
    clearAuthToken();
    onUnauthorized?.();
  }
  return res;
}

function request(url: string, init: RequestInit = {}): Promise<Response> {
  return enqueue(() => rawRequest(url, init));
}

function uploadMultipartXhr(
  url: string,
  file: File,
  onProgress?: (pct: number) => void,
): Promise<{ ok: boolean; status: number; text: string }> {
  return enqueue(
    () =>
      new Promise((resolve) => {
        const xhr = new XMLHttpRequest();
        xhr.open('POST', url, true);
        xhr.setRequestHeader('X-Reader', '1');
        const token = getAuthToken();
        if (token) xhr.setRequestHeader('X-Reader-Token', token);

        xhr.upload.onprogress = (ev) => {
          if (onProgress && ev.lengthComputable && ev.total > 0) {
            onProgress(Math.min(100, Math.round((ev.loaded * 100) / ev.total)));
          }
        };
        xhr.onload = () => {
          if (xhr.status === 401) {
            clearAuthToken();
            onUnauthorized?.();
          }
          resolve({
            ok: xhr.status >= 200 && xhr.status < 300,
            status: xhr.status,
            text: xhr.responseText || '',
          });
        };
        xhr.onerror = () => resolve({ ok: false, status: 0, text: '' });
        xhr.onabort = () => resolve({ ok: false, status: 0, text: 'aborted' });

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
    const clean = pin.replace(/\D+/g, '');
    const res = await request('/api/auth', {
      method: 'POST',
      body: new URLSearchParams({ pin: clean }),
    });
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

export async function fetchStatus(): Promise<DeviceStatus> {
  const res = await request('/api/status');
  if (res.status === 401) throw new AuthRequiredError();
  if (!res.ok) throw new Error(`HTTP ${res.status}`);
  return res.json();
}

export async function fetchBooks(): Promise<BookItem[]> {
  const res = await request('/api/books');
  if (res.status === 401) throw new AuthRequiredError();
  if (!res.ok) throw new Error(`HTTP ${res.status}`);
  return res.json();
}

export async function fetchBookBookmarks(path: string, sd: boolean): Promise<BookBookmarksResult> {
  const url = `/api/book/bookmarks?path=${encodeURIComponent(path)}&sd=${sd ? 1 : 0}`;
  const res = await request(url);
  if (res.status === 401) throw new AuthRequiredError();
  if (!res.ok) throw new Error(`HTTP ${res.status}`);
  return res.json();
}

export async function deleteBookBookmark(
  path: string,
  sd: boolean,
  offset?: number,
): Promise<boolean> {
  try {
    let url = `/api/book/bookmarks?path=${encodeURIComponent(path)}&sd=${sd ? 1 : 0}`;
    if (typeof offset === 'number') url += `&offset=${offset}`;
    const res = await request(url, { method: 'DELETE' });
    return res.ok;
  } catch {
    return false;
  }
}

export async function resetBookProgress(path: string, sd: boolean): Promise<boolean> {
  try {
    const res = await request('/api/book/reset-progress', {
      method: 'POST',
      body: new URLSearchParams({ path, sd: sd ? '1' : '0' }),
    });
    return res.ok;
  } catch {
    return false;
  }
}

export async function fetchFonts(): Promise<FontItem[]> {
  const res = await request('/api/fonts');
  if (res.status === 401) throw new AuthRequiredError();
  if (!res.ok) throw new Error(`HTTP ${res.status}`);
  return res.json();
}

export async function fetchScreenSnapshot(): Promise<ScreenSnapshot | null> {
  try {
    const res = await request('/api/screen');
    if (res.status === 401) throw new AuthRequiredError();
    if (!res.ok) return null;
    const buf = await res.arrayBuffer();
    const width = Number(res.headers.get('X-Width') || 296);
    const height = Number(res.headers.get('X-Height') || 128);
    const portrait = res.headers.get('X-Portrait') === '1';
    const inverted = res.headers.get('X-Inverted') === '1';
    return {
      width: Number.isFinite(width) && width > 0 ? width : 296,
      height: Number.isFinite(height) && height > 0 ? height : 128,
      portrait,
      inverted,
      bytes: new Uint8Array(buf),
    };
  } catch (err) {
    if (err instanceof AuthRequiredError) throw err;
    return null;
  }
}

export async function triggerDeviceAction(action: DeviceActionName): Promise<boolean> {
  try {
    const res = await request('/api/device/action', {
      method: 'POST',
      body: new URLSearchParams({ action }),
    });
    return res.ok;
  } catch {
    return false;
  }
}

export async function fetchSleepNote(): Promise<SleepNoteData | null> {
  try {
    const res = await request('/api/sleep/note');
    if (res.status === 401) throw new AuthRequiredError();
    if (!res.ok) return null;
    return res.json();
  } catch (err) {
    if (err instanceof AuthRequiredError) throw err;
    return null;
  }
}

export async function saveSleepNote(note: SleepNoteData): Promise<boolean> {
  try {
    const res = await request('/api/sleep/note', {
      method: 'POST',
      body: new URLSearchParams({
        title: note.title,
        body: note.body,
        qr: note.qr,
      }),
    });
    return res.ok;
  } catch {
    return false;
  }
}

export async function uploadSleepWallpaper(bytes: Uint8Array): Promise<boolean> {
  const copy = new Uint8Array(bytes.byteLength);
  copy.set(bytes);
  const file = new File([copy], 'sleep.bin', { type: 'application/octet-stream' });
  const res = await uploadMultipartXhr('/api/sleep/wallpaper', file);
  return res.ok;
}

export async function deleteSleepWallpaper(): Promise<boolean> {
  try {
    const res = await request('/api/sleep/wallpaper', { method: 'DELETE' });
    return res.ok;
  } catch {
    return false;
  }
}

export async function uploadBookFile(
  file: File,
  onProgress?: (pct: number) => void,
  sd?: boolean,
): Promise<{ ok: boolean; status: number }> {
  const url = sd === undefined ? '/api/upload' : `/api/upload?sd=${sd ? 1 : 0}`;
  const res = await uploadMultipartXhr(url, file, onProgress);
  return { ok: res.ok, status: res.status };
}

export async function deleteBook(path: string, sd: boolean): Promise<boolean> {
  try {
    const url = `/api/book?path=${encodeURIComponent(path)}&sd=${sd ? 1 : 0}`;
    const res = await request(url, { method: 'DELETE' });
    return res.ok;
  } catch {
    return false;
  }
}

export async function restoreBook(path: string, sd: boolean): Promise<boolean> {
  try {
    const url = `/api/book/restore?path=${encodeURIComponent(path)}&sd=${sd ? 1 : 0}`;
    const res = await request(url, { method: 'POST' });
    return res.ok;
  } catch {
    return false;
  }
}

// --- Complete File Manager APIs ---
export async function fetchFsList(sd: boolean, dir: string): Promise<FsListResult> {
  const url = `/api/fs/list?sd=${sd ? 1 : 0}&dir=${encodeURIComponent(dir || '/')}`;
  const res = await request(url);
  if (res.status === 401) throw new AuthRequiredError();
  if (!res.ok) throw new Error(`HTTP ${res.status}`);
  return res.json();
}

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
    const url = `/api/fs/download?sd=${sd ? 1 : 0}&path=${encodeURIComponent(path)}`;
    const res = await request(url);
    if (!res.ok) return false;
    const blob = await res.blob();
    const objUrl = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = objUrl;
    a.download = filename || 'download';
    document.body.appendChild(a);
    a.click();
    a.remove();
    window.setTimeout(() => URL.revokeObjectURL(objUrl), 1000);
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
    const url = `/api/fs/preview?sd=${sd ? 1 : 0}&path=${encodeURIComponent(path)}`;
    const res = await request(url);
    if (!res.ok) return { ok: false, text: '', truncated: false, totalSize: 0 };
    const text = await res.text();
    const truncated = res.headers.get('X-Truncated') === '1';
    const totalSize = Number(res.headers.get('X-File-Size') || text.length);
    return { ok: true, text, truncated, totalSize };
  } catch {
    return { ok: false, text: '', truncated: false, totalSize: 0 };
  }
}

export async function mkdirFs(sd: boolean, path: string): Promise<{ ok: boolean; status: number }> {
  try {
    const res = await request('/api/fs/mkdir', {
      method: 'POST',
      body: new URLSearchParams({ sd: sd ? '1' : '0', path }),
    });
    return { ok: res.ok, status: res.status };
  } catch {
    return { ok: false, status: 0 };
  }
}

export async function renameFs(
  sd: boolean,
  from: string,
  to: string,
): Promise<{ ok: boolean; status: number }> {
  try {
    const res = await request('/api/fs/rename', {
      method: 'POST',
      body: new URLSearchParams({ sd: sd ? '1' : '0', from, to }),
    });
    return { ok: res.ok, status: res.status };
  } catch {
    return { ok: false, status: 0 };
  }
}

export async function deleteFsItem(
  sd: boolean,
  path: string,
  permanent: boolean,
): Promise<{ ok: boolean; status: number }> {
  try {
    const url =
      `/api/fs/item?sd=${sd ? 1 : 0}&path=${encodeURIComponent(path)}` +
      `&permanent=${permanent ? 1 : 0}`;
    const res = await request(url, { method: 'DELETE' });
    return { ok: res.ok, status: res.status };
  } catch {
    return { ok: false, status: 0 };
  }
}

export async function restoreFsItem(sd: boolean, path: string): Promise<boolean> {
  try {
    const res = await request('/api/fs/restore', {
      method: 'POST',
      body: new URLSearchParams({ sd: sd ? '1' : '0', path }),
    });
    return res.ok;
  } catch {
    return false;
  }
}

export async function scanWifi(): Promise<WifiNetwork[]> {
  const res = await request('/api/wifi/scan');
  if (res.status === 401) throw new AuthRequiredError();
  if (!res.ok) throw new Error(`HTTP ${res.status}`);
  return res.json();
}

export async function uploadOtaFirmware(
  file: File,
  onProgress?: (pct: number) => void,
): Promise<{ ok: boolean; error?: string }> {
  const res = await uploadMultipartXhr('/api/ota', file, onProgress);
  if (res.ok) return { ok: true };
  try {
    const parsed = JSON.parse(res.text) as { error?: string };
    return { ok: false, error: parsed.error || `HTTP ${res.status}` };
  } catch {
    return { ok: false, error: res.text || `HTTP ${res.status}` };
  }
}

export async function selectFont(path: string): Promise<boolean> {
  try {
    const url = `/api/font?path=${encodeURIComponent(path)}`;
    const res = await request(url, { method: 'POST' });
    return res.ok;
  } catch {
    return false;
  }
}

export async function syncWeather(form: WeatherForm): Promise<boolean> {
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
  try {
    const res = await request('/api/weather', { method: 'POST', body: params });
    return res.ok;
  } catch {
    return false;
  }
}

export function saveLanguage(locale: Lang): Promise<boolean> {
  return saveConfig({ locale });
}

export async function saveConfig(cfg: Partial<ConfigForm>): Promise<boolean> {
  try {
    const res = await request('/api/config', { method: 'POST', body: encodeConfigForm(cfg) });
    return res.ok;
  } catch {
    return false;
  }
}

export async function resetConfig(): Promise<boolean> {
  try {
    const res = await request('/api/config/reset', { method: 'POST' });
    return res.ok;
  } catch {
    return false;
  }
}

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
    const res = await request('/api/time', { method: 'POST', body });
    if (!res.ok) return null;
    return res.json();
  } catch {
    return null;
  }
}

import {
  API_ENDPOINTS,
  API_HEADERS,
  API_VERSION,
  PUBLIC_CONFIG_DEFAULTS,
  type ApiEndpointSpec,
  type AuthResponse,
  type BookStateResponse,
  type ConfigPatch,
  type ErrorBody,
  type FontsListResponse,
  type FsEntry,
  type FsListResponse,
  type MemoSlip,
  type OkResponse,
  type PublicConfig,
  type SystemInfo,
  type WeatherPayload,
  type WeatherStatusResponse,
  type WifiSavedNetworksResponse,
  type WifiScanResponse,
} from './generated/schema';

export type SystemActionName = 'exitTransfer' | 'sleep' | 'reboot' | 'storageClear';

export class ApiError extends Error {
  readonly status: number;
  readonly code: string;
  readonly retryAfterMs?: number;

  constructor(status: number, code: string, retryAfterMs?: number) {
    super(code);
    this.name = 'ApiError';
    this.status = status;
    this.code = code;
    this.retryAfterMs = retryAfterMs;
  }
}

let queueTail: Promise<unknown> = Promise.resolve();
let authToken = '';
let unauthorizedHandler: (() => void) | null = null;
export const MOCK_ENABLED =
  typeof import.meta.env !== 'undefined' &&
  import.meta.env.DEV &&
  import.meta.env.VITE_MOCK_DATA === '1';

const mockFiles: Record<string, FsEntry[]> = {
  '/books': [
    { name: 'The Little Prince.txt', size: 184320, isDir: false },
    { name: 'Designing Data-Intensive Applications.txt', size: 2457600, isDir: false },
    { name: 'notes', size: 0, isDir: true },
  ],
  '/books/notes': [
    { name: '2026-12-22.txt', size: 4096, isDir: false },
    { name: 'quotes.txt', size: 12288, isDir: false },
  ],
  '/fonts': [
    { name: 'NotoSansCJK-Regular.rfnt', size: 7340032, isDir: false },
    { name: 'SourceHanSerif-Regular.rfnt', size: 6815744, isDir: false },
  ],
  '/mnt/mmcblk0p1': [
    { name: 'inbox', size: 0, isDir: true },
    { name: '旅行阅读清单.txt', size: 32768, isDir: false },
  ],
  '/mnt/mmcblk0p1/inbox': [
    { name: '待整理.epub', size: 1048576, isDir: false },
    { name: '会议记录.txt', size: 16384, isDir: false },
  ],
};

let mockConfig: PublicConfig = { ...PUBLIC_CONFIG_DEFAULTS, utcOffsetMinutes: 480, wifiSsid: 'InkSlip-Lab' };
let mockSavedWifi = [
  { ssid: 'InkSlip-Lab', active: true },
  { ssid: 'Studio-2.4G', active: false },
  { ssid: 'Guest', active: false },
];
let mockMemo: MemoSlip = {
  title: '今日阅读',
  body: '完成第 4 章\n记录三个值得回看的段落',
  qrPayload: 'https://example.invalid/inkslip/demo',
};
let mockWeather: WeatherStatusResponse = {
  hasWeather: true,
  stale: false,
  city: '北京',
  condition: '多云',
  condCode: 2,
  tempTenths: 230,
  minTenths: 180,
  maxTenths: 280,
  humidityPct: 62,
  windScale: 3,
  updatedUtcSec: Math.max(0, Math.floor(Date.now() / 1000) - 1577836800),
  days: [
    { labelSlot: 1, condCode: 2, cond: '多云', lowC: 18, highC: 28 },
    { labelSlot: 2, condCode: 5, cond: '小雨', lowC: 17, highC: 24 },
    { labelSlot: 3, condCode: 1, cond: '晴', lowC: 19, highC: 30 },
  ],
  indoorSupported: true,
  indoorValid: true,
  indoorTempTenths: 245,
  indoorHumiPct: 51,
  indoorRangeValid: true,
  indoorMinTempTenths: 220,
  indoorMaxTempTenths: 256,
  indoorMinHumiPct: 45,
  indoorMaxHumiPct: 56,
  syncState: 'ok',
  syncLastAttemptUtcSec: Math.max(0, Math.floor(Date.now() / 1000) - 1577836800),
  syncLastSuccessUtcSec: Math.max(0, Math.floor(Date.now() / 1000) - 1577836800),
  syncError: '',
};

function mockSystem(): SystemInfo {
  return {
    apiVersion: API_VERSION, board: 'ESP32-S3 DevKit', caps: 1 | (1 << 4), wifiMode: 'ap', transferActive: true,
    sdMounted: true, timeValid: true, utcSeconds: Math.floor(Date.now() / 1000),
    batteryValid: true, batteryPct: 78, freeHeap: 184320, maxFreeBlock: 131072, uptimeMs: 1000 * 60 * 47,
    partitions: [
      {
        number: 1, path: '/mnt/mmcblk0p1', label: 'Books', state: 'mounted',
        totalBytes: 8 * 1024 * 1024 * 1024, freeBytes: 5 * 1024 * 1024 * 1024,
      },
    ],
  };
}

let mockActiveFontPath = '/fonts/NotoSansCJK-Regular.rfnt';
let mockActiveUiFontPath = '';

function mockFonts(): FontsListResponse {
  return {
    activePath: mockActiveFontPath,
    activeUiPath: mockActiveUiFontPath,
    entries: [
      { path: '/usr/fonts/fusion12.rfnt', size: 14336, system: true, valid: true },
      { path: '/fonts/NotoSansCJK-Regular.rfnt', size: 7340032, system: false, valid: true },
      { path: '/fonts/SourceHanSerif-Regular.rfnt', size: 6815744, system: false, valid: true },
    ],
  };
}

function mockPbm(): ArrayBuffer {
  const width = 400;
  const height = 300;
  const rowBytes = Math.ceil(width / 8);
  const header = new TextEncoder().encode(`P4\\n${width} ${height}\\n`);
  const data = new Uint8Array(rowBytes * height);
  for (let y = 0; y < height; y++) {
    for (let x = 0; x < width; x++) {
      const border = x < 3 || y < 3 || x >= width - 3 || y >= height - 3;
      const stripe = (x > 38 && x < 360 && y > 70 && y < 74) || (x > 38 && x < 200 && y > 198 && y < 202);
      if (border || stripe) data[y * rowBytes + (x >> 3)] |= 0x80 >> (x & 7);
    }
  }
  const result = new Uint8Array(header.length + data.length);
  result.set(header); result.set(data, header.length);
  return result.buffer;
}

/**
 * Serializes all device HTTP requests so the embedded server handles one
 * operation at a time without overlapping WorkArena or Wi-Fi buffers.
 */
export function enqueue<T>(task: () => Promise<T>): Promise<T> {
  const run = queueTail.then(task, task);
  queueTail = run.then(
    () => undefined,
    () => undefined,
  );
  return run;
}

export function setAuthToken(token: string): void {
  authToken = token;
}

export function getAuthToken(): string {
  return authToken;
}

export function clearAuthToken(): void {
  authToken = '';
}

export function onUnauthorized(handler: (() => void) | null): void {
  unauthorizedHandler = handler;
}

function buildHeaders(spec: ApiEndpointSpec, jsonBody = false): Record<string, string> {
  const headers: Record<string, string> = {};
  if (spec.requiresCsrfHeader) {
    headers[API_HEADERS.csrf] = API_HEADERS.csrfValue;
  }
  if (spec.auth === 'token' && authToken) {
    headers[API_HEADERS.authToken] = authToken;
  }
  if (jsonBody) {
    headers['Content-Type'] = 'application/json';
  }
  return headers;
}

async function parseError(res: Response): Promise<ApiError> {
  let code = `http_${res.status}`;
  let retryAfterMs: number | undefined;
  try {
    const body = (await res.json()) as Partial<ErrorBody>;
    if (typeof body.error === 'string' && body.error) code = body.error;
    if (typeof body.retryAfterMs === 'number') retryAfterMs = body.retryAfterMs;
  } catch {
    // Keep fallback status code.
  }
  if (res.status === 401 && authToken) {
    authToken = '';
    unauthorizedHandler?.();
  }
  return new ApiError(res.status, code, retryAfterMs);
}

function withQuery(path: string, params?: Record<string, string>): string {
  if (!params) return path;
  const qs = new URLSearchParams(params).toString();
  return qs ? `${path}?${qs}` : path;
}

async function mockJson<T>(
  spec: ApiEndpointSpec,
  options?: { query?: Record<string, string>; body?: unknown },
): Promise<T> {
  const query = options?.query ?? {};
  switch (spec.id) {
    case 'auth': return { token: 'mock-token' } as T;
    case 'systemInfo': return mockSystem() as T;
    case 'configGet': return mockConfig as T;
    case 'configPatch': {
      const patch = (options?.body ?? {}) as ConfigPatch;
      mockConfig = { ...mockConfig, ...patch };
      if (typeof patch.wifiSsid === 'string' && patch.wifiSsid.length > 0) {
        const ssid = patch.wifiSsid;
        mockSavedWifi = [
          { ssid, active: true },
          ...mockSavedWifi.filter((item) => item.ssid !== ssid).map((item) => ({ ...item, active: false })),
        ].slice(0, 4);
      }
      return { ok: true } as T;
    }
    case 'configReset':
      mockConfig = { ...PUBLIC_CONFIG_DEFAULTS, utcOffsetMinutes: 480, wifiSsid: 'InkSlip-Lab' };
      mockSavedWifi = [
        { ssid: 'InkSlip-Lab', active: true },
        { ssid: 'Studio-2.4G', active: false },
        { ssid: 'Guest', active: false },
      ];
      mockActiveFontPath = '/fonts/NotoSansCJK-Regular.rfnt';
      mockActiveUiFontPath = '';
      return { ok: true } as T;
    case 'fsList': {
      const path = query.path ?? '/books';
      return { path, entries: mockFiles[path] ?? [] } as T;
    }
    case 'bookStateGet':
      return { path: query.path ?? '', fileSize: 184320, hasResume: true, resumeOffset: 98304, preference: 1, bookmarks: [12288, 65536] } as T;
    case 'fontsList': return mockFonts() as T;
    case 'fontsSetActive': {
      const body = (options?.body ?? {}) as { path?: string; target?: string };
      if (body.target === 'ui') mockActiveUiFontPath = body.path ?? '';
      else mockActiveFontPath = body.path ?? '';
      return { ok: true } as T;
    }
    case 'memoGet': return mockMemo as T;
    case 'weatherGet': return mockWeather as T;
    case 'weatherPut': {
      const p = (options?.body ?? {}) as WeatherPayload;
      mockWeather = {
        ...mockWeather,
        hasWeather: true,
        stale: false,
        city: p.city ?? '',
        condition: p.condition ?? '',
        condCode: p.condCode ?? 0,
        tempTenths: p.tempTenths,
        minTenths: p.minTenths,
        maxTenths: p.maxTenths,
        humidityPct: p.humidityPct,
        windScale: p.windScale,
        updatedUtcSec: p.updatedUtcSec ?? Math.max(0, Math.floor(Date.now() / 1000) - 1577836800),
        days: p.days ?? [],
      };
      return { ok: true } as T;
    }
    case 'weatherSync': {
      const now = Math.max(0, Math.floor(Date.now() / 1000) - 1577836800);
      mockWeather = {
        ...mockWeather,
        stale: false,
        syncState: 'ok',
        syncLastAttemptUtcSec: now,
        syncLastSuccessUtcSec: now,
        syncError: '',
      };
      return { ok: true } as T;
    }
    case 'wifiScan':
      return { networks: [
        { ssid: 'InkSlip-Lab', rssi: -42, channel: 6, encrypted: true },
        { ssid: 'Studio-2.4G', rssi: -67, channel: 1, encrypted: true },
        { ssid: 'Guest', rssi: -78, channel: 11, encrypted: false },
      ] } as T;
    case 'wifiNetworks':
      return { maxNetworks: 4, networks: mockSavedWifi } as T;
    case 'wifiSetActive': {
      const body = (options?.body ?? {}) as { ssid?: string };
      if (!body.ssid || !mockSavedWifi.some((item) => item.ssid === body.ssid)) {
        throw new ApiError(404, 'not_found');
      }
      mockSavedWifi = mockSavedWifi.map((item) => ({ ...item, active: item.ssid === body.ssid }));
      mockConfig = { ...mockConfig, wifiSsid: body.ssid };
      return { ok: true } as T;
    }
    case 'wifiForget': {
      const ssid = query.ssid ?? '';
      if (!mockSavedWifi.some((item) => item.ssid === ssid)) {
        throw new ApiError(404, 'not_found');
      }
      const wasActive = mockSavedWifi.some((item) => item.ssid === ssid && item.active);
      mockSavedWifi = mockSavedWifi.filter((item) => item.ssid !== ssid);
      if (wasActive) mockConfig = { ...mockConfig, wifiSsid: '' };
      return { ok: true } as T;
    }
    default: return { ok: true } as T;
  }
}

const DEFAULT_TIMEOUT_MS = 15000;

async function fetchWithTimeout(
  url: string,
  init: RequestInit,
  timeoutMs = DEFAULT_TIMEOUT_MS,
): Promise<Response> {
  if (typeof AbortController === 'undefined' || timeoutMs <= 0) {
    return await fetch(url, init);
  }
  const ctrl = new AbortController();
  const timer = setTimeout(() => ctrl.abort(), timeoutMs);
  try {
    return await fetch(url, { ...init, signal: ctrl.signal });
  } catch (err) {
    if (ctrl.signal.aborted) {
      throw new ApiError(0, 'timeout');
    }
    throw err;
  } finally {
    clearTimeout(timer);
  }
}

async function requestJson<T>(
  spec: ApiEndpointSpec,
  options?: { query?: Record<string, string>; body?: unknown },
): Promise<T> {
  if (MOCK_ENABLED) {
    return enqueue(async () => {
      if (spec.id === 'memoPut') mockMemo = options?.body as MemoSlip;
      return mockJson<T>(spec, options);
    });
  }
  return enqueue(async () => {
    if (spec.auth === 'token' && !authToken) {
      throw new ApiError(401, 'unauthorized');
    }
    const hasBody = options?.body !== undefined;
    const res = await fetchWithTimeout(withQuery(spec.path, options?.query), {
      method: spec.method,
      headers: buildHeaders(spec, hasBody),
      body: hasBody ? JSON.stringify(options.body) : undefined,
      cache: 'no-store',
    });
    if (!res.ok) throw await parseError(res);
    return (await res.json()) as T;
  });
}

async function requestBinary(
  spec: ApiEndpointSpec,
  query?: Record<string, string>,
): Promise<ArrayBuffer> {
  if (MOCK_ENABLED) return enqueue(async () => mockPbm());
  return enqueue(async () => {
    if (spec.auth === 'token' && !authToken) {
      throw new ApiError(401, 'unauthorized');
    }
    const res = await fetchWithTimeout(withQuery(spec.path, query), {
      method: spec.method,
      headers: buildHeaders(spec, false),
      cache: 'no-store',
    });
    if (!res.ok) throw await parseError(res);
    return await res.arrayBuffer();
  });
}

function uploadMultipart(
  spec: ApiEndpointSpec,
  fieldName: string,
  file: Blob,
  fileName: string,
  query?: Record<string, string>,
  onProgress?: (pct: number) => void,
): Promise<OkResponse> {
  if (MOCK_ENABLED) {
    return enqueue(async () => {
      onProgress?.(100);
      return { ok: true };
    });
  }
  return enqueue(async () => {
    if (spec.auth === 'token' && !authToken) {
      throw new ApiError(401, 'unauthorized');
    }
    const url = withQuery(spec.path, query);
    const form = new FormData();
    form.append(fieldName, file, fileName);

    if (typeof XMLHttpRequest !== 'undefined' && onProgress) {
      return await new Promise<OkResponse>((resolve, reject) => {
        const xhr = new XMLHttpRequest();
        xhr.open(spec.method, url, true);
        const headers = buildHeaders(spec, false);
        for (const [k, v] of Object.entries(headers)) {
          xhr.setRequestHeader(k, v);
        }
        xhr.upload.onprogress = (ev) => {
          if (ev.lengthComputable && ev.total > 0) {
            onProgress(Math.min(100, Math.round((ev.loaded / ev.total) * 100)));
          }
        };
        xhr.onload = () => {
          if (xhr.status >= 200 && xhr.status < 300) {
            onProgress(100);
            try {
              resolve(JSON.parse(xhr.responseText) as OkResponse);
            } catch {
              resolve({ ok: true });
            }
            return;
          }
          let code = `http_${xhr.status}`;
          let retryAfterMs: number | undefined;
          try {
            const err = JSON.parse(xhr.responseText) as Partial<ErrorBody>;
            if (typeof err.error === 'string') code = err.error;
            if (typeof err.retryAfterMs === 'number') retryAfterMs = err.retryAfterMs;
          } catch {
            // Keep fallback.
          }
          if (xhr.status === 401 && authToken) {
            authToken = '';
            unauthorizedHandler?.();
          }
          reject(new ApiError(xhr.status, code, retryAfterMs));
        };
        xhr.onerror = () => reject(new ApiError(0, 'network_error'));
        xhr.onabort = () => reject(new ApiError(0, 'aborted'));
        xhr.ontimeout = () => reject(new ApiError(0, 'timeout'));
        xhr.send(form);
      });
    }

    const res = await fetch(url, {
      method: spec.method,
      headers: buildHeaders(spec, false),
      body: form,
      cache: 'no-store',
    });
    if (!res.ok) throw await parseError(res);
    return (await res.json()) as OkResponse;
  });
}

export async function authenticate(pin: string): Promise<AuthResponse> {
  const res = await requestJson<AuthResponse>(API_ENDPOINTS.auth, { body: { pin } });
  setAuthToken(res.token);
  return res;
}

export function getSystemInfo(): Promise<SystemInfo> {
  return requestJson<SystemInfo>(API_ENDPOINTS.systemInfo);
}

export function syncSystemTime(utcSeconds: number): Promise<OkResponse> {
  return requestJson<OkResponse>(API_ENDPOINTS.systemTime, { body: { utcSeconds } });
}

export function sendSystemAction(action: SystemActionName): Promise<OkResponse> {
  return requestJson<OkResponse>(API_ENDPOINTS.systemAction, { body: { action } });
}

export function clearCache(): Promise<OkResponse> {
  return requestJson<OkResponse>(API_ENDPOINTS.systemCacheClear);
}

export function getSystemScreen(): Promise<ArrayBuffer> {
  return requestBinary(API_ENDPOINTS.systemScreen);
}

export function getConfig(): Promise<PublicConfig> {
  return requestJson<PublicConfig>(API_ENDPOINTS.configGet);
}

export function patchConfig(patch: ConfigPatch): Promise<OkResponse> {
  return requestJson<OkResponse>(API_ENDPOINTS.configPatch, { body: patch });
}

export function resetConfig(): Promise<OkResponse> {
  return requestJson<OkResponse>(API_ENDPOINTS.configReset);
}

export function listFs(path: string): Promise<FsListResponse> {
  return requestJson<FsListResponse>(API_ENDPOINTS.fsList, { query: { path } });
}

export async function downloadFsFile(path: string): Promise<Blob> {
  const buf = await requestBinary(API_ENDPOINTS.fsDownload, { path });
  return new Blob([buf], { type: 'application/octet-stream' });
}

export function uploadFsFile(
  path: string,
  file: Blob,
  fileName: string,
  onProgress?: (pct: number) => void,
): Promise<OkResponse> {
  return uploadMultipart(API_ENDPOINTS.fsUpload, 'file', file, fileName, { path }, onProgress);
}

export function mkdirFs(path: string): Promise<OkResponse> {
  return requestJson<OkResponse>(API_ENDPOINTS.fsMkdir, { query: { path } });
}

export function moveFs(from: string, to: string): Promise<OkResponse> {
  return requestJson<OkResponse>(API_ENDPOINTS.fsMove, { body: { from, to } });
}

export function deleteFs(path: string): Promise<OkResponse> {
  return requestJson<OkResponse>(API_ENDPOINTS.fsDelete, { query: { path } });
}

export function getBookState(path: string): Promise<BookStateResponse> {
  return requestJson<BookStateResponse>(API_ENDPOINTS.bookStateGet, { query: { path } });
}

export function deleteBookState(path: string): Promise<OkResponse> {
  return requestJson<OkResponse>(API_ENDPOINTS.bookStateDelete, { query: { path } });
}

export function listFonts(): Promise<FontsListResponse> {
  return requestJson<FontsListResponse>(API_ENDPOINTS.fontsList);
}

export type FontTarget = 'reading' | 'ui';

export function setActiveFont(path: string, target: FontTarget = 'reading'): Promise<OkResponse> {
  return requestJson<OkResponse>(API_ENDPOINTS.fontsSetActive, { body: { path, target } });
}

export function installSystemFont(): Promise<OkResponse> {
  return requestJson<OkResponse>(API_ENDPOINTS.fontsInstallSystem);
}

export function getWeather(): Promise<WeatherStatusResponse> {
  return requestJson<WeatherStatusResponse>(API_ENDPOINTS.weatherGet);
}

export function putWeather(payload: WeatherPayload): Promise<OkResponse> {
  return requestJson<OkResponse>(API_ENDPOINTS.weatherPut, { body: payload });
}

export function syncWeather(): Promise<OkResponse> {
  return requestJson<OkResponse>(API_ENDPOINTS.weatherSync);
}

export function getMemo(): Promise<MemoSlip> {
  return requestJson<MemoSlip>(API_ENDPOINTS.memoGet);
}

export function putMemo(slip: MemoSlip): Promise<OkResponse> {
  return requestJson<OkResponse>(API_ENDPOINTS.memoPut, { body: slip });
}

export function putWallpaper(blob: Blob): Promise<OkResponse> {
  return uploadMultipart(API_ENDPOINTS.wallpaperPut, 'file', blob, 'wallpaper.raw');
}

export function deleteWallpaper(): Promise<OkResponse> {
  return requestJson<OkResponse>(API_ENDPOINTS.wallpaperDelete);
}

export function scanWifi(): Promise<WifiScanResponse> {
  return requestJson<WifiScanResponse>(API_ENDPOINTS.wifiScan);
}

export function listWifiNetworks(): Promise<WifiSavedNetworksResponse> {
  return requestJson<WifiSavedNetworksResponse>(API_ENDPOINTS.wifiNetworks);
}

export function setActiveWifi(ssid: string): Promise<OkResponse> {
  return requestJson<OkResponse>(API_ENDPOINTS.wifiSetActive, { body: { ssid } });
}

export function forgetWifi(ssid: string): Promise<OkResponse> {
  return requestJson<OkResponse>(API_ENDPOINTS.wifiForget, { query: { ssid } });
}

export function uploadOta(file: File, onProgress?: (pct: number) => void): Promise<OkResponse> {
  return uploadMultipart(API_ENDPOINTS.otaUpload, 'file', file, file.name, undefined, onProgress);
}

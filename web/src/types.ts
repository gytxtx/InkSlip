import type { LocaleCode } from './i18n_generated';

export type Lang = LocaleCode;
export type ThemeMode = 'system' | 'light' | 'dark';
export type TabId = 'overview' | 'library' | 'files' | 'settings';
export type DeviceActionName = 'full_refresh' | 'exit_transfer' | 'sleep' | 'reboot';

export interface ActiveBookSummary {
  name: string;
  path: string;
  sd: boolean;
  size: number;
  resumeOffset: number;
  progressPct: number;
  bookmarkCount: number;
}

export interface ForecastDayForm {
  label: string;
  cond: string;
  low: string;
  high: string;
  labelSlot?: number;
  condCode?: number;
}

export interface WeatherData {
  hasData: boolean;
  city: string;
  cond: string;
  condCode?: number;
  temp: string;
  min: string;
  max: string;
  humi: string;
  forecast: ForecastDayForm[];
}

export interface DeviceStatus {
  ip: string;
  ap: boolean;
  bat: number;
  sd: boolean;
  sdDiag: string;
  fsTotal: number;
  fsUsed: number;
  sdTotal: number;
  sdUsed: number;
  heap: number;
  maxBlock: number;
  uptimeSec: number;
  fullRefreshes: number;
  partialRefreshes: number;
  sessionMin: number;
  indoorTemp: string;
  indoorHumi: string;
  weather: string;
  font: string;
  builtinFontPx?: number;
  builtinFontGlyphs?: number;
  fontSize: number;
  portrait: number;
  fullClean: number;
  autoSleep: number;
  right2s: number;
  layout: number;
  statusBar: number;
  kinsoku: number;
  wordWrap: number;
  bootPage: number;
  rtcChip: number;
  rightKeyPin: number;
  batCalMv: number;
  lang: number;
  locale?: LocaleCode;
  timeValid: boolean;
  utcOffsetMinutes: number;
  rtcVerified: boolean;
  ssid: string;
  ntpServer: string;
  version?: string;
  chip?: string;
  board?: string;
  psramFree?: number;
  timeText?: string;
  dateText?: string;
  lunarText?: string;
  activeBook?: ActiveBookSummary | null;
  weatherData?: WeatherData;
}

export interface BookItem {
  name: string;
  path: string;
  size: number;
  sd: boolean;
  active?: boolean;
  deleted?: boolean;
  resumeOffset?: number;
  progressPct?: number;
  bookmarkCount?: number;
}

export interface BookmarkEntry {
  offset: number;
  pct: number;
}

export interface BookBookmarksResult {
  path: string;
  sd: boolean;
  size: number;
  resumeOffset: number;
  progressPct: number;
  bookmarks: BookmarkEntry[];
}

export interface FontItem {
  name: string;
  path: string;
  size: number;
  sd?: boolean;
  builtin?: boolean;
  pixelSize?: number;
  glyphCount?: number;
}

export interface FsEntry {
  name: string;
  path: string;
  dir: boolean;
  size: number;
  active: boolean;
  font: boolean;
  deleted: boolean;
}

export interface FsListResult {
  sd: boolean;
  dir: string;
  totalBytes: number;
  usedBytes: number;
  entries: FsEntry[];
}

export interface WifiNetwork {
  ssid: string;
  rssi: number;
  enc: boolean;
}

export interface WeatherForm {
  city: string;
  cond: string;
  condCode?: number;
  temp: string;
  min: string;
  max: string;
  humi: string;
  forecast: ForecastDayForm[];
}

export interface ConfigForm {
  locale: LocaleCode;
  lang: number;
  portrait: number;
  fontSize: number;
  fullClean: number;
  autoSleep: number;
  right2s: number;
  layout: number;
  statusBar: number;
  kinsoku: number;
  wordWrap: number;
  bootPage: number;
  utcOffsetMinutes: number;
  rtcChip: number;
  rightKeyPin: number;
  batCalMv: number;
  ssid: string;
  pass: string;
  ntpServer: string;
}

export interface TimeSyncResult {
  ok: boolean;
  rtc: boolean;
}

export interface ScreenSnapshot {
  width: number;
  height: number;
  portrait: boolean;
  bytes: Uint8Array;
}

export interface ConfirmOptions {
  title: string;
  message: string;
  confirmLabel?: string;
  cancelLabel?: string;
  danger?: boolean;
}

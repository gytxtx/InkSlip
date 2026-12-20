export type Lang = 'zh' | 'en';
export type ThemeMode = 'system' | 'light' | 'dark';
export type TabId = 'home' | 'files' | 'fonts' | 'settings';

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
  timeValid: boolean;
  utcOffsetMinutes: number;
  rtcVerified: boolean;
  ssid: string;
  ntpServer: string;
}

export interface BookItem {
  name: string;
  path: string;
  size: number;
  sd: boolean;
}

export interface FontItem {
  name: string;
  path: string;
  size: number;
  sd?: boolean;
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

export interface ForecastDayForm {
  label: string;
  cond: string;
  low: string;
  high: string;
}

export interface WeatherForm {
  city: string;
  cond: string;
  temp: string;
  min: string;
  max: string;
  humi: string;
  forecast: ForecastDayForm[];
}

export interface ConfigForm {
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

import { DEFAULT_LOCALE, SUPPORTED_LOCALES } from './i18n_generated';

function setting<T extends string | number | boolean>(
  initial: T,
  accepts: (value: unknown) => boolean,
) {
  return { initial, accepts };
}

function choice<const T extends string | number | boolean>(initial: T, values: readonly T[]) {
  return setting<T>(initial, (value) => values.some((candidate) => candidate === value));
}

function integer(initial: number, min: number, max: number, step = 1) {
  return setting(initial, (value) =>
    typeof value === 'number' && Number.isInteger(value) &&
    value >= min && value <= max && value % step === 0,
  );
}

function text(initial: string, disallowed: RegExp) {
  return setting(initial, (value) =>
    typeof value === 'string' && !disallowed.test(value) && new TextEncoder().encode(value).length <= 32,
  );
}

const wifiText = text('', /\0/);
export const fontSizes = [12, 14, 16, 18, 20, 24] as const;

const fields = {
  locale: choice(DEFAULT_LOCALE, SUPPORTED_LOCALES.map((locale) => locale.code)),
  readerOrientation: choice('landscape', ['landscape', 'portrait']),
  fontSizePx: choice(12, fontSizes),
  layoutPreset: choice('standard', ['standard', 'compact', 'comfort', 'large']),
  showStatusBar: choice(true, [true, false]),
  kinsoku: choice(true, [true, false]),
  keepAsciiWords: choice(true, [true, false]),
  invertDisplay: choice(false, [true, false]),
  fullCleanEveryPages: integer(10, 1, 50),
  autoSleepMinutes: integer(10, 0, 120),
  sleepMode: choice('card', ['card', 'freeze', 'note', 'wallpaper']),
  lowPowerIdle: choice(true, [true, false]),
  rightHoldAction: choice('sleep', ['sleep', 'web-transfer', 'full-refresh']),
  startupPage: choice('mode-select', ['mode-select', 'reader']),
  utcOffsetMinutes: integer(0, -720, 840, 15),
  rtcChip: choice('bl8025t', ['bl8025t', 'rx8025t']),
  rightKeyPin: choice('auto', ['auto', 'gpio3', 'gpio5']),
  batteryCalibrationMv: integer(0, -200, 200),
  wifiSsid: wifiText,
  ntpServer: text('', /[^!-~]/),
};

type Fields = typeof fields;
export type DeviceConfig = { [K in keyof Fields]: Fields[K]['initial'] };
export type ConfigForm = DeviceConfig & { wifiPassword: string };

export const configKeys = Object.keys(fields) as Array<keyof DeviceConfig>;
export const defaultDeviceConfig = Object.fromEntries(
  configKeys.map((key) => [key, fields[key].initial]),
) as DeviceConfig;

export const CONFIG_BACKUP_SCHEMA = 'inkslip-config-v2';

function isConfigKey(key: string): key is keyof DeviceConfig {
  return Object.prototype.hasOwnProperty.call(fields, key);
}

function isRecord(value: unknown): value is Record<string, unknown> {
  return value !== null && typeof value === 'object' && !Array.isArray(value);
}

export function parseConfigBackup(backup: unknown): Partial<DeviceConfig> | null {
  if (!isRecord(backup) || backup.schema !== CONFIG_BACKUP_SCHEMA || !isRecord(backup.config)) return null;
  const entries = Object.entries(backup.config);
  if (!entries.length || !entries.every(([key, value]) => isConfigKey(key) && fields[key].accepts(value))) {
    return null;
  }
  return Object.fromEntries(entries) as Partial<DeviceConfig>;
}

export function encodeConfigForm(config: Partial<ConfigForm>): URLSearchParams {
  const params = new URLSearchParams();
  for (const key of configKeys) {
    const value = config[key];
    if (value !== undefined) params.set(key, String(value));
  }
  if (config.wifiPassword) params.set('wifiPassword', config.wifiPassword);
  return params;
}

// Mirror firmware validation for the Vite device mock.
export function parseConfigParams(params: URLSearchParams): Partial<DeviceConfig> | null {
  const seen = new Set<string>();
  const entries: Array<[string, unknown]> = [];
  for (const [key, raw] of params) {
    if (seen.has(key)) return null;
    seen.add(key);
    if (key === 'wifiPassword') {
      if (!wifiText.accepts(raw)) return null;
      continue;
    }
    if (!isConfigKey(key)) return null;
    const field = fields[key];
    let value: unknown = raw;
    if (typeof field.initial === 'number' && /^-?[0-9]{1,10}(?![\s\S])/.test(raw)) value = Number(raw);
    if (typeof field.initial === 'boolean' && (raw === 'true' || raw === 'false')) value = raw === 'true';
    if (!field.accepts(value)) return null;
    entries.push([key, value]);
  }
  return seen.size ? Object.fromEntries(entries) as Partial<DeviceConfig> : null;
}

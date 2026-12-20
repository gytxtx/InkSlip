import {
  DEFAULT_LOCALE,
  I18N,
  SUPPORTED_LOCALES,
  WEATHER_COND_KEYS,
  WEATHER_DAY_KEYS,
  type LocaleCode,
  type LocaleInfo,
} from './i18n_generated';

export * from './i18n_generated';

const LOCALE_CACHE_KEY = 'inkslip_locale';

export function resolveLocale(raw?: string | number | null): LocaleCode {
  if (typeof raw === 'number' && Number.isFinite(raw)) {
    const byId = SUPPORTED_LOCALES.find((l) => l.legacyId === raw);
    if (byId) return byId.code;
  }
  if (typeof raw === 'string') {
    const clean = raw.trim().replace(/_/g, '-').toLowerCase();
    if (clean) {
      const exact = SUPPORTED_LOCALES.find((l) => l.code.toLowerCase() === clean);
      if (exact) return exact.code;
      const primary = clean.split('-')[0];
      const byPrimary = SUPPORTED_LOCALES.find((l) => l.code.split('-')[0].toLowerCase() === primary);
      if (byPrimary) return byPrimary.code;
    }
  }
  return DEFAULT_LOCALE;
}

export function getLocaleInfo(locale: LocaleCode): LocaleInfo {
  return SUPPORTED_LOCALES.find((l) => l.code === locale) || SUPPORTED_LOCALES[0];
}

export function nextLocale(locale: LocaleCode): LocaleCode {
  const idx = SUPPORTED_LOCALES.findIndex((l) => l.code === locale);
  if (idx < 0) return DEFAULT_LOCALE;
  return SUPPORTED_LOCALES[(idx + 1) % SUPPORTED_LOCALES.length].code;
}

export function cacheLocale(locale: LocaleCode): void {
  try {
    localStorage.setItem(LOCALE_CACHE_KEY, locale);
  } catch {
    // ignore storage errors in private mode
  }
}

export function detectInitialLocale(): LocaleCode {
  try {
    const saved = localStorage.getItem(LOCALE_CACHE_KEY);
    if (saved) return resolveLocale(saved);
  } catch {
    // ignore storage errors in private mode
  }
  if (typeof navigator !== 'undefined') {
    const candidates = Array.isArray(navigator.languages) && navigator.languages.length > 0
      ? navigator.languages
      : navigator.language
        ? [navigator.language]
        : [];
    for (const cand of candidates) {
      const clean = cand.trim().replace(/_/g, '-').toLowerCase();
      const exact = SUPPORTED_LOCALES.find((l) => l.code.toLowerCase() === clean);
      if (exact) return exact.code;
      const primary = clean.split('-')[0];
      const byPrimary = SUPPORTED_LOCALES.find((l) => l.code.split('-')[0].toLowerCase() === primary);
      if (byPrimary) return byPrimary.code;
    }
  }
  return DEFAULT_LOCALE;
}

export function weatherCondText(locale: LocaleCode, code?: number, fallback = ''): string {
  if (typeof code === 'number' && code >= 1 && code <= WEATHER_COND_KEYS.length) {
    return I18N[locale].weather.cond[WEATHER_COND_KEYS[code - 1]];
  }
  return fallback;
}

export function weatherDaySlotText(locale: LocaleCode, slot?: number, fallback = ''): string {
  if (typeof slot === 'number' && slot >= 1 && slot <= WEATHER_DAY_KEYS.length) {
    return I18N[locale].weather.day[WEATHER_DAY_KEYS[slot - 1]];
  }
  return fallback;
}

export function formatBytes(bytes: number): string {
  if (!Number.isFinite(bytes) || bytes <= 0) return '0 B';
  if (bytes >= 1024 * 1024 * 1024) return `${(bytes / (1024 * 1024 * 1024)).toFixed(2)} GB`;
  if (bytes >= 1024 * 1024) return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
  if (bytes >= 1024) return `${Math.max(1, Math.round(bytes / 1024))} KB`;
  return `${bytes} B`;
}

export function formatUptime(sec: number, locale: LocaleCode = DEFAULT_LOCALE): string {
  const h = Math.floor(sec / 3600);
  const m = Math.floor((sec % 3600) / 60);
  const t = I18N[locale];
  if (h > 0) return t.uptimeHm(h, m);
  return t.uptimeM(m);
}

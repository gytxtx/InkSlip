import { I18N, SUPPORTED_LOCALES, type LocaleCode, type Messages } from './generated/i18n';

const STORAGE_KEY = 'inkslip.locale';

export function detectInitialLocale(): LocaleCode {
  try {
    const saved = window.localStorage.getItem(STORAGE_KEY);
    if (saved === 'zh-CN' || saved === 'en') return saved;
  } catch {
    // Ignore storage access errors in restricted webviews.
  }
  const nav = typeof navigator !== 'undefined' ? navigator.language : 'zh-CN';
  return nav.toLowerCase().startsWith('zh') ? 'zh-CN' : 'en';
}

export function saveLocale(code: LocaleCode): void {
  try {
    window.localStorage.setItem(STORAGE_KEY, code);
  } catch {
    // Ignore storage access errors.
  }
}

export function getMessages(code: LocaleCode): Messages {
  return I18N[code];
}

export { SUPPORTED_LOCALES, type LocaleCode, type Messages };

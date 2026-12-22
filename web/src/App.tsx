import { useCallback, useEffect, useState } from 'preact/hooks';
import { clearAuthToken, onUnauthorized } from './api';
import { Console } from './app/Console';
import { PinGate } from './components/PinGate';
import {
  detectInitialLocale,
  getExtraMessages,
  getMessages,
  saveLocale,
  type LocaleCode,
} from './i18n';
import type { ThemeMode } from './types';
import { applyTheme, detectInitialTheme, saveTheme } from './utils/theme';

export function App() {
  const [locale, setLocale] = useState<LocaleCode>(detectInitialLocale);
  const [theme, setTheme] = useState<ThemeMode>(detectInitialTheme);
  const [authed, setAuthed] = useState(false);

  const t = getMessages(locale);
  const extra = getExtraMessages(locale);

  useEffect(() => {
    document.documentElement.lang = locale;
  }, [locale]);

  useEffect(() => {
    applyTheme(theme);
  }, [theme]);

  const toggleLocale = useCallback(() => {
    setLocale((prev) => {
      const next: LocaleCode = prev === 'zh-CN' ? 'en' : 'zh-CN';
      saveLocale(next);
      return next;
    });
  }, []);

  const toggleTheme = useCallback(() => {
    setTheme((prev) => {
      const next: ThemeMode = prev === 'dark' ? 'light' : 'dark';
      saveTheme(next);
      return next;
    });
  }, []);

  const handleAuthenticated = useCallback(() => setAuthed(true), []);

  const handleLock = useCallback(() => {
    clearAuthToken();
    setAuthed(false);
  }, []);

  useEffect(() => {
    onUnauthorized(() => setAuthed(false));
    return () => onUnauthorized(null);
  }, []);

  if (!authed) {
    return (
      <PinGate
        t={t}
        extra={extra}
        locale={locale}
        theme={theme}
        onToggleLocale={toggleLocale}
        onToggleTheme={toggleTheme}
        onAuthenticated={handleAuthenticated}
      />
    );
  }

  return (
    <Console
      t={t}
      extra={extra}
      locale={locale}
      theme={theme}
      onToggleLocale={toggleLocale}
      onToggleTheme={toggleTheme}
      onLock={handleLock}
    />
  );
}

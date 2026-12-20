import { useCallback, useEffect, useRef, useState } from 'preact/hooks';
import {
  AuthRequiredError,
  authenticatePin,
  clearAuthToken,
  fetchFonts,
  fetchStatus,
  resetConfig,
  saveConfig,
  saveLanguage,
  selectFont,
  setUnauthorizedHandler,
  syncTime,
  syncWeather,
  uploadBookFile,
} from './api';
import { FileManagerTab } from './components/FileManagerTab';
import { FontsTab } from './components/FontsTab';
import { HomeTab } from './components/HomeTab';
import {
  IconBookOpen,
  IconFolder,
  IconHome,
  IconLock,
  IconMoon,
  IconSettings,
  IconSun,
  IconType,
} from './components/Icons';
import { SettingsTab } from './components/SettingsTab';
import { I18N } from './i18n';
import type {
  ConfigForm,
  DeviceStatus,
  FontItem,
  Lang,
  TabId,
  ThemeMode,
  WeatherForm,
} from './types';

const THEME_KEY = 'eink_web_theme';

function loadSavedTheme(): ThemeMode {
  try {
    const raw = localStorage.getItem(THEME_KEY);
    if (raw === 'light' || raw === 'dark' || raw === 'system') return raw;
  } catch {
    // ignore storage errors in private mode
  }
  return 'system';
}

export function App() {
  const [tab, setTab] = useState<TabId>('home');
  const [lang, setLang] = useState<Lang>('zh');
  const [theme, setTheme] = useState<ThemeMode>(loadSavedTheme);
  const [status, setStatus] = useState<DeviceStatus | null>(null);
  const [fonts, setFonts] = useState<FontItem[]>([]);
  const [loading, setLoading] = useState(false);
  const [authState, setAuthState] = useState<'checking' | 'locked' | 'authenticated'>('checking');
  const [pinInput, setPinInput] = useState('');
  const [pinBusy, setPinBusy] = useState(false);
  const [pinError, setPinError] = useState<string | null>(null);
  const [toastMsg, setToastMsg] = useState<string | null>(null);
  const toastTimer = useRef<number | null>(null);
  const langRef = useRef<Lang>(lang);
  langRef.current = lang;

  const t = I18N[lang];

  const showToast = useCallback((msg: string) => {
    setToastMsg(msg);
    if (toastTimer.current !== null) window.clearTimeout(toastTimer.current);
    toastTimer.current = window.setTimeout(() => {
      setToastMsg(null);
      toastTimer.current = null;
    }, 2800);
  }, []);

  useEffect(() => {
    document.documentElement.lang = lang === 'en' ? 'en' : 'zh-CN';
    document.title = I18N[lang].appTitle;
  }, [lang]);

  useEffect(() => {
    if (theme === 'system') {
      document.documentElement.removeAttribute('data-theme');
    } else {
      document.documentElement.setAttribute('data-theme', theme);
    }
    try {
      localStorage.setItem(THEME_KEY, theme);
    } catch {
      // ignore storage errors
    }
  }, [theme]);

  const handleSyncTime = useCallback(
    async (silent = false) => {
      const result = await syncTime();
      const curT = I18N[langRef.current];
      if (!result) {
        if (!silent) showToast(curT.timeFail);
        return;
      }
      if (!silent || !result.rtc) {
        showToast(result.rtc ? curT.timeSynced : curT.softOnly);
      }
    },
    [showToast],
  );

  // Sequential requests keep ESP8266WebServer (single-connection synchronous) responsive.
  const loadAll = useCallback(async () => {
    setLoading(true);
    try {
      const s = await fetchStatus();
      setAuthState('authenticated');
      setStatus(s);
      const nextLang: Lang = s.lang === 1 ? 'en' : 'zh';
      setLang(nextLang);
      langRef.current = nextLang;

      const f = await fetchFonts();
      setFonts(f);

      if (!s.timeValid) {
        void handleSyncTime(true);
      }
    } catch (err) {
      if (err instanceof AuthRequiredError) {
        setAuthState('locked');
        setStatus(null);
      } else {
        showToast(I18N[langRef.current].errConn);
      }
    } finally {
      setLoading(false);
    }
  }, [handleSyncTime, showToast]);

  useEffect(() => {
    setUnauthorizedHandler(() => {
      setAuthState('locked');
      setStatus(null);
    });
    return () => setUnauthorizedHandler(null);
  }, []);

  useEffect(() => {
    void loadAll();
  }, [loadAll]);

  async function handlePinSubmit(e: Event) {
    e.preventDefault();
    if (pinBusy) return;
    const digits = pinInput.replace(/\D+/g, '');
    if (digits.length !== 6) {
      setPinError(t.pinInvalid);
      return;
    }
    setPinBusy(true);
    setPinError(null);
    try {
      const res = await authenticatePin(digits);
      if (res.ok) {
        setPinInput('');
        setPinError(null);
        await loadAll();
      } else if (res.status === 0) {
        setPinError(t.errConn);
      } else if (res.retryAfter > 0) {
        setPinError(t.pinLocked(res.retryAfter));
      } else {
        setPinError(t.pinWrong);
      }
    } finally {
      setPinBusy(false);
    }
  }

  function handleLockSession() {
    clearAuthToken();
    setStatus(null);
    setFonts([]);
    setPinInput('');
    setPinError(null);
    setAuthState('locked');
  }

  async function handleLanguageChange(val: 0 | 1) {
    if (authState !== 'authenticated') {
      const next: Lang = val === 1 ? 'en' : 'zh';
      setLang(next);
      langRef.current = next;
      return;
    }
    const ok = await saveLanguage(val);
    if (ok) {
      const next: Lang = val === 1 ? 'en' : 'zh';
      setLang(next);
      langRef.current = next;
      setStatus((prev) => (prev ? { ...prev, lang: val } : prev));
      showToast(I18N[next].saved);
    } else {
      showToast(t.saveFail);
    }
  }

  function cycleTheme() {
    setTheme((prev) => (prev === 'system' ? 'dark' : prev === 'dark' ? 'light' : 'system'));
  }

  async function handleUploadFiles(
    files: File[],
    onProgress: (cur: number, total: number, pct: number) => void,
  ): Promise<boolean> {
    if (!files.length) {
      showToast(t.pickFile);
      return false;
    }
    let allOk = true;
    for (let i = 0; i < files.length; i++) {
      onProgress(i + 1, files.length, 0);
      const res = await uploadBookFile(files[i], (pct) => onProgress(i + 1, files.length, pct));
      if (!res.ok) {
        allOk = false;
        showToast(res.status === 409 ? t.conflict : t.uploadFail);
        break;
      }
    }
    if (allOk) showToast(t.uploadOk);
    await loadAll();
    return allOk;
  }

  async function handleSelectFont(path: string) {
    const ok = await selectFont(path);
    showToast(ok ? t.fontSwitched : t.fontFail);
    await loadAll();
  }

  async function handleSyncWeather(form: WeatherForm): Promise<boolean> {
    const ok = await syncWeather(form);
    showToast(ok ? t.wxOk : t.wxFail);
    if (ok) await loadAll();
    return ok;
  }

  async function handleSaveConfig(cfg: ConfigForm): Promise<boolean> {
    const ok = await saveConfig(cfg);
    showToast(ok ? t.saved : t.saveFail);
    if (ok) await loadAll();
    return ok;
  }

  async function handleResetConfig() {
    if (!window.confirm(t.cfmReset)) return;
    const ok = await resetConfig();
    showToast(ok ? t.resetOk : t.resetFail);
    await loadAll();
  }

  return (
    <>
      <div class="notice">{t.httpNotice}</div>
      {toastMsg && (
        <div class="toast" role="status" aria-live="polite">
          {toastMsg}
        </div>
      )}

      <header class="app-header">
        <div class="header-inner">
          <div class="brand">
            <IconBookOpen size={20} />
            <h1 class="truncate">{t.appTitle}</h1>
          </div>
          <div class="hdr-actions">
            {authState === 'authenticated' && (
              <button
                type="button"
                class="btn-icon btn-outline"
                title={t.lockSession}
                aria-label={t.lockSession}
                onClick={handleLockSession}
              >
                <IconLock size={15} />
              </button>
            )}
            <button
              type="button"
              class="btn-icon btn-outline"
              title={t.lblTheme}
              aria-label={t.lblTheme}
              onClick={cycleTheme}
            >
              {theme === 'dark' ? <IconMoon size={15} /> : <IconSun size={15} />}
            </button>
            <button
              type="button"
              class="btn-sm btn-outline"
              onClick={() => handleLanguageChange(lang === 'zh' ? 1 : 0)}
            >
              {lang === 'en' ? '中文' : 'EN'}
            </button>
          </div>
        </div>
      </header>

      <main>
        {authState === 'locked' ? (
          <section class="card hero-card pin-card">
            <div class="pin-head">
              <IconLock size={20} />
              <h2>{t.pinTitle}</h2>
            </div>
            <p class="muted pin-desc">{t.pinDesc}</p>
            <form class="stack-sm" onSubmit={handlePinSubmit}>
              <input
                type="text"
                inputMode="numeric"
                autoComplete="one-time-code"
                maxLength={7}
                class="pin-input mono"
                placeholder={t.pinPlaceholder}
                value={pinInput}
                onInput={(e) => {
                  const digits = (e.currentTarget as HTMLInputElement).value
                    .replace(/\D+/g, '')
                    .slice(0, 6);
                  const formatted = digits.length > 3 ? `${digits.slice(0, 3)} ${digits.slice(3)}` : digits;
                  setPinInput(formatted);
                  if (pinError) setPinError(null);
                }}
                autoFocus
              />
              {pinError && (
                <div class="pin-error" role="alert">
                  {pinError}
                </div>
              )}
              <button
                type="submit"
                class="btn-primary"
                disabled={pinBusy || pinInput.replace(/\D+/g, '').length !== 6}
              >
                {pinBusy ? t.pinVerifying : t.pinSubmit}
              </button>
            </form>
          </section>
        ) : (
          <>
            {tab === 'home' && (
              <HomeTab
                t={t}
                lang={lang}
                status={status}
                loading={loading}
                onRefresh={() => void loadAll()}
                onSyncTime={() => void handleSyncTime(false)}
                onUploadFiles={handleUploadFiles}
                onSyncWeather={handleSyncWeather}
                onNotify={showToast}
              />
            )}
            {tab === 'files' && (
              <FileManagerTab
                t={t}
                sdAvailable={Boolean(status?.sd)}
                activeFont={status?.font || ''}
                onSelectFont={handleSelectFont}
                onNotify={showToast}
                onChanged={loadAll}
              />
            )}
            {tab === 'fonts' && (
              <FontsTab
                t={t}
                fonts={fonts}
                activeFont={status?.font || ''}
                onSelect={handleSelectFont}
                onNotify={showToast}
                onChanged={loadAll}
              />
            )}
            {tab === 'settings' && (
              <SettingsTab
                t={t}
                status={status}
                theme={theme}
                onThemeChange={setTheme}
                onLanguageChange={handleLanguageChange}
                onSave={handleSaveConfig}
                onReset={handleResetConfig}
                onNotify={showToast}
              />
            )}
          </>
        )}
      </main>

      {authState !== 'locked' && (
        <nav class="bottom-nav" aria-label="Primary">
          <div class="bottom-nav-inner">
            <button
              type="button"
              class={`nav-btn${tab === 'home' ? ' active' : ''}`}
              onClick={() => setTab('home')}
            >
              <IconHome size={18} />
              <span>{t.navHome}</span>
            </button>
            <button
              type="button"
              class={`nav-btn${tab === 'files' ? ' active' : ''}`}
              onClick={() => setTab('files')}
            >
              <IconFolder size={18} />
              <span>{t.navFiles}</span>
            </button>
            <button
              type="button"
              class={`nav-btn${tab === 'fonts' ? ' active' : ''}`}
              onClick={() => setTab('fonts')}
            >
              <IconType size={18} />
              <span>{t.navFonts}</span>
            </button>
            <button
              type="button"
              class={`nav-btn${tab === 'settings' ? ' active' : ''}`}
              onClick={() => setTab('settings')}
            >
              <IconSettings size={18} />
              <span>{t.navSettings}</span>
            </button>
          </div>
        </nav>
      )}
    </>
  );
}

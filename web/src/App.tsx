import type { JSX } from 'preact';
import { useCallback, useEffect, useRef, useState } from 'preact/hooks';
import {
  AuthRequiredError,
  authenticatePin,
  clearAuthToken,
  fetchFonts,
  fetchScreenSnapshot,
  fetchStatus,
  resetConfig,
  saveConfig,
  saveLanguage,
  selectFont,
  setUnauthorizedHandler,
  syncTime,
  syncWeather,
  triggerDeviceAction,
} from './api';
import { FileManagerTab } from './components/FileManagerTab';
import {
  IconBookOpen,
  IconFolder,
  IconGrid,
  IconLock,
  IconMoon,
  IconRefresh,
  IconSliders,
  IconSun,
} from './components/Icons';
import { LibraryTab } from './components/LibraryTab';
import { OverviewTab } from './components/OverviewTab';
import { SettingsTab } from './components/SettingsTab';
import { ConfirmDialog, PinInput6 } from './components/UiPrimitives';
import {
  I18N,
  cacheLocale,
  detectInitialLocale,
  getLocaleInfo,
  nextLocale,
  resolveLocale,
} from './i18n';
import type {
  BookItem,
  ConfigForm,
  ConfirmOptions,
  DeviceActionName,
  DeviceStatus,
  FontItem,
  Lang,
  ScreenSnapshot,
  TabId,
  ThemeMode,
  WeatherForm,
} from './types';

const THEME_KEY = 'eink_web_theme';

type AuthState = 'checking' | 'locked' | 'authenticated' | 'error';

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
  const [tab, setTab] = useState<TabId>('overview');
  const [lang, setLang] = useState<Lang>(detectInitialLocale);
  const [theme, setTheme] = useState<ThemeMode>(loadSavedTheme);
  const [status, setStatus] = useState<DeviceStatus | null>(null);
  const [books, setBooks] = useState<BookItem[]>([]);
  const [booksLoaded, setBooksLoaded] = useState(false);
  const [fonts, setFonts] = useState<FontItem[]>([]);
  const [fontsLoaded, setFontsLoaded] = useState(false);
  const [screen, setScreen] = useState<ScreenSnapshot | null>(null);
  const [loading, setLoading] = useState(false);
  const [screenLoading, setScreenLoading] = useState(false);
  const [authState, setAuthState] = useState<AuthState>('checking');
  const [pinInput, setPinInput] = useState('');
  const [pinBusy, setPinBusy] = useState(false);
  const [pinError, setPinError] = useState<string | null>(null);
  const [lockCountdown, setLockCountdown] = useState(0);
  const [toastMsg, setToastMsg] = useState<string | null>(null);
  const [confirmState, setConfirmState] = useState<{
    options: ConfirmOptions;
    resolve: (ok: boolean) => void;
  } | null>(null);

  const toastTimer = useRef<number | null>(null);
  const fontsLoadingRef = useRef(false);
  const langRef = useRef<Lang>(lang);
  langRef.current = lang;
  const authStateRef = useRef<AuthState>(authState);
  authStateRef.current = authState;

  const t = I18N[lang];

  const resetSessionData = useCallback(() => {
    setStatus(null);
    setBooks([]);
    setBooksLoaded(false);
    setFonts([]);
    setFontsLoaded(false);
    setScreen(null);
  }, []);

  const showToast = useCallback((msg: string) => {
    setToastMsg(msg);
    if (toastTimer.current !== null) window.clearTimeout(toastTimer.current);
    toastTimer.current = window.setTimeout(() => {
      setToastMsg(null);
      toastTimer.current = null;
    }, 3000);
  }, []);

  const askConfirm = useCallback((options: ConfirmOptions): Promise<boolean> => {
    return new Promise((resolve) => {
      setConfirmState({ options, resolve });
    });
  }, []);

  const resolveConfirm = useCallback((ok: boolean) => {
    setConfirmState((prev) => {
      prev?.resolve(ok);
      return null;
    });
  }, []);

  useEffect(() => {
    document.documentElement.lang = lang;
    document.title = I18N[lang].appTitle;
  }, [lang]);

  useEffect(() => {
    if (lockCountdown <= 0) return;
    const id = window.setTimeout(() => {
      setLockCountdown((prev) => (prev > 1 ? prev - 1 : 0));
    }, 1000);
    return () => window.clearTimeout(id);
  }, [lockCountdown]);

  useEffect(() => {
    const mq = typeof window !== 'undefined' && window.matchMedia
      ? window.matchMedia('(prefers-color-scheme: dark)')
      : null;
    const apply = () => {
      const resolved = theme === 'system' ? (mq?.matches ? 'dark' : 'light') : theme;
      document.documentElement.setAttribute('data-theme', resolved);
    };
    apply();
    try {
      localStorage.setItem(THEME_KEY, theme);
    } catch {
      // ignore storage errors
    }
    if (theme === 'system' && mq) {
      mq.addEventListener('change', apply);
      return () => mq.removeEventListener('change', apply);
    }
  }, [theme]);

  const handleSyncTime = useCallback(
    async (silent = false) => {
      const result = await syncTime();
      if (authStateRef.current !== 'authenticated') return;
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

  const loadScreen = useCallback(async () => {
    setScreenLoading(true);
    try {
      const snap = await fetchScreenSnapshot();
      if (snap) setScreen(snap);
    } catch (err) {
      if (err instanceof AuthRequiredError) {
        setAuthState('locked');
        resetSessionData();
      }
    } finally {
      setScreenLoading(false);
    }
  }, [resetSessionData]);

  const loadFonts = useCallback(async () => {
    if (fontsLoadingRef.current) return;
    fontsLoadingRef.current = true;
    try {
      const list = await fetchFonts();
      setFonts(list);
      setFontsLoaded(true);
    } catch {
      // ignore background font fetch errors
    } finally {
      fontsLoadingRef.current = false;
    }
  }, []);

  const ensureFontsLoaded = useCallback(async () => {
    if (!fontsLoaded) await loadFonts();
  }, [fontsLoaded, loadFonts]);

  const loadStatus = useCallback(
    async (withFonts = false, invalidateBooks = false): Promise<boolean> => {
      if (invalidateBooks) setBooksLoaded(false);
      setLoading(true);
      try {
        const s = await fetchStatus();
        setAuthState('authenticated');
        setStatus(s);
        const nextLang = s.config.locale;
        setLang(nextLang);
        langRef.current = nextLang;
        cacheLocale(nextLang);

        setLoading(false);
        if (withFonts) void loadFonts();
        if (!s.timeValid) void handleSyncTime(true);
        return true;
      } catch (err) {
        if (err instanceof AuthRequiredError) {
          setAuthState('locked');
          resetSessionData();
        } else if (authStateRef.current === 'checking' || authStateRef.current === 'error') {
          setAuthState('error');
        } else if (authStateRef.current === 'authenticated') {
          showToast(I18N[langRef.current].errConn);
        }
        return false;
      } finally {
        setLoading(false);
      }
    },
    [handleSyncTime, loadFonts, resetSessionData, showToast],
  );

  const handleBooksLoaded = useCallback((list: BookItem[]) => {
    setBooks(list);
    setBooksLoaded(true);
  }, []);

  useEffect(() => {
    setUnauthorizedHandler(() => {
      setAuthState('locked');
      resetSessionData();
    });
    return () => setUnauthorizedHandler(null);
  }, [resetSessionData]);

  useEffect(() => {
    void loadStatus(false);
  }, [loadStatus]);

  async function handlePinSubmit(e: Event) {
    e.preventDefault();
    if (pinBusy || lockCountdown > 0) return;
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
        setLockCountdown(0);
        setPinError(null);
        const ok = await loadStatus(false);
        if (ok) {
          setPinInput('');
        } else if (authStateRef.current !== 'authenticated') {
          setPinError(t.errConn);
        }
      } else if (res.status === 0) {
        setPinError(t.errConn);
      } else if (res.retryAfter > 0) {
        setLockCountdown(res.retryAfter);
        setPinError(null);
      } else {
        setPinError(t.pinWrong);
      }
    } finally {
      setPinBusy(false);
    }
  }

  function handleLockSession() {
    clearAuthToken();
    resetSessionData();
    setPinInput('');
    setPinError(null);
    setLockCountdown(0);
    setAuthState('locked');
  }

  async function handleLanguageChange(next: Lang) {
    const resolved = resolveLocale(next);
    cacheLocale(resolved);
    if (authState !== 'authenticated') {
      setLang(resolved);
      langRef.current = resolved;
      return;
    }
    const ok = await saveLanguage(resolved);
    if (authStateRef.current !== 'authenticated') return;
    if (ok) {
      setLang(resolved);
      langRef.current = resolved;
      setStatus((prev) => (prev ? { ...prev, config: { ...prev.config, locale: resolved } } : prev));
      showToast(I18N[resolved].saved);
      window.setTimeout(() => void loadStatus(false), 350);
    } else {
      showToast(t.saveFail);
    }
  }

  function cycleTheme() {
    setTheme((prev) => (prev === 'system' ? 'dark' : prev === 'dark' ? 'light' : 'system'));
  }

  async function handleDeviceAction(action: DeviceActionName) {
    const ok = await triggerDeviceAction(action);
    if (authStateRef.current !== 'authenticated') return;
    if (!ok) {
      showToast(t.actFail);
      return;
    }
    if (action === 'full_refresh') {
      showToast(t.actSent);
      window.setTimeout(() => void loadScreen(), 900);
    } else {
      showToast(t.actDisconnectNote);
    }
  }

  async function handleSelectFont(path: string) {
    const ok = await selectFont(path);
    if (authStateRef.current !== 'authenticated') return;
    showToast(ok ? t.fontSwitched : t.fontFail);
    await loadStatus(fontsLoaded);
  }

  async function handleSyncWeather(form: WeatherForm): Promise<boolean> {
    const ok = await syncWeather(form);
    if (authStateRef.current !== 'authenticated') return false;
    showToast(ok ? t.wxOk : t.wxFail);
    if (ok) await loadStatus(false);
    return ok;
  }

  async function handleSaveConfig(cfg: ConfigForm): Promise<boolean> {
    const ok = await saveConfig(cfg);
    if (authStateRef.current !== 'authenticated') return false;
    showToast(ok ? t.saved : t.saveFail);
    if (ok) await loadStatus(false);
    return ok;
  }

  async function handleResetConfig() {
    const confirmed = await askConfirm({
      title: t.resetCfmTitle,
      message: t.cfmReset,
      confirmLabel: t.fmConfirm,
      danger: true,
    });
    if (!confirmed) return;
    const ok = await resetConfig();
    if (authStateRef.current !== 'authenticated') return;
    showToast(ok ? t.resetOk : t.resetFail);
    await loadStatus(fontsLoaded);
  }

  const navItems: Array<{ id: TabId; label: string; icon: (sz: number) => JSX.Element }> = [
    { id: 'overview', label: t.navOverview, icon: (sz) => <IconGrid size={sz} /> },
    { id: 'library', label: t.navLibrary, icon: (sz) => <IconBookOpen size={sz} /> },
    { id: 'files', label: t.navFiles, icon: (sz) => <IconFolder size={sz} /> },
    { id: 'settings', label: t.navSettings, icon: (sz) => <IconSliders size={sz} /> },
  ];

  const isAuthenticated = authState === 'authenticated';
  const nextLangCode = nextLocale(lang);
  const nextLangLabel = getLocaleInfo(nextLangCode).shortLabel;
  const activePinError = lockCountdown > 0 ? t.pinLocked(lockCountdown) : pinError;

  return (
    <>
      {toastMsg && (
        <div class="toast" role="status" aria-live="polite">
          {toastMsg}
        </div>
      )}

      <ConfirmDialog
        options={confirmState?.options ?? null}
        defaultCancel={t.fmCancel}
        defaultConfirm={t.fmConfirm}
        onResolve={resolveConfirm}
      />

      <div class={`app-shell${isAuthenticated ? ' with-sidebar' : ''}`}>
        {/* Desktop Left Sidebar */}
        {isAuthenticated && (
          <aside class="sidebar" aria-label={t.ariaSidebar}>
            <div class="sidebar-top">
              <div class="brand">
                <div class="brand-mark mono">IS</div>
                <div class="brand-text">
                  <div class="brand-title">
                    <span>{t.appTitle}</span>
                  </div>
                  <div class="brand-sub mono">{t.appSubtitle}</div>
                </div>
              </div>

              <nav class="sidebar-nav" aria-label={t.ariaPrimaryNav}>
                {navItems.map((item) => (
                  <button
                    key={item.id}
                    type="button"
                    class={`side-nav-btn${tab === item.id ? ' active' : ''}`}
                    onClick={() => setTab(item.id)}
                  >
                    {item.icon(15)}
                    <span>{item.label}</span>
                  </button>
                ))}
              </nav>
            </div>

            <div class="sidebar-foot">
              <div class="side-status mono">
                <div class="side-status-row">
                  <span class="muted">{status?.ap ? t.modeAp : t.modeLan}</span>
                  <b>{status?.ip || '--'}</b>
                </div>
                <div class="side-status-row">
                  <span class="muted">{t.battery}</span>
                  <b>{status ? `${status.bat}%` : '--'}</b>
                </div>
              </div>

              <div class="side-utils">
                <button
                  type="button"
                  class="btn-icon btn-outline"
                  title={t.lockSession}
                  aria-label={t.lockSession}
                  onClick={handleLockSession}
                >
                  <IconLock size={14} />
                </button>
                <button
                  type="button"
                  class="btn-icon btn-outline"
                  title={t.lblTheme}
                  aria-label={t.lblTheme}
                  onClick={cycleTheme}
                >
                  {theme === 'dark' ? <IconMoon size={14} /> : <IconSun size={14} />}
                </button>
                <button
                  type="button"
                  class="btn-sm btn-outline"
                  style="flex:1;"
                  onClick={() => void handleLanguageChange(nextLangCode)}
                >
                  {nextLangLabel}
                </button>
              </div>
              <div class="small muted" style="font-size:11px;line-height:1.3;">
                {t.httpNotice}
              </div>
            </div>
          </aside>
        )}

        {/* Mobile Header (and Locked/Checking Header) */}
        <div style="flex:1;min-width:0;display:flex;flex-direction:column;">
          <div class="notice-bar mono">{t.httpNotice}</div>
          <header class="mobile-header">
            <div class="mobile-header-inner">
              <div class="brand">
                <div class="brand-mark mono">IS</div>
                <div class="brand-text">
                  <h1 class="brand-title truncate">{t.appTitle}</h1>
                </div>
              </div>
              <div class="hdr-actions">
                {isAuthenticated && (
                  <button
                    type="button"
                    class="btn-icon btn-outline"
                    title={t.lockSession}
                    aria-label={t.lockSession}
                    onClick={handleLockSession}
                  >
                    <IconLock size={14} />
                  </button>
                )}
                <button
                  type="button"
                  class="btn-icon btn-outline"
                  title={t.lblTheme}
                  aria-label={t.lblTheme}
                  onClick={cycleTheme}
                >
                  {theme === 'dark' ? <IconMoon size={14} /> : <IconSun size={14} />}
                </button>
                <button
                  type="button"
                  class="btn-sm btn-outline"
                  onClick={() => void handleLanguageChange(nextLangCode)}
                >
                  {nextLangLabel}
                </button>
              </div>
            </div>
          </header>

          <main class="workspace">
            {authState === 'checking' ? (
              <section class="card pin-stage">
                <div class="card-head">
                  <div class="card-title">
                    <IconLock size={16} />
                    <h2>{t.appTitle}</h2>
                  </div>
                  <span class="pill mono">...</span>
                </div>
                <div class="empty-state muted">...</div>
              </section>
            ) : authState === 'error' ? (
              <section class="card pin-stage">
                <div class="card-head">
                  <div class="card-title">
                    <IconLock size={16} />
                    <h2>{t.appTitle}</h2>
                  </div>
                </div>
                <p class="desc">{t.errConn}</p>
                <button
                  type="button"
                  class="btn-primary full"
                  disabled={loading}
                  onClick={() => {
                    setAuthState('checking');
                    void loadStatus(false);
                  }}
                >
                  <IconRefresh size={14} />
                  <span>{t.refresh}</span>
                </button>
              </section>
            ) : authState === 'locked' ? (
              <section class="card pin-stage">
                <div class="card-head">
                  <div class="card-title">
                    <IconLock size={16} />
                    <h2>{t.pinTitle}</h2>
                  </div>
                  <span class="pill mono">{t.pinBadge}</span>
                </div>
                <p class="desc">{t.pinDesc}</p>
                <form onSubmit={handlePinSubmit}>
                  <PinInput6
                    value={pinInput}
                    disabled={pinBusy}
                    onChange={(digits) => {
                      setPinInput(digits);
                      if (pinError) setPinError(null);
                    }}
                  />
                  {activePinError && (
                    <div class="pin-error" role="alert">
                      {activePinError}
                    </div>
                  )}
                  <button
                    type="submit"
                    class="btn-primary full"
                    disabled={pinBusy || lockCountdown > 0 || pinInput.replace(/\D+/g, '').length !== 6}
                  >
                    {pinBusy ? t.pinVerifying : t.pinSubmit}
                  </button>
                </form>
              </section>
            ) : (
              <>
                {tab === 'overview' && (
                  <OverviewTab
                    t={t}
                    lang={lang}
                    status={status}
                    screen={screen}
                    loading={loading}
                    screenLoading={screenLoading}
                    onRefresh={() => void loadStatus(false)}
                    onRefreshScreen={() => void loadScreen()}
                    onSyncTime={() => void handleSyncTime(false)}
                    onDeviceAction={handleDeviceAction}
                    onSyncWeather={handleSyncWeather}
                    onGoLibrary={() => setTab('library')}
                    onNotify={showToast}
                    onConfirm={askConfirm}
                    onRefreshStatus={(withFonts, invalidateBooks) =>
                      void loadStatus(Boolean(withFonts), Boolean(invalidateBooks))
                    }
                  />
                )}
                {tab === 'library' && (
                  <LibraryTab
                    t={t}
                    sdAvailable={Boolean(status?.sd)}
                    books={books}
                    booksLoaded={booksLoaded}
                    onBooksLoaded={handleBooksLoaded}
                    fonts={fonts}
                    fontsLoaded={fontsLoaded}
                    onEnsureFonts={ensureFontsLoaded}
                    activeFont={status?.font || ''}
                    onSelectFont={handleSelectFont}
                    onNotify={showToast}
                    onConfirm={askConfirm}
                    onChanged={async (withFonts) => {
                      await loadStatus(Boolean(withFonts));
                    }}
                  />
                )}
                {tab === 'files' && (
                  <FileManagerTab
                    t={t}
                    sdAvailable={Boolean(status?.sd)}
                    activeFont={status?.font || ''}
                    onSelectFont={handleSelectFont}
                    onNotify={showToast}
                    onConfirm={askConfirm}
                    onChanged={async (withFonts) => {
                      await loadStatus(Boolean(withFonts), true);
                    }}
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
                    onConfirm={askConfirm}
                  />
                )}
              </>
            )}
          </main>
        </div>

        {/* Mobile Bottom Navigation */}
        {isAuthenticated && (
          <nav class="bottom-nav" aria-label={t.ariaMobileNav}>
            <div class="bottom-nav-inner">
              {navItems.map((item) => (
                <button
                  key={item.id}
                  type="button"
                  class={`nav-btn${tab === item.id ? ' active' : ''}`}
                  onClick={() => setTab(item.id)}
                >
                  {item.icon(17)}
                  <span>{item.label}</span>
                </button>
              ))}
            </div>
          </nav>
        )}
      </div>
    </>
  );
}

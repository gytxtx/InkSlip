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
  uploadBookFile,
} from './api';
import { FileManagerTab } from './components/FileManagerTab';
import {
  IconBookOpen,
  IconFolder,
  IconGrid,
  IconLock,
  IconMoon,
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
  const [fonts, setFonts] = useState<FontItem[]>([]);
  const [screen, setScreen] = useState<ScreenSnapshot | null>(null);
  const [loading, setLoading] = useState(false);
  const [screenLoading, setScreenLoading] = useState(false);
  const [authState, setAuthState] = useState<'checking' | 'locked' | 'authenticated'>('checking');
  const [pinInput, setPinInput] = useState('');
  const [pinBusy, setPinBusy] = useState(false);
  const [pinError, setPinError] = useState<string | null>(null);
  const [toastMsg, setToastMsg] = useState<string | null>(null);
  const [confirmState, setConfirmState] = useState<{
    options: ConfirmOptions;
    resolve: (ok: boolean) => void;
  } | null>(null);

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

  const loadScreen = useCallback(async () => {
    setScreenLoading(true);
    try {
      const snap = await fetchScreenSnapshot();
      if (snap) setScreen(snap);
    } catch (err) {
      if (err instanceof AuthRequiredError) {
        setAuthState('locked');
        setStatus(null);
      }
    } finally {
      setScreenLoading(false);
    }
  }, []);

  const loadAll = useCallback(async () => {
    setLoading(true);
    try {
      const s = await fetchStatus();
      setAuthState('authenticated');
      setStatus(s);
      const nextLang = s.config.locale;
      setLang(nextLang);
      langRef.current = nextLang;
      cacheLocale(nextLang);

      // Status is enough to render the console; fetch the rest in the background
      // (requests stay serialized by enqueue()).
      setLoading(false);
      void fetchFonts()
        .then(setFonts)
        .catch(() => undefined);
      void loadScreen();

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
  }, [handleSyncTime, loadScreen, showToast]);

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
    setScreen(null);
    setPinInput('');
    setPinError(null);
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
    if (ok) {
      setLang(resolved);
      langRef.current = resolved;
      setStatus((prev) => (prev ? { ...prev, config: { ...prev.config, locale: resolved } } : prev));
      showToast(I18N[resolved].saved);
      window.setTimeout(() => void loadAll(), 350);
    } else {
      showToast(t.saveFail);
    }
  }

  function cycleTheme() {
    setTheme((prev) => (prev === 'system' ? 'dark' : prev === 'dark' ? 'light' : 'system'));
  }

  async function handleDeviceAction(action: DeviceActionName) {
    const ok = await triggerDeviceAction(action);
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
    const confirmed = await askConfirm({
      title: t.resetCfmTitle,
      message: t.cfmReset,
      confirmLabel: t.fmConfirm,
      danger: true,
    });
    if (!confirmed) return;
    const ok = await resetConfig();
    showToast(ok ? t.resetOk : t.resetFail);
    await loadAll();
  }

  const navItems: Array<{ id: TabId; label: string; icon: (sz: number) => JSX.Element }> = [
    { id: 'overview', label: t.navOverview, icon: (sz) => <IconGrid size={sz} /> },
    { id: 'library', label: t.navLibrary, icon: (sz) => <IconBookOpen size={sz} /> },
    { id: 'files', label: t.navFiles, icon: (sz) => <IconFolder size={sz} /> },
    { id: 'settings', label: t.navSettings, icon: (sz) => <IconSliders size={sz} /> },
  ];

  const isLocked = authState === 'locked';
  const nextLangCode = nextLocale(lang);
  const nextLangLabel = getLocaleInfo(nextLangCode).shortLabel;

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

      <div class={`app-shell${!isLocked ? ' with-sidebar' : ''}`}>
        {/* Desktop Left Sidebar */}
        {!isLocked && (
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

        {/* Mobile Header (and Locked Header) */}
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
                {authState === 'authenticated' && (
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
            {isLocked ? (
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
                  {pinError && (
                    <div class="pin-error" role="alert">
                      {pinError}
                    </div>
                  )}
                  <button
                    type="submit"
                    class="btn-primary full"
                    disabled={pinBusy || pinInput.replace(/\D+/g, '').length !== 6}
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
                    onRefresh={() => void loadAll()}
                    onRefreshScreen={() => void loadScreen()}
                    onSyncTime={() => void handleSyncTime(false)}
                    onDeviceAction={handleDeviceAction}
                    onUploadFiles={handleUploadFiles}
                    onSyncWeather={handleSyncWeather}
                    onGoLibrary={() => setTab('library')}
                    onNotify={showToast}
                    onConfirm={askConfirm}
                  />
                )}
                {tab === 'library' && (
                  <LibraryTab
                    t={t}
                    sdAvailable={Boolean(status?.sd)}
                    fonts={fonts}
                    activeFont={status?.font || ''}
                    onSelectFont={handleSelectFont}
                    onNotify={showToast}
                    onConfirm={askConfirm}
                    onChanged={loadAll}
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
                    onConfirm={askConfirm}
                  />
                )}
              </>
            )}
          </main>
        </div>

        {/* Mobile Bottom Navigation */}
        {!isLocked && (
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

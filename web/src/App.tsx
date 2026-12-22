import { useCallback, useEffect, useState } from 'preact/hooks';
import {
  clearAuthToken,
  clearCache,
  getConfig,
  getSystemInfo,
  onUnauthorized,
  sendSystemAction,
  syncSystemTime,
  type SystemActionName,
} from './api';
import { CloudOff } from './components/Icons';
import { PinGate } from './components/PinGate';
import { QuickAside, QuickAsideContent } from './components/QuickAside';
import { MobileTabBar, MobileTopBar, SidebarNav } from './components/SidebarNav';
import { ConfirmDialog, Modal, Toast } from './components/Ui';
import type { PublicConfig, SystemInfo } from './generated/schema';
import {
  detectInitialLocale,
  getExtraMessages,
  getMessages,
  saveLocale,
  type LocaleCode,
} from './i18n';
import { DevicePanel } from './panels/DevicePanel';
import { FilesPanel } from './panels/FilesPanel';
import { FontsPanel } from './panels/FontsPanel';
import { SettingsPanel } from './panels/SettingsPanel';
import { StandbyPanel } from './panels/StandbyPanel';
import type { ConfirmState, NavTab, ThemeMode, ToastMessage, ToastTone } from './types';
import { applyTheme, detectInitialTheme, saveTheme } from './utils/theme';

let toastSeq = 0;

export function App() {
  const [locale, setLocale] = useState<LocaleCode>(detectInitialLocale);
  const [theme, setTheme] = useState<ThemeMode>(detectInitialTheme);
  const [authed, setAuthed] = useState(false);
  const [tab, setTab] = useState<NavTab>('files');
  const [settingsDirty, setSettingsDirty] = useState(false);
  const [quickOpen, setQuickOpen] = useState(false);
  const [system, setSystem] = useState<SystemInfo | null>(null);
  const [utcOffset, setUtcOffset] = useState(0);
  const [online, setOnline] = useState(true);
  const [busy, setBusy] = useState(false);
  const [toast, setToast] = useState<ToastMessage | null>(null);
  const [confirmState, setConfirmState] = useState<ConfirmState | null>(null);
  const [confirmBusy, setConfirmBusy] = useState(false);

  const t = getMessages(locale);
  const extra = getExtraMessages(locale);
  const tabLabels: Record<NavTab, string> = {
    files: t.nav.files,
    fonts: t.library.tabFonts,
    standby: t.standby.cardTitle,
    device: t.overview.statusTitle,
    settings: t.nav.settings,
  };

  useEffect(() => {
    document.documentElement.lang = locale;
  }, [locale]);

  useEffect(() => {
    applyTheme(theme);
  }, [theme]);

  const showToast = useCallback((text: string, tone: ToastTone = 'info') => {
    const id = ++toastSeq;
    setToast({ id, text, tone });
    window.setTimeout(() => {
      setToast((cur) => (cur?.id === id ? null : cur));
    }, 3200);
  }, []);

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

  const handleSelectTab = useCallback(
    (next: NavTab) => {
      if (next === tab) return;
      if (tab === 'settings' && settingsDirty) {
        setConfirmState({
          title: extra.unsavedLeaveTitle,
          message: extra.unsavedLeaveMsg,
          danger: true,
          onConfirm: () => {
            setSettingsDirty(false);
            setTab(next);
          },
        });
        return;
      }
      setTab(next);
    },
    [extra.unsavedLeaveMsg, extra.unsavedLeaveTitle, settingsDirty, tab],
  );

  useEffect(() => {
    onUnauthorized(() => {
      setAuthed(false);
      setSystem(null);
      setQuickOpen(false);
      setSettingsDirty(false);
    });
    return () => onUnauthorized(null);
  }, []);

  const refreshSystem = useCallback(async () => {
    setBusy(true);
    try {
      const info = await getSystemInfo();
      setSystem(info);
      setOnline(true);
    } catch {
      setOnline(false);
    } finally {
      setBusy(false);
    }
  }, []);

  const handleAuthenticated = useCallback(async () => {
    setAuthed(true);
    try {
      const [info, cfg] = await Promise.all([getSystemInfo(), getConfig()]);
      setSystem(info);
      setUtcOffset(cfg.utcOffsetMinutes);
      setOnline(true);
    } catch {
      setOnline(false);
    }
  }, []);

  const handleLock = useCallback(() => {
    clearAuthToken();
    setAuthed(false);
    setSystem(null);
    setQuickOpen(false);
    setSettingsDirty(false);
  }, []);

  const handleConfigLoaded = useCallback((cfg: PublicConfig) => {
    setUtcOffset(cfg.utcOffsetMinutes);
  }, []);

  const handleSyncTime = useCallback(async () => {
    setBusy(true);
    try {
      await syncSystemTime(Math.floor(Date.now() / 1000));
      showToast(t.overview.timeSynced, 'ok');
      await refreshSystem();
    } catch {
      showToast(t.overview.timeFail, 'err');
    } finally {
      setBusy(false);
    }
  }, [refreshSystem, showToast, t]);

  const handleClearCache = useCallback(() => {
    setQuickOpen(false);
    setConfirmState({
      title: t.actions.cfmClearCacheTitle,
      message: t.actions.cfmClearCacheMsg,
      onConfirm: async () => {
        setBusy(true);
        try {
          await clearCache();
          showToast(t.actions.clearCacheOk, 'ok');
        } catch {
          showToast(t.actions.fail, 'err');
        } finally {
          setBusy(false);
        }
      },
    });
  }, [showToast, t]);

  const handleAction = useCallback(
    (action: SystemActionName) => {
      setQuickOpen(false);
      const meta: Record<SystemActionName, { title: string; msg: string; danger?: boolean }> = {
        exitTransfer: { title: t.actions.cfmExitTitle, msg: t.actions.cfmExitMsg },
        sleep: { title: t.actions.cfmSleepTitle, msg: t.actions.cfmSleepMsg },
        storageClear: {
          title: t.actions.cfmStorageClearTitle,
          msg: t.actions.cfmStorageClearMsg,
          danger: true,
        },
        reboot: { title: t.actions.cfmRebootTitle, msg: t.actions.cfmRebootMsg, danger: true },
      };
      const m = meta[action];
      setConfirmState({
        title: m.title,
        message: m.msg,
        danger: m.danger,
        onConfirm: async () => {
          try {
            await sendSystemAction(action);
            showToast(t.actions.disconnectNote, 'ok');
            setOnline(false);
          } catch {
            showToast(t.actions.fail, 'err');
          }
        },
      });
    },
    [showToast, t],
  );

  async function runConfirm() {
    if (!confirmState) return;
    setConfirmBusy(true);
    try {
      await confirmState.onConfirm();
    } finally {
      setConfirmBusy(false);
      setConfirmState(null);
    }
  }

  if (!authed) {
    return (
      <PinGate
        t={t}
        extra={extra}
        locale={locale}
        theme={theme}
        onToggleLocale={toggleLocale}
        onToggleTheme={toggleTheme}
        onAuthenticated={() => void handleAuthenticated()}
      />
    );
  }

  const quickProps = {
    t,
    extra,
    system,
    utcOffsetMinutes: utcOffset,
    online,
    busy,
    onRefresh: () => void refreshSystem(),
    onSyncTime: () => void handleSyncTime(),
    onClearCache: handleClearCache,
    onAction: handleAction,
  };

  return (
    <div className="shell" aria-busy={busy}>
      <MobileTopBar
        t={t}
        extra={extra}
        locale={locale}
        theme={theme}
        board={system?.board}
        online={online}
        onOpenQuick={() => setQuickOpen(true)}
        onToggleTheme={toggleTheme}
        onToggleLocale={toggleLocale}
        onLock={handleLock}
      />

      <div className="workspace-layout">
        <SidebarNav
          t={t}
          extra={extra}
          locale={locale}
          theme={theme}
          activeTab={tab}
          board={system?.board}
          onSelect={handleSelectTab}
          onToggleTheme={toggleTheme}
          onToggleLocale={toggleLocale}
          onLock={handleLock}
        />

        <main className="workspace-main">
          <header className="workspace-header">
            <div>
              <p className="workspace-kicker">{t.common.appTitle}</p>
              <h1>{tabLabels[tab]}</h1>
            </div>
            {busy && <span className="workspace-progress" role="status">{t.common.loading}</span>}
          </header>

          {!online && (
            <div className="banner">
              <CloudOff size={15} />
              <span>{t.common.connError}</span>
              <button
                type="button"
                className="text-button"
                onClick={() => void refreshSystem()}
              >
                {t.common.refresh}
              </button>
            </div>
          )}

          {tab === 'files' && (
            <FilesPanel
              t={t}
              extra={extra}
              sdMounted={Boolean(system?.sdMounted)}
              onToast={showToast}
              onConfirm={setConfirmState}
            />
          )}
          {tab === 'fonts' && (
            <FontsPanel t={t} onToast={showToast} onConfirm={setConfirmState} />
          )}
          {tab === 'standby' && (
            <StandbyPanel
              t={t}
              caps={system?.caps ?? 0}
              onToast={showToast}
              onConfirm={setConfirmState}
            />
          )}
          {tab === 'device' && (
            <DevicePanel
              t={t}
              system={system}
              utcOffsetMinutes={utcOffset}
              onToast={showToast}
              onConfirm={setConfirmState}
            />
          )}
          {tab === 'settings' && (
            <SettingsPanel
              t={t}
              extra={extra}
              onConfigLoaded={handleConfigLoaded}
              onDirtyChange={setSettingsDirty}
              onToast={showToast}
              onConfirm={setConfirmState}
            />
          )}
        </main>

        <QuickAside {...quickProps} />
      </div>

      <MobileTabBar t={t} activeTab={tab} onSelect={handleSelectTab} />

      {quickOpen && (
        <Modal
          title={extra.quickActions}
          closeLabel={t.common.close}
          onClose={() => setQuickOpen(false)}
        >
          <div className="modal-body aside-stack">
            <QuickAsideContent {...quickProps} />
          </div>
        </Modal>
      )}

      {confirmState && (
        <ConfirmDialog
          dialog={confirmState}
          cancelLabel={t.common.cancel}
          confirmLabel={t.common.confirm}
          busy={confirmBusy}
          onCancel={() => setConfirmState(null)}
          onConfirm={() => void runConfirm()}
        />
      )}

      {toast && (
        <Toast toast={toast} closeLabel={t.common.close} onClose={() => setToast(null)} />
      )}
    </div>
  );
}

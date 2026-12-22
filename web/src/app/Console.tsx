import { useCallback, useState } from 'preact/hooks';
import {
  clearCache,
  sendSystemAction,
  syncSystemTime,
  type SystemActionName,
} from '../api';
import { CloudOff } from '../components/Icons';
import { DeviceAside, DeviceAsideContent, type DeviceAsideProps } from '../components/DeviceAside';
import { PageHeader, MobileHeader, MobileTabs, Sidebar } from '../components/Shell';
import { Button } from '../components/ui/Button';
import { Banner } from '../components/ui/Feedback';
import { ConfirmDialog, Dialog, Toast } from '../components/ui/Overlay';
import type { PublicConfig } from '../generated/schema';
import type { ExtraMessages, LocaleCode, Messages } from '../i18n';
import { DevicePanel } from '../panels/DevicePanel';
import { FilesPanel } from '../panels/FilesPanel';
import { FontsPanel } from '../panels/FontsPanel';
import { SettingsPanel } from '../panels/SettingsPanel';
import { StandbyPanel } from '../panels/StandbyPanel';
import type { NavTab, ThemeMode } from '../types';
import { useDeviceStatus } from './useDeviceStatus';
import { useNotifications } from './useNotifications';

interface ConsoleProps {
  t: Messages;
  extra: ExtraMessages;
  locale: LocaleCode;
  theme: ThemeMode;
  onToggleLocale: () => void;
  onToggleTheme: () => void;
  onLock: () => void;
}

const ACTION_META: Record<
  SystemActionName,
  (t: Messages) => { title: string; message: string; danger?: boolean }
> = {
  exitTransfer: (t) => ({
    title: t.actions.cfmExitTitle,
    message: t.actions.cfmExitMsg,
  }),
  sleep: (t) => ({
    title: t.actions.cfmSleepTitle,
    message: t.actions.cfmSleepMsg,
  }),
  storageClear: (t) => ({
    title: t.actions.cfmStorageClearTitle,
    message: t.actions.cfmStorageClearMsg,
    danger: true,
  }),
  reboot: (t) => ({
    title: t.actions.cfmRebootTitle,
    message: t.actions.cfmRebootMsg,
    danger: true,
  }),
};

export function Console({
  t,
  extra,
  locale,
  theme,
  onToggleLocale,
  onToggleTheme,
  onLock,
}: ConsoleProps) {
  const [tab, setTab] = useState<NavTab>('files');
  const [settingsDirty, setSettingsDirty] = useState(false);
  const [quickOpen, setQuickOpen] = useState(false);
  const [actionBusy, setActionBusy] = useState(false);

  const {
    system,
    utcOffset,
    setUtcOffset,
    online,
    setOnline,
    busy: deviceBusy,
    refresh,
  } = useDeviceStatus();
  const {
    toast,
    notify,
    dismissToast,
    confirm,
    ask,
    clearConfirm,
    confirmBusy,
    runConfirm,
  } = useNotifications();

  const busy = deviceBusy || actionBusy;

  const handleSelectTab = useCallback(
    (next: NavTab) => {
      if (next === tab) return;
      if (tab === 'settings' && settingsDirty) {
        ask({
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
    [ask, extra.unsavedLeaveMsg, extra.unsavedLeaveTitle, settingsDirty, tab],
  );

  const handleSyncTime = useCallback(async () => {
    setActionBusy(true);
    try {
      await syncSystemTime(Math.floor(Date.now() / 1000));
      notify(t.overview.timeSynced, 'ok');
      await refresh();
    } catch {
      notify(t.overview.timeFail, 'err');
    } finally {
      setActionBusy(false);
    }
  }, [notify, refresh, t]);

  const handleClearCache = useCallback(() => {
    setQuickOpen(false);
    ask({
      title: t.actions.cfmClearCacheTitle,
      message: t.actions.cfmClearCacheMsg,
      onConfirm: async () => {
        setActionBusy(true);
        try {
          await clearCache();
          notify(t.actions.clearCacheOk, 'ok');
        } catch {
          notify(t.actions.fail, 'err');
        } finally {
          setActionBusy(false);
        }
      },
    });
  }, [ask, notify, t]);

  const handleAction = useCallback(
    (action: SystemActionName) => {
      setQuickOpen(false);
      const meta = ACTION_META[action](t);
      ask({
        title: meta.title,
        message: meta.message,
        danger: meta.danger,
        onConfirm: async () => {
          try {
            await sendSystemAction(action);
            notify(t.actions.disconnectNote, 'ok');
            setOnline(false);
          } catch {
            notify(t.actions.fail, 'err');
          }
        },
      });
    },
    [ask, notify, setOnline, t],
  );

  const handleConfigLoaded = useCallback(
    (cfg: PublicConfig) => setUtcOffset(cfg.utcOffsetMinutes),
    [setUtcOffset],
  );

  const pageMeta: Record<NavTab, { title: string; description: string }> = {
    files: { title: t.files.title, description: extra.descFiles },
    fonts: { title: t.library.tabFonts, description: extra.descFonts },
    standby: { title: t.standby.cardTitle, description: extra.descStandby },
    device: { title: t.overview.statusTitle, description: extra.descDevice },
    settings: { title: t.settings.title, description: extra.descSettings },
  };

  const asideProps: DeviceAsideProps = {
    t,
    extra,
    system,
    utcOffsetMinutes: utcOffset,
    online,
    busy,
    onRefresh: () => void refresh(),
    onSyncTime: () => void handleSyncTime(),
    onClearCache: handleClearCache,
    onAction: handleAction,
  };

  return (
    <div class="app" aria-busy={busy}>
      <MobileHeader
        t={t}
        extra={extra}
        locale={locale}
        theme={theme}
        board={system?.board}
        onOpenQuick={() => setQuickOpen(true)}
        onToggleTheme={onToggleTheme}
        onToggleLocale={onToggleLocale}
        onLock={onLock}
      />

      <div class="app-frame">
        <Sidebar
          t={t}
          extra={extra}
          locale={locale}
          theme={theme}
          activeTab={tab}
          board={system?.board}
          onSelect={handleSelectTab}
          onToggleTheme={onToggleTheme}
          onToggleLocale={onToggleLocale}
          onLock={onLock}
        />

        <main class="app-main">
          <PageHeader
            title={pageMeta[tab].title}
            description={pageMeta[tab].description}
            busy={busy}
            busyLabel={t.common.loading}
          />

          {!online && (
            <Banner
              icon={<CloudOff size={15} />}
              action={
                <Button variant="ghost" size="sm" onClick={() => void refresh()}>
                  {t.common.refresh}
                </Button>
              }
            >
              {t.common.connError}
            </Banner>
          )}

          <div class="panel-stack">
            {tab === 'files' && (
              <FilesPanel
                t={t}
                extra={extra}
                sdMounted={Boolean(system?.sdMounted)}
                onToast={notify}
                onConfirm={ask}
              />
            )}
            {tab === 'fonts' && <FontsPanel t={t} onToast={notify} onConfirm={ask} />}
            {tab === 'standby' && (
              <StandbyPanel
                t={t}
                caps={system?.caps ?? 0}
                onToast={notify}
                onConfirm={ask}
              />
            )}
            {tab === 'device' && (
              <DevicePanel
                t={t}
                system={system}
                utcOffsetMinutes={utcOffset}
                onToast={notify}
                onConfirm={ask}
              />
            )}
            {tab === 'settings' && (
              <SettingsPanel
                t={t}
                extra={extra}
                onConfigLoaded={handleConfigLoaded}
                onDirtyChange={setSettingsDirty}
                onToast={notify}
                onConfirm={ask}
              />
            )}
          </div>
        </main>

        <DeviceAside {...asideProps} />
      </div>

      <MobileTabs t={t} extra={extra} activeTab={tab} onSelect={handleSelectTab} />

      {quickOpen && (
        <Dialog
          title={extra.quickActions}
          closeLabel={t.common.close}
          onClose={() => setQuickOpen(false)}
        >
          <div class="aside-stack">
            <DeviceAsideContent {...asideProps} />
          </div>
        </Dialog>
      )}

      {confirm && (
        <ConfirmDialog
          dialog={confirm}
          cancelLabel={t.common.cancel}
          confirmLabel={t.common.confirm}
          busy={confirmBusy}
          onCancel={clearConfirm}
          onConfirm={() => void runConfirm()}
        />
      )}

      {toast && <Toast toast={toast} closeLabel={t.common.close} onClose={dismissToast} />}
    </div>
  );
}

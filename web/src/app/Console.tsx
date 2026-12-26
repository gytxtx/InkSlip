import { useCallback, useState } from 'preact/hooks';
import {
  clearCache,
  sendSystemAction,
  syncSystemTime,
  type SystemActionName,
} from '../api';
import { CloudOff, ICON_SIZE } from '../components/Icons';
import { DeviceAside, DeviceAsideContent, type DeviceAsideProps } from '../components/DeviceAside';
import { PageHeader, MobileHeader, MobileTabs, Sidebar } from '../components/Shell';
import { Button } from '../components/ui/Button';
import { Banner } from '../components/ui/Feedback';
import { ConfirmDialog, Dialog, Toast } from '../components/ui/Overlay';
import type { PublicConfig } from '../generated/schema';
import type { LocaleCode, Messages } from '../i18n';
import { apiErrorText } from '../utils/errors';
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
  const [busyLabel, setBusyLabel] = useState<string | null>(null);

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
          title: t.settings.unsavedLeaveTitle,
          message: t.settings.unsavedLeaveMsg,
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
    [ask, t.settings.unsavedLeaveMsg, t.settings.unsavedLeaveTitle, settingsDirty, tab],
  );

  const handleSyncTime = useCallback(async () => {
    setActionBusy(true);
    setBusyLabel(t.overview.syncingTime);
    try {
      await syncSystemTime(Math.floor(Date.now() / 1000));
      notify(t.overview.timeSynced, 'ok');
      await refresh();
    } catch (err) {
      notify(apiErrorText(t, err, t.overview.timeFail), 'err');
    } finally {
      setActionBusy(false);
      setBusyLabel(null);
    }
  }, [notify, refresh, t]);

  const handleClearCache = useCallback(() => {
    setQuickOpen(false);
    ask({
      title: t.actions.cfmClearCacheTitle,
      message: t.actions.cfmClearCacheMsg,
      busyLabel: t.actions.clearingCache,
      onConfirm: async () => {
        setActionBusy(true);
        setBusyLabel(t.actions.clearingCache);
        try {
          await clearCache();
          notify(t.actions.clearCacheOk, 'ok');
        } catch (err) {
          notify(apiErrorText(t, err, t.actions.fail), 'err');
        } finally {
          setActionBusy(false);
          setBusyLabel(null);
        }
      },
    });
  }, [ask, notify, t]);

  const handleAction = useCallback(
    (action: SystemActionName) => {
      setQuickOpen(false);
      const meta = ACTION_META[action](t);
      const busyText =
        action === 'sleep'
          ? t.actions.busySleep
          : action === 'storageClear'
            ? t.actions.busyStorageClear
            : action === 'reboot'
              ? t.actions.busyReboot
              : t.actions.busyExitTransfer;
      ask({
        title: meta.title,
        message: meta.message,
        danger: meta.danger,
        busyLabel: busyText,
        onConfirm: async () => {
          setBusyLabel(busyText);
          setActionBusy(true);
          try {
            await sendSystemAction(action);
            notify(
              action === 'exitTransfer' ? t.actions.disconnectNote : t.actions.actionAccepted,
              'ok',
            );
            setOnline(false);
          } catch (err) {
            notify(apiErrorText(t, err, t.actions.fail), 'err');
          } finally {
            setActionBusy(false);
            setBusyLabel(null);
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
    files: { title: t.files.title, description: t.files.desc },
    fonts: { title: t.nav.fonts, description: t.fonts.pageDesc },
    standby: { title: t.standby.cardTitle, description: t.standby.desc },
    device: { title: t.overview.statusTitle, description: t.overview.descDevice },
    settings: { title: t.settings.title, description: t.settings.desc },
  };

  const asideProps: DeviceAsideProps = {
    t,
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
            busyLabel={
              busyLabel ?? (deviceBusy ? t.overview.refreshingDevice : t.common.loading)
            }
          />

          {!online && (
            <Banner
              icon={<CloudOff size={ICON_SIZE.md} />}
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
                partitions={system?.partitions ?? []}
                onToast={notify}
                onConfirm={ask}
              />
            )}
            {tab === 'fonts' && <FontsPanel t={t} onToast={notify} onConfirm={ask} />}
            {tab === 'standby' && (
              <StandbyPanel
                t={t}
                caps={system?.caps ?? 0}
                utcOffsetMinutes={utcOffset}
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

      <MobileTabs t={t} activeTab={tab} onSelect={handleSelectTab} />

      {quickOpen && (
        <Dialog
          title={t.overview.quickActions}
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
          busyLabel={t.actions.executing}
          onCancel={clearConfirm}
          onConfirm={() => void runConfirm()}
        />
      )}

      {toast && <Toast toast={toast} closeLabel={t.common.close} onClose={dismissToast} />}
    </div>
  );
}

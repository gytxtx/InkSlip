import type { SystemActionName } from '../api';
import type { SystemInfo } from '../generated/schema';
import type { Messages } from '../i18n';
import { formatBytes, formatUtcTime } from '../utils/format';
import { Clock3, Eraser, LogOut, Moon, Power, RefreshCw, Trash2, ICON_SIZE } from './Icons';
import { Badge } from './ui/Feedback';

export interface DeviceAsideProps {
  t: Messages;
  system: SystemInfo | null;
  utcOffsetMinutes: number;
  online: boolean;
  busy: boolean;
  onRefresh: () => void;
  onSyncTime: () => void;
  onClearCache: () => void;
  onAction: (action: SystemActionName) => void;
}

export function wifiModeLabel(system: SystemInfo | null, t: Messages): string {
  if (!system) return '--';
  switch (system.wifiMode) {
    case 'ap':
      return t.overview.modeAp;
    case 'sta_connecting':
      return t.overview.modeConnecting;
    case 'sta_connected':
      return t.overview.modeLan;
    default:
      return t.overview.modeOff;
  }
}

export function DeviceAsideContent({
  t,
  system,
  utcOffsetMinutes,
  online,
  busy,
  onRefresh,
  onSyncTime,
  onClearCache,
  onAction,
}: DeviceAsideProps) {
  const statusText = online
    ? system?.transferActive
      ? t.overview.transferMode
      : t.overview.online
    : t.overview.offline;

  return (
    <>
      <section class="status-card">
        <div class="status-head">
          <div>
            <h2>{t.overview.statusTitle}</h2>
            <span class="status-board">{system?.board || t.common.appTitle}</span>
          </div>
          <Badge tone={online ? (system?.transferActive ? 'blue' : 'teal') : 'amber'}>
            {statusText}
          </Badge>
        </div>

        <div class="status-grid">
          <div class="status-item">
            <span class="status-label">{t.overview.wifiMode}</span>
            <span class="status-value">{wifiModeLabel(system, t)}</span>
          </div>
          <div class="status-item">
            <span class="status-label">{t.overview.battery}</span>
            <span class="status-value">
              {system?.batteryValid ? `${system.batteryPct}%` : '--'}
            </span>
          </div>
          <div class="status-item">
            <span class="status-label">{t.overview.sdCard}</span>
            <span class="status-value">
              {system ? (system.sdMounted ? t.overview.sdMounted : t.overview.sdNone) : '--'}
            </span>
          </div>
          <div class="status-item">
            <span class="status-label">{t.overview.freeHeap}</span>
            <span class="status-value">{system ? formatBytes(system.freeHeap) : '--'}</span>
          </div>
          <div class="status-item status-item--wide">
            <span class="status-label">{t.overview.clock}</span>
            <span class="status-value">
              {system?.timeValid
                ? formatUtcTime(system.utcSeconds, utcOffsetMinutes)
                : '--:--'}
            </span>
          </div>
        </div>
      </section>

      <section class="aside-card">
        <div class="aside-title">{t.overview.groupRoutine}</div>
        <div class="action-list">
          <button type="button" class="action-item" disabled={busy} onClick={onRefresh}>
            <RefreshCw size={ICON_SIZE.md} />
            <span>{t.common.refresh}</span>
          </button>
          <button
            type="button"
            class="action-item"
            title={t.overview.syncTimeHint}
            disabled={busy}
            onClick={onSyncTime}
          >
            <Clock3 size={ICON_SIZE.md} />
            <span>{t.overview.syncTime}</span>
          </button>
          <button
            type="button"
            class="action-item"
            disabled={busy}
            onClick={() => onAction('exitTransfer')}
          >
            <LogOut size={ICON_SIZE.md} />
            <span>{t.actions.exitTransfer}</span>
          </button>
          <button
            type="button"
            class="action-item"
            disabled={busy}
            onClick={() => onAction('sleep')}
          >
            <Moon size={ICON_SIZE.md} />
            <span>{t.actions.sleep}</span>
          </button>
        </div>

        <div class="aside-divider" />

        <div class="aside-title">{t.overview.groupMaintenance}</div>
        <div class="action-list">
          <button type="button" class="action-item" disabled={busy} onClick={onClearCache}>
            <Trash2 size={ICON_SIZE.md} />
            <span>{t.actions.clearCache}</span>
          </button>
          <button
            type="button"
            class="action-item action-item--danger"
            disabled={busy}
            onClick={() => onAction('storageClear')}
          >
            <Eraser size={ICON_SIZE.md} />
            <span>{t.actions.storageClear}</span>
          </button>
          <button
            type="button"
            class="action-item action-item--danger"
            disabled={busy}
            onClick={() => onAction('reboot')}
          >
            <Power size={ICON_SIZE.md} />
            <span>{t.actions.reboot}</span>
          </button>
        </div>
      </section>
    </>
  );
}

export function DeviceAside(props: DeviceAsideProps) {
  return (
    <aside class="device-aside">
      <DeviceAsideContent {...props} />
    </aside>
  );
}

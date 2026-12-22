import type { SystemActionName } from '../api';
import type { SystemInfo } from '../generated/schema';
import type { ExtraMessages, Messages } from '../i18n';
import { formatBytes, formatUtcTime } from '../utils/format';
import {
  ArrowRight,
  Clock3,
  Eraser,
  LogOut,
  Moon,
  Power,
  RefreshCw,
  Signal,
  Trash2,
} from './Icons';
import { StatusPill } from './Ui';

export interface QuickAsideProps {
  t: Messages;
  extra: ExtraMessages;
  system: SystemInfo | null;
  utcOffsetMinutes: number;
  online: boolean;
  busy: boolean;
  onRefresh: () => void;
  onSyncTime: () => void;
  onClearCache: () => void;
  onAction: (action: SystemActionName) => void;
}

export function QuickAsideContent({
  t,
  extra,
  system,
  utcOffsetMinutes,
  online,
  busy,
  onRefresh,
  onSyncTime,
  onClearCache,
  onAction,
}: QuickAsideProps) {
  const modeLabel = system
    ? system.wifiMode === 'ap'
      ? t.overview.modeAp
      : t.overview.modeLan
    : '--';

  const statusText = online
    ? system?.transferActive
      ? t.overview.transferMode
      : t.overview.online
    : t.overview.offline;

  return (
    <>
      <div className="card connection-card">
        <div className="connection-top">
          <span className="signal-good">
            <Signal size={16} />
            {modeLabel}
          </span>
          <StatusPill tone={online ? 'green' : 'amber'}>{statusText}</StatusPill>
        </div>

        <strong>{system?.board || t.common.appTitle}</strong>

        <div className="connection-meta">
          <div>
            <span>{t.overview.battery}</span>
            <span>{system?.batteryValid ? `${system.batteryPct}%` : '--'}</span>
          </div>
          <div>
            <span>{t.overview.sdCard}</span>
            <span>{system ? (system.sdMounted ? t.overview.sdMounted : t.overview.sdNone) : '--'}</span>
          </div>
          <div>
            <span>{t.overview.freeHeap}</span>
            <span>{system ? formatBytes(system.freeHeap) : '--'}</span>
          </div>
          <div>
            <span>{t.overview.clock}</span>
            <span>
              {system?.timeValid ? formatUtcTime(system.utcSeconds, utcOffsetMinutes) : '--:--'}
            </span>
          </div>
        </div>
      </div>

      <div className="aside-block">
        <div className="aside-group">
          <div className="aside-group-title">{extra.groupRoutine}</div>
          <button type="button" onClick={onRefresh} disabled={busy}>
            <RefreshCw size={15} />
            <span>{t.common.refresh}</span>
            <ArrowRight size={14} />
          </button>
          <button
            type="button"
            title={t.overview.syncTimeHint}
            onClick={onSyncTime}
            disabled={busy}
          >
            <Clock3 size={15} />
            <span>{t.overview.syncTime}</span>
            <ArrowRight size={14} />
          </button>
          <button type="button" onClick={() => onAction('exitTransfer')} disabled={busy}>
            <LogOut size={15} />
            <span>{t.actions.exitTransfer}</span>
            <ArrowRight size={14} />
          </button>
          <button type="button" onClick={() => onAction('sleep')} disabled={busy}>
            <Moon size={15} />
            <span>{t.actions.sleep}</span>
            <ArrowRight size={14} />
          </button>
        </div>

        <div className="aside-group aside-block-divider">
          <div className="aside-group-title">{extra.groupMaintenance}</div>
          <button type="button" onClick={onClearCache} disabled={busy}>
            <Trash2 size={15} />
            <span>{t.actions.clearCache}</span>
            <ArrowRight size={14} />
          </button>
          <button type="button" className="danger-item" onClick={() => onAction('storageClear')} disabled={busy}>
            <Eraser size={15} />
            <span>{t.actions.storageClear}</span>
            <ArrowRight size={14} />
          </button>
          <button
            type="button"
            className="danger-item"
            onClick={() => onAction('reboot')}
            disabled={busy}
          >
            <Power size={15} />
            <span>{t.actions.reboot}</span>
            <ArrowRight size={14} />
          </button>
        </div>
      </div>
    </>
  );
}

export function QuickAside(props: QuickAsideProps) {
  return (
    <aside className="workspace-aside">
      <QuickAsideContent {...props} />
    </aside>
  );
}

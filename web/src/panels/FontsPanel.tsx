import { useEffect, useState } from 'preact/hooks';
import {
  ApiError,
  installSystemFont,
  listFonts,
  setActiveFont,
  uploadFsFile,
} from '../api';
import { Check, RefreshCw, Type, Upload } from '../components/Icons';
import { IconButton, ProgressBar, StatusPill } from '../components/Ui';
import type { FontEntry } from '../generated/schema';
import type { Messages } from '../i18n';
import type { ConfirmState, ToastTone } from '../types';
import { formatBytes, joinVfsPath, utf8ByteLength } from '../utils/format';

interface FontsPanelProps {
  t: Messages;
  onToast: (text: string, tone?: ToastTone) => void;
  onConfirm: (dialog: ConfirmState) => void;
}

export function FontsPanel({ t, onToast, onConfirm }: FontsPanelProps) {
  const [activePath, setActivePath] = useState('');
  const [entries, setEntries] = useState<FontEntry[]>([]);
  const [loading, setLoading] = useState(false);
  const [busy, setBusy] = useState(false);
  const [uploadPct, setUploadPct] = useState<number | null>(null);

  async function refresh() {
    setLoading(true);
    try {
      const res = await listFonts();
      setActivePath(res.activePath);
      setEntries(res.entries);
    } catch {
      onToast(t.common.actionFail, 'err');
    } finally {
      setLoading(false);
    }
  }

  useEffect(() => {
    void refresh();
  }, []);

  async function handleSelect(path: string) {
    setBusy(true);
    try {
      await setActiveFont(path);
      setActivePath(path);
      onToast(t.fonts.switched, 'ok');
    } catch {
      onToast(t.fonts.switchFail, 'err');
    } finally {
      setBusy(false);
    }
  }

  async function handleUpload(ev: Event) {
    const input = ev.currentTarget as HTMLInputElement;
    const file = input.files?.[0];
    input.value = '';
    if (!file) return;
    if (utf8ByteLength(file.name) > 64) {
      onToast(t.fonts.nameTooLong, 'err');
      return;
    }
    setBusy(true);
    setUploadPct(0);
    try {
      await uploadFsFile(joinVfsPath('/fonts', file.name), file, file.name, (pct) =>
        setUploadPct(pct),
      );
      onToast(t.fonts.uploadOk, 'ok');
      await refresh();
    } catch (err) {
      const msg = err instanceof ApiError ? err.code : t.transfer.uploadFail;
      onToast(`${t.transfer.uploadFail} - ${msg}`, 'err');
    } finally {
      setUploadPct(null);
      setBusy(false);
    }
  }

  function handleInstallSystem() {
    onConfirm({
      title: t.fonts.cfmInstallSystemTitle,
      message: t.fonts.cfmInstallSystemMsg,
      onConfirm: async () => {
        setBusy(true);
        try {
          await installSystemFont();
          onToast(t.fonts.installSystemOk, 'ok');
          await refresh();
        } catch (err) {
          const msg = err instanceof ApiError ? err.code : t.common.actionFail;
          onToast(`${t.common.actionFail} - ${msg}`, 'err');
        } finally {
          setBusy(false);
        }
      },
    });
  }

  return (
    <div className="card">
      <div className="toolbar">
        <h3>{t.fonts.title}</h3>
        <div className="section-bar-actions">
          <label className="button primary" style={{ cursor: 'pointer' }}>
            <Upload size={14} />
            {t.fonts.uploadBtn}
            <input type="file" accept=".rfnt" hidden onChange={handleUpload} disabled={busy} />
          </label>
          <button
            type="button"
            className="button secondary"
            disabled={busy}
            onClick={handleInstallSystem}
          >
            {t.fonts.installSystem}
          </button>
          <IconButton label={t.common.refresh} onClick={() => void refresh()} disabled={loading}>
            <RefreshCw size={15} />
          </IconButton>
        </div>
      </div>

      <div className="hint-bar">{t.fonts.desc}</div>

      {uploadPct !== null && (
        <div className="card-pad" style={{ borderBottom: '1px solid var(--line-soft)' }}>
          <ProgressBar value={uploadPct} />
        </div>
      )}

      {entries.length === 0 ? (
        <div className="empty-state">{loading ? t.common.loading : t.fonts.empty}</div>
      ) : (
        entries.map((entry) => {
          const isActive = entry.path === activePath;
          return (
            <div className="file-row" key={entry.path}>
              <div className="file-name">
                <Type size={16} />
                <span className="file-name-body">
                  <span className="file-name-text">{entry.path}</span>
                  <small className="file-meta">{formatBytes(entry.size)}</small>
                </span>
                {entry.system && <StatusPill tone="gray">{t.fonts.badgeDefault}</StatusPill>}
                {!entry.valid && <StatusPill tone="danger">{t.fonts.badgeInvalid}</StatusPill>}
              </div>
              <span className="file-size">{formatBytes(entry.size)}</span>
              <div className="row-actions">
                {isActive ? (
                  <StatusPill tone="green">
                    <Check size={12} />
                    {t.fonts.active}
                  </StatusPill>
                ) : (
                  <button
                    type="button"
                    className="button secondary"
                    disabled={busy || !entry.valid}
                    onClick={() => void handleSelect(entry.path)}
                  >
                    {t.fonts.use}
                  </button>
                )}
              </div>
            </div>
          );
        })
      )}
    </div>
  );
}

import { useEffect, useState } from 'preact/hooks';
import {
  ApiError,
  installSystemFont,
  listFonts,
  setActiveFont,
  uploadFsFile,
} from '../api';
import { Check, RefreshCw, Type, Upload } from '../components/Icons';
import { Button, FileButton, IconButton } from '../components/ui/Button';
import { Card, CardHead } from '../components/ui/Card';
import { Badge, EmptyState, ProgressBar } from '../components/ui/Feedback';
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
  const [activeUiPath, setActiveUiPath] = useState('');
  const [entries, setEntries] = useState<FontEntry[]>([]);
  const [loading, setLoading] = useState(false);
  const [busy, setBusy] = useState(false);
  const [uploadPct, setUploadPct] = useState<number | null>(null);

  async function refresh() {
    setLoading(true);
    try {
      const res = await listFonts();
      setActivePath(res.activePath);
      setActiveUiPath(res.activeUiPath);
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

  async function handleSelect(path: string, target: 'reading' | 'ui') {
    setBusy(true);
    try {
      await setActiveFont(path, target);
      if (target === 'ui') setActiveUiPath(path);
      else setActivePath(path);
      onToast(t.fonts.switched, 'ok');
    } catch {
      onToast(t.fonts.switchFail, 'err');
    } finally {
      setBusy(false);
    }
  }

  async function handleUpload(files: File[]) {
    const file = files[0];
    if (!file) return;
    if (utf8ByteLength(file.name) > 63) {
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
    <Card>
      <CardHead
        title={t.fonts.title}
        description={t.fonts.desc}
        icon={<Type size={15} />}
        actions={
          <>
            <FileButton
              variant="primary"
              label={t.fonts.uploadBtn}
              accept=".rfnt"
              disabled={busy}
              onFiles={(files) => void handleUpload(files)}
            >
              <Upload size={14} />
            </FileButton>
            <Button disabled={busy} onClick={handleInstallSystem}>
              {t.fonts.installSystem}
            </Button>
            <IconButton label={t.common.refresh} onClick={() => void refresh()} disabled={loading}>
              <RefreshCw size={15} />
            </IconButton>
          </>
        }
      />

      {uploadPct !== null && (
        <div class="upload-panel">
          <ProgressBar value={uploadPct} label={t.transfer.uploading} />
        </div>
      )}

      {entries.length === 0 ? (
        <EmptyState
          icon={<Type size={22} />}
          title={loading ? t.common.loading : t.fonts.empty}
        />
      ) : (
        <div class="rows">
          {entries.map((entry) => {
            const isActive = entry.path === activePath;
            const isActiveUi = entry.path === activeUiPath;
            return (
              <div class="row row--font" key={entry.path}>
                <div class="row-name">
                  <Type size={16} class={entry.valid ? 'row-icon' : 'row-icon--muted'} />
                  <span class="row-body">
                    <span class="row-title">{entry.path}</span>
                    <span class="row-meta">{formatBytes(entry.size)}</span>
                  </span>
                  <span class="row-badges">
                    {entry.system && <Badge tone="gray">{t.fonts.badgeDefault}</Badge>}
                    {!entry.valid && <Badge tone="danger">{t.fonts.badgeInvalid}</Badge>}
                  </span>
                </div>
                <span class="row-size">{formatBytes(entry.size)}</span>
                <div class="row-actions">
                  {isActive ? (
                    <Badge icon={<Check size={12} />}>{t.fonts.activeReading}</Badge>
                  ) : (
                    <Button
                      size="sm"
                      disabled={busy || !entry.valid}
                      onClick={() => void handleSelect(entry.path, 'reading')}
                    >
                      {t.fonts.useReading}
                    </Button>
                  )}
                  {isActiveUi ? (
                    <Badge icon={<Check size={12} />}>{t.fonts.activeUi}</Badge>
                  ) : (
                    <Button
                      size="sm"
                      disabled={busy || !entry.valid}
                      onClick={() => void handleSelect(entry.path, 'ui')}
                    >
                      {t.fonts.useUi}
                    </Button>
                  )}
                </div>
              </div>
            );
          })}
        </div>
      )}
    </Card>
  );
}

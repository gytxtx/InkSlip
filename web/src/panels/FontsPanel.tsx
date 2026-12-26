import { useEffect, useState } from 'preact/hooks';
import {
  installSystemFont,
  listFonts,
  setActiveFont,
  uploadFsFile,
} from '../api';
import { apiErrorText } from '../utils/errors';
import { Check, RefreshCw, Type, Upload, ICON_SIZE } from '../components/Icons';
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
  const [busyAction, setBusyAction] = useState<string | null>(null);
  const busy = busyAction !== null;
  const [uploadPct, setUploadPct] = useState<number | null>(null);

  async function refresh() {
    setLoading(true);
    try {
      const res = await listFonts();
      setActivePath(res.activePath);
      setActiveUiPath(res.activeUiPath);
      setEntries(res.entries);
    } catch (err) {
      onToast(apiErrorText(t, err, t.common.actionFail), 'err');
    } finally {
      setLoading(false);
    }
  }

  useEffect(() => {
    void refresh();
  }, []);

  async function handleSelect(path: string, target: 'reading' | 'ui') {
    setBusyAction(t.fonts.switching);
    try {
      await setActiveFont(path, target);
      if (target === 'ui') setActiveUiPath(path);
      else setActivePath(path);
      onToast(t.fonts.switched, 'ok');
    } catch (err) {
      onToast(apiErrorText(t, err, t.fonts.switchFail), 'err');
    } finally {
      setBusyAction(null);
    }
  }

  async function handleUpload(files: File[]) {
    const file = files[0];
    if (!file) return;
    if (utf8ByteLength(file.name) > 63) {
      onToast(t.fonts.nameTooLong, 'err');
      return;
    }
    setBusyAction(t.transfer.uploading);
    setUploadPct(0);
    try {
      await uploadFsFile(joinVfsPath('/fonts', file.name), file, file.name, (pct) =>
        setUploadPct(pct),
      );
      onToast(t.fonts.uploadOk, 'ok');
      await refresh();
    } catch (err) {
      onToast(apiErrorText(t, err, t.transfer.uploadFail), 'err');
    } finally {
      setUploadPct(null);
      setBusyAction(null);
    }
  }

  function handleInstallSystem() {
    onConfirm({
      title: t.fonts.cfmInstallSystemTitle,
      message: t.fonts.cfmInstallSystemMsg,
      busyLabel: t.fonts.installing,
      onConfirm: async () => {
        setBusyAction(t.fonts.installing);
        try {
          await installSystemFont();
          onToast(t.fonts.installSystemOk, 'ok');
          await refresh();
        } catch (err) {
          onToast(apiErrorText(t, err, t.fonts.installSystemFail), 'err');
        } finally {
          setBusyAction(null);
        }
      },
    });
  }

  return (
    <Card>
      <CardHead
        title={t.fonts.title}
        description={t.fonts.desc}
        icon={<Type size={ICON_SIZE.md} />}
        actions={
          <>
            <FileButton
              variant="primary"
              label={t.fonts.uploadBtn}
              accept=".rfnt"
              disabled={busy}
              onFiles={(files) => void handleUpload(files)}
            >
              <Upload size={ICON_SIZE.sm} />
            </FileButton>
            <Button disabled={busy} onClick={handleInstallSystem}>
              {t.fonts.installSystem}
            </Button>
            <IconButton label={t.common.refresh} onClick={() => void refresh()} disabled={loading}>
              <RefreshCw size={ICON_SIZE.md} />
            </IconButton>
          </>
        }
      />

      {busyAction && uploadPct === null && (
        <p class="note" role="status">{busyAction}</p>
      )}

      {uploadPct !== null && (
        <div class="upload-panel" role="status">
          <ProgressBar value={uploadPct} label={busyAction ?? t.transfer.uploading} />
        </div>
      )}

      {entries.length === 0 ? (
        <EmptyState
          icon={<Type size={ICON_SIZE.lg} />}
          title={loading ? t.fonts.loading : t.fonts.empty}
        />
      ) : (
        <div class="rows">
          {entries.map((entry) => {
            const isActive = entry.path === activePath;
            const isActiveUi = entry.path === activeUiPath;
            return (
              <div class="row row--font" key={entry.path}>
                <div class="row-name">
                  <Type size={ICON_SIZE.md} class={entry.valid ? 'row-icon' : 'row-icon--muted'} />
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
                    <Badge icon={<Check size={ICON_SIZE.xs} />}>{t.fonts.activeReading}</Badge>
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
                    <Badge icon={<Check size={ICON_SIZE.xs} />}>{t.fonts.activeUi}</Badge>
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

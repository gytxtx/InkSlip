import { useRef, useState } from 'preact/hooks';
import { deleteFsItem, uploadBookFile } from '../api';
import type { Messages } from '../i18n';
import { formatBytes } from '../i18n';
import type { FontItem } from '../types';
import { IconCheck, IconTrash, IconType, IconUpload } from './Icons';

interface FontsTabProps {
  t: Messages;
  fonts: FontItem[];
  activeFont: string;
  onSelect: (path: string) => Promise<void>;
  onNotify: (msg: string) => void;
  onChanged: () => Promise<void>;
}

export function FontsTab({
  t,
  fonts,
  activeFont,
  onSelect,
  onNotify,
  onChanged,
}: FontsTabProps) {
  const [busyPath, setBusyPath] = useState<string | null>(null);
  const [uploadPct, setUploadPct] = useState<number | null>(null);
  const inputRef = useRef<HTMLInputElement>(null);

  async function handleSelect(path: string) {
    if (busyPath) return;
    setBusyPath(path);
    try {
      await onSelect(path);
    } finally {
      setBusyPath(null);
    }
  }

  async function handleDelete(font: FontItem) {
    if (busyPath || font.path === activeFont) return;
    if (!window.confirm(t.fmCfmPurge(font.name))) return;
    setBusyPath(font.path);
    try {
      const res = await deleteFsItem(Boolean(font.sd), font.path, true);
      onNotify(res.ok ? t.fmPurged : res.status === 409 ? t.fmInUse : t.delFail);
      if (res.ok) await onChanged();
    } finally {
      setBusyPath(null);
    }
  }

  async function handleUploadFont(list: FileList | null) {
    if (!list || !list.length || uploadPct !== null) return;
    const files = Array.from(list).filter((f) => f.name.toLowerCase().endsWith('.rfnt'));
    if (!files.length) {
      onNotify(t.pickFile);
      return;
    }
    let okAll = true;
    for (const f of files) {
      setUploadPct(0);
      const res = await uploadBookFile(f, (pct) => setUploadPct(pct));
      if (!res.ok) {
        okAll = false;
        onNotify(res.status === 409 ? t.conflict : t.uploadFail);
        break;
      }
    }
    setUploadPct(null);
    if (inputRef.current) inputRef.current.value = '';
    if (okAll) onNotify(t.fontUploadOk);
    await onChanged();
  }

  return (
    <div class="stack">
      <section class="card">
        <div class="card-head">
          <div class="card-title">
            <IconType size={16} />
            <h2>{t.fontMgr}</h2>
          </div>
          <span class="muted small">{fonts.length}</span>
        </div>
        <p class="muted desc">{t.fontDesc}</p>

        <div class="field">
          <button
            type="button"
            class="btn-primary full"
            disabled={uploadPct !== null}
            onClick={() => inputRef.current?.click()}
          >
            <IconUpload size={15} />
            <span>{uploadPct !== null ? `${t.uploading} ${uploadPct}%` : t.fontUploadBtn}</span>
          </button>
          <input
            ref={inputRef}
            type="file"
            accept=".rfnt"
            multiple
            class="sr-only"
            onChange={(e) => void handleUploadFont((e.currentTarget as HTMLInputElement).files)}
          />
        </div>

        {uploadPct !== null && (
          <div class="upload-bar">
            <div class="progress-track">
              <div class="progress-fill" style={`width:${uploadPct}%`} />
            </div>
          </div>
        )}

        {fonts.length === 0 ? (
          <div class="empty-state muted">{t.noFonts}</div>
        ) : (
          <div class="list">
            {fonts.map((font) => {
              const isActive = font.path === activeFont;
              return (
                <div class="list-item" key={`${font.sd ? '1' : '0'}:${font.path}`}>
                  <div class="item-main">
                    <div class="item-title">
                      <span class="truncate">{font.name}</span>
                    </div>
                    <div class="muted small">
                      {formatBytes(font.size)} · <span class="tag">{font.sd === false ? 'Flash' : 'SD'}</span> ·{' '}
                      <span class="mono">{font.path}</span>
                    </div>
                  </div>
                  <div class="fm-actions">
                    <button
                      type="button"
                      class={isActive ? 'btn-sm btn-active' : 'btn-sm btn-outline'}
                      disabled={busyPath === font.path}
                      onClick={() => void handleSelect(font.path)}
                    >
                      {isActive && <IconCheck size={14} />}
                      <span>{isActive ? t.fontActive : t.fontUse}</span>
                    </button>
                    {!isActive && (
                      <button
                        type="button"
                        class="btn-icon btn-danger"
                        disabled={busyPath === font.path}
                        title={t.delBtn}
                        onClick={() => void handleDelete(font)}
                      >
                        <IconTrash size={14} />
                      </button>
                    )}
                  </div>
                </div>
              );
            })}
          </div>
        )}
      </section>
    </div>
  );
}

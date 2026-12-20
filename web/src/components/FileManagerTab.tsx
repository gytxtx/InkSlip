import { useCallback, useEffect, useMemo, useRef, useState } from 'preact/hooks';
import {
  deleteFsItem,
  downloadFsFile,
  fetchFsList,
  mkdirFs,
  previewFsFile,
  renameFs,
  restoreFsItem,
  uploadFsFile,
} from '../api';
import type { Messages } from '../i18n';
import { formatBytes } from '../i18n';
import type { FsEntry, FsListResult } from '../types';
import { maybeConvertTxtToUtf8 } from '../utils/textEncode';
import {
  IconArrowUp,
  IconCheck,
  IconDownload,
  IconEdit,
  IconEye,
  IconFile,
  IconFileText,
  IconFolder,
  IconFolderPlus,
  IconRefresh,
  IconRotateCcw,
  IconSearch,
  IconTrash,
  IconType,
  IconUpload,
  IconX,
} from './Icons';

interface FileManagerTabProps {
  t: Messages;
  sdAvailable: boolean;
  activeFont: string;
  onSelectFont: (path: string) => Promise<void>;
  onNotify: (msg: string) => void;
  onChanged: () => Promise<void>;
}

type TypeFilter = 'all' | 'txt' | 'font' | 'trash';
type SortMode = 'name' | 'size' | 'type';

function isPreviewable(name: string): boolean {
  const lower = name.toLowerCase();
  return (
    lower.endsWith('.txt') ||
    lower.endsWith('.md') ||
    lower.endsWith('.json') ||
    lower.endsWith('.csv') ||
    lower.endsWith('.log') ||
    lower.endsWith('.txt.del')
  );
}

function parentDirOf(dir: string): string {
  if (!dir || dir === '/') return '/';
  const idx = dir.lastIndexOf('/');
  return idx <= 0 ? '/' : dir.slice(0, idx);
}

function joinPath(dir: string, name: string): string {
  const clean = name.trim().replace(/^\/+/, '');
  return dir === '/' ? `/${clean}` : `${dir}/${clean}`;
}

export function FileManagerTab({
  t,
  sdAvailable,
  activeFont,
  onSelectFont,
  onNotify,
  onChanged,
}: FileManagerTabProps) {
  const [useSd, setUseSd] = useState<boolean>(sdAvailable);
  const [dir, setDir] = useState<string>('/');
  const [listing, setListing] = useState<FsListResult | null>(null);
  const [loading, setLoading] = useState(false);
  const [query, setQuery] = useState('');
  const [filter, setFilter] = useState<TypeFilter>('all');
  const [sortMode, setSortMode] = useState<SortMode>('name');
  const [autoUtf8, setAutoUtf8] = useState(true);
  const [dragging, setDragging] = useState(false);
  const [uploadState, setUploadState] = useState<{ cur: number; total: number; pct: number } | null>(null);
  const [busyPath, setBusyPath] = useState<string | null>(null);

  // Modals
  const [mkdirOpen, setMkdirOpen] = useState(false);
  const [mkdirName, setMkdirName] = useState('');
  const [renameTarget, setRenameTarget] = useState<FsEntry | null>(null);
  const [renameInput, setRenameInput] = useState('');
  const [preview, setPreview] = useState<{
    entry: FsEntry;
    text: string;
    truncated: boolean;
    totalSize: number;
  } | null>(null);

  const fileInputRef = useRef<HTMLInputElement>(null);

  useEffect(() => {
    if (!sdAvailable && useSd) {
      setUseSd(false);
      setDir('/');
    }
  }, [sdAvailable, useSd]);

  const loadDir = useCallback(
    async (targetSd: boolean, targetDir: string) => {
      setLoading(true);
      try {
        const res = await fetchFsList(targetSd, targetDir);
        setListing(res);
      } catch {
        onNotify(t.errConn);
      } finally {
        setLoading(false);
      }
    },
    [onNotify, t.errConn],
  );

  useEffect(() => {
    void loadDir(useSd, dir);
  }, [useSd, dir, loadDir]);

  const breadcrumbs = useMemo(() => {
    const parts = dir.split('/').filter(Boolean);
    const items: Array<{ label: string; path: string }> = [{ label: '/', path: '/' }];
    let acc = '';
    for (const p of parts) {
      acc += `/${p}`;
      items.push({ label: p, path: acc });
    }
    return items;
  }, [dir]);

  const visibleEntries = useMemo(() => {
    const entries = listing?.entries ?? [];
    const q = query.trim().toLowerCase();
    const filtered = entries.filter((e) => {
      if (q && !e.name.toLowerCase().includes(q)) return false;
      if (filter === 'txt') return e.dir || (e.name.toLowerCase().endsWith('.txt') && !e.deleted);
      if (filter === 'font') return e.dir || e.font;
      if (filter === 'trash') return e.dir || e.deleted;
      return true;
    });
    return filtered.sort((a, b) => {
      if (a.dir !== b.dir) return a.dir ? -1 : 1;
      if (sortMode === 'size') return b.size - a.size || a.name.localeCompare(b.name);
      if (sortMode === 'type') {
        const extA = a.name.includes('.') ? a.name.slice(a.name.lastIndexOf('.')).toLowerCase() : '';
        const extB = b.name.includes('.') ? b.name.slice(b.name.lastIndexOf('.')).toLowerCase() : '';
        return extA.localeCompare(extB) || a.name.localeCompare(b.name);
      }
      return a.name.localeCompare(b.name);
    });
  }, [listing, query, filter, sortMode]);

  const spacePct =
    listing && listing.totalBytes > 0
      ? Math.min(100, Math.round((listing.usedBytes * 100) / listing.totalBytes))
      : 0;

  async function handleUploadList(list: FileList | File[] | null) {
    if (!list || !list.length || uploadState) return;
    const files = Array.from(list);
    let allOk = true;
    let transcodedEnc = '';
    for (let i = 0; i < files.length; i++) {
      let targetFile = files[i];
      if (autoUtf8 && targetFile.name.toLowerCase().endsWith('.txt')) {
        const conv = await maybeConvertTxtToUtf8(targetFile);
        targetFile = conv.file;
        if (conv.converted) transcodedEnc = conv.sourceEncoding;
      }
      setUploadState({ cur: i + 1, total: files.length, pct: 0 });
      const res = await uploadFsFile(useSd, dir, targetFile, (pct) => {
        setUploadState({ cur: i + 1, total: files.length, pct });
      });
      if (!res.ok) {
        allOk = false;
        onNotify(res.status === 409 ? t.conflict : t.uploadFail);
        break;
      }
    }
    setUploadState(null);
    if (fileInputRef.current) fileInputRef.current.value = '';
    if (allOk) {
      onNotify(transcodedEnc ? `${t.uploadOk} · ${t.transcodedNote(transcodedEnc)}` : t.uploadOk);
    }
    await loadDir(useSd, dir);
    await onChanged();
  }

  async function handleMkdirSubmit(e: Event) {
    e.preventDefault();
    const clean = mkdirName.trim();
    if (!clean || clean.includes('/') || clean.includes('\\') || clean.startsWith('.')) {
      onNotify(t.fmMkdirFail);
      return;
    }
    const targetPath = joinPath(dir, clean);
    const res = await mkdirFs(useSd, targetPath);
    if (res.ok) {
      setMkdirOpen(false);
      setMkdirName('');
      onNotify(t.fmMkdirOk);
      await loadDir(useSd, dir);
    } else {
      onNotify(t.fmMkdirFail);
    }
  }

  async function handleRenameSubmit(e: Event) {
    e.preventDefault();
    if (!renameTarget) return;
    const raw = renameInput.trim();
    if (!raw) return;
    const toPath = raw.startsWith('/') ? raw : joinPath(parentDirOf(renameTarget.path), raw);
    if (toPath === renameTarget.path) {
      setRenameTarget(null);
      return;
    }
    setBusyPath(renameTarget.path);
    try {
      const res = await renameFs(useSd, renameTarget.path, toPath);
      if (res.ok) {
        setRenameTarget(null);
        onNotify(t.fmRenameOk);
        await loadDir(useSd, dir);
        await onChanged();
      } else {
        onNotify(res.status === 409 ? t.fmRenameFail : t.fmRenameFail);
      }
    } finally {
      setBusyPath(null);
    }
  }

  async function handleDelete(entry: FsEntry, permanent: boolean) {
    if (entry.active) {
      onNotify(t.fmInUse);
      return;
    }
    const msg = entry.dir
      ? t.fmCfmRmdir(entry.name)
      : permanent
        ? t.fmCfmPurge(entry.name)
        : t.fmCfmSoftDel(entry.name);
    if (!window.confirm(msg)) return;
    setBusyPath(entry.path);
    try {
      const res = await deleteFsItem(useSd, entry.path, permanent);
      if (res.ok) {
        onNotify(permanent || entry.dir ? t.fmPurged : t.deleted);
        await loadDir(useSd, dir);
        await onChanged();
      } else if (res.status === 409) {
        onNotify(entry.dir ? t.fmDirNotEmpty : t.fmInUse);
      } else {
        onNotify(t.delFail);
      }
    } finally {
      setBusyPath(null);
    }
  }

  async function handleRestore(entry: FsEntry) {
    setBusyPath(entry.path);
    try {
      const ok = await restoreFsItem(useSd, entry.path);
      onNotify(ok ? t.fmRestored : t.fmRestoreFail);
      if (ok) {
        await loadDir(useSd, dir);
        await onChanged();
      }
    } finally {
      setBusyPath(null);
    }
  }

  async function handlePreview(entry: FsEntry) {
    setBusyPath(entry.path);
    try {
      const res = await previewFsFile(useSd, entry.path);
      if (!res.ok) {
        onNotify(t.fmPreviewFail);
        return;
      }
      setPreview({
        entry,
        text: res.text,
        truncated: res.truncated,
        totalSize: res.totalSize,
      });
    } finally {
      setBusyPath(null);
    }
  }

  async function handleDownload(entry: FsEntry) {
    setBusyPath(entry.path);
    try {
      const ok = await downloadFsFile(useSd, entry.path, entry.name);
      if (!ok) onNotify(t.fmDownloadFail);
    } finally {
      setBusyPath(null);
    }
  }

  return (
    <div
      class={`stack fm-root${dragging ? ' fm-dragging' : ''}`}
      onDragOver={(e) => {
        e.preventDefault();
        setDragging(true);
      }}
      onDragLeave={(e) => {
        if (e.currentTarget === e.target) setDragging(false);
      }}
      onDrop={(e) => {
        e.preventDefault();
        setDragging(false);
        void handleUploadList(e.dataTransfer?.files || null);
      }}
    >
      <section class="card">
        <div class="card-head">
          <div class="card-title">
            <IconFolder size={16} />
            <h2>{t.fmTitle}</h2>
          </div>
          <span class="muted small">{t.fmItemCount(visibleEntries.length)}</span>
        </div>

        <div class="seg-row seg-2">
          <button
            type="button"
            class={`seg-btn${useSd ? ' active' : ''}`}
            disabled={!sdAvailable}
            onClick={() => {
              if (!sdAvailable) return;
              setUseSd(true);
              setDir('/');
            }}
          >
            {t.fmStorageSd}
            {!sdAvailable ? ` (${t.sdNone})` : ''}
          </button>
          <button
            type="button"
            class={`seg-btn${!useSd ? ' active' : ''}`}
            onClick={() => {
              setUseSd(false);
              setDir('/');
            }}
          >
            {t.fmStorageFlash}
          </button>
        </div>

        {listing && listing.totalBytes > 0 && (
          <div class="space-box">
            <div class="space-head small muted">
              <span>{t.fmSpaceFmt(formatBytes(listing.usedBytes), formatBytes(listing.totalBytes), spacePct)}</span>
            </div>
            <div class="progress-track">
              <div class="progress-fill" style={`width:${spacePct}%`} />
            </div>
          </div>
        )}

        <div class="breadcrumb-bar">
          <button
            type="button"
            class="btn-icon btn-outline"
            disabled={dir === '/' || loading}
            title={t.fmUp}
            onClick={() => setDir(parentDirOf(dir))}
          >
            <IconArrowUp size={14} />
          </button>
          <div class="breadcrumbs mono">
            {breadcrumbs.map((b, idx) => (
              <span key={b.path} class="crumb-seg">
                {idx > 0 && <span class="muted">/</span>}
                <button
                  type="button"
                  class={`crumb-btn${idx === breadcrumbs.length - 1 ? ' active' : ''}`}
                  onClick={() => setDir(b.path)}
                >
                  {idx === 0 ? (useSd ? 'SD:' : 'FS:') : b.label}
                </button>
              </span>
            ))}
          </div>
          <button
            type="button"
            class="btn-icon btn-outline"
            disabled={loading}
            title={t.refresh}
            onClick={() => void loadDir(useSd, dir)}
          >
            <IconRefresh size={14} />
          </button>
        </div>

        <div class="fm-toolbar">
          <button
            type="button"
            class="btn-primary btn-sm"
            disabled={Boolean(uploadState)}
            onClick={() => fileInputRef.current?.click()}
          >
            <IconUpload size={14} />
            <span>{t.fmUploadHere}</span>
          </button>
          <button
            type="button"
            class="btn-outline btn-sm"
            onClick={() => {
              setMkdirName('');
              setMkdirOpen(true);
            }}
          >
            <IconFolderPlus size={14} />
            <span>{t.fmNewFolder}</span>
          </button>
          <select
            class="fm-sort"
            value={sortMode}
            onChange={(e) => setSortMode(e.currentTarget.value as SortMode)}
          >
            <option value="name">{t.fmSortName}</option>
            <option value="size">{t.fmSortSize}</option>
            <option value="type">{t.fmSortType}</option>
          </select>
          <input
            ref={fileInputRef}
            type="file"
            multiple
            class="sr-only"
            onChange={(e) => void handleUploadList((e.currentTarget as HTMLInputElement).files)}
          />
        </div>

        <label class="check-row small muted">
          <input
            type="checkbox"
            checked={autoUtf8}
            onChange={(e) => setAutoUtf8(e.currentTarget.checked)}
          />
          <span>{t.autoUtf8Label}</span>
        </label>

        {uploadState && (
          <div class="upload-bar">
            <div class="small">{t.uploadingIdx(uploadState.cur, uploadState.total, uploadState.pct)}</div>
            <div class="progress-track">
              <div class="progress-fill" style={`width:${uploadState.pct}%`} />
            </div>
          </div>
        )}

        <div class="search-wrap">
          <IconSearch size={15} />
          <input
            type="search"
            value={query}
            placeholder={t.fmSearch}
            onInput={(e) => setQuery(e.currentTarget.value)}
          />
        </div>

        <div class="seg-row seg-4">
          {(
            [
              ['all', t.fmFilterAll],
              ['txt', t.fmFilterBooks],
              ['font', t.fmFilterFonts],
              ['trash', t.fmFilterTrash],
            ] as Array<[TypeFilter, string]>
          ).map(([key, label]) => (
            <button
              key={key}
              type="button"
              class={`seg-btn${filter === key ? ' active' : ''}`}
              onClick={() => setFilter(key)}
            >
              {label}
            </button>
          ))}
        </div>

        {dragging && <div class="drop-banner">{t.fmDropOverlay}</div>}

        {loading && !listing ? (
          <div class="empty-state muted">...</div>
        ) : visibleEntries.length === 0 ? (
          <div class="empty-state muted">
            {(listing?.entries.length ?? 0) === 0 ? t.fmEmptyDir : t.fmNoMatch}
          </div>
        ) : (
          <div class="list">
            {visibleEntries.map((entry) => {
              const busy = busyPath === entry.path;
              const isTxt = !entry.dir && entry.name.toLowerCase().endsWith('.txt');
              const isCurrentFont = entry.font && entry.path.toLowerCase() === activeFont.toLowerCase();
              return (
                <div class="fm-row" key={entry.path}>
                  <div
                    class={`fm-main${entry.dir ? ' clickable' : ''}`}
                    onClick={() => {
                      if (entry.dir) setDir(entry.path);
                    }}
                  >
                    <div class="item-title">
                      {entry.dir ? (
                        <IconFolder size={15} />
                      ) : entry.font ? (
                        <IconType size={15} />
                      ) : isTxt || entry.deleted ? (
                        <IconFileText size={15} />
                      ) : (
                        <IconFile size={15} />
                      )}
                      <span class="truncate">{entry.name}</span>
                    </div>
                    <div class="muted small fm-meta">
                      <span>{entry.dir ? t.fmBadgeDir : formatBytes(entry.size)}</span>
                      {(entry.active || isCurrentFont) && <span class="pill pill-accent">{t.fmBadgeActive}</span>}
                      {entry.font && !isCurrentFont && <span class="pill">{t.fmBadgeFont}</span>}
                      {entry.deleted && <span class="pill pill-warn">{t.fmBadgeDeleted}</span>}
                    </div>
                  </div>

                  <div class="fm-actions">
                    {entry.deleted && (
                      <button
                        type="button"
                        class="btn-sm btn-active"
                        disabled={busy}
                        title={t.fmActRestore}
                        onClick={() => void handleRestore(entry)}
                      >
                        <IconRotateCcw size={13} />
                        <span>{t.fmActRestore}</span>
                      </button>
                    )}
                    {entry.font && !isCurrentFont && (
                      <button
                        type="button"
                        class="btn-sm btn-outline"
                        disabled={busy}
                        title={t.fmActUseFont}
                        onClick={() => void onSelectFont(entry.path)}
                      >
                        <IconCheck size={13} />
                        <span>{t.fontUse}</span>
                      </button>
                    )}
                    {!entry.dir && isPreviewable(entry.name) && (
                      <button
                        type="button"
                        class="btn-icon btn-outline"
                        disabled={busy}
                        title={t.fmActPreview}
                        onClick={() => void handlePreview(entry)}
                      >
                        <IconEye size={14} />
                      </button>
                    )}
                    {!entry.dir && (
                      <button
                        type="button"
                        class="btn-icon btn-outline"
                        disabled={busy}
                        title={t.fmActDownload}
                        onClick={() => void handleDownload(entry)}
                      >
                        <IconDownload size={14} />
                      </button>
                    )}
                    <button
                      type="button"
                      class="btn-icon btn-outline"
                      disabled={busy || entry.active || isCurrentFont}
                      title={t.fmActRename}
                      onClick={() => {
                        setRenameTarget(entry);
                        setRenameInput(entry.name);
                      }}
                    >
                      <IconEdit size={14} />
                    </button>
                    {isTxt && !entry.deleted ? (
                      <>
                        <button
                          type="button"
                          class="btn-icon btn-outline"
                          disabled={busy || entry.active}
                          title={t.fmActDelete}
                          onClick={() => void handleDelete(entry, false)}
                        >
                          <IconTrash size={14} />
                        </button>
                        <button
                          type="button"
                          class="btn-icon btn-danger"
                          disabled={busy || entry.active}
                          title={t.fmActPurge}
                          onClick={() => void handleDelete(entry, true)}
                        >
                          <IconX size={14} />
                        </button>
                      </>
                    ) : (
                      <button
                        type="button"
                        class="btn-icon btn-danger"
                        disabled={busy || entry.active || isCurrentFont}
                        title={t.fmActPurge}
                        onClick={() => void handleDelete(entry, true)}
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

      {mkdirOpen && (
        <div class="modal-backdrop" onClick={() => setMkdirOpen(false)}>
          <div class="modal-card" onClick={(e) => e.stopPropagation()}>
            <div class="card-head">
              <h2>{t.fmMkdirTitle}</h2>
              <button type="button" class="btn-icon btn-outline" onClick={() => setMkdirOpen(false)}>
                <IconX size={14} />
              </button>
            </div>
            <form onSubmit={handleMkdirSubmit}>
              <div class="field">
                <input
                  type="text"
                  maxLength={48}
                  placeholder={t.fmMkdirPlaceholder}
                  value={mkdirName}
                  onInput={(e) => setMkdirName(e.currentTarget.value)}
                  autoFocus
                />
              </div>
              <div class="action-row">
                <button type="button" class="btn-outline" onClick={() => setMkdirOpen(false)}>
                  {t.fmCancel}
                </button>
                <button type="submit" class="btn-primary">
                  {t.fmConfirm}
                </button>
              </div>
            </form>
          </div>
        </div>
      )}

      {renameTarget && (
        <div class="modal-backdrop" onClick={() => setRenameTarget(null)}>
          <div class="modal-card" onClick={(e) => e.stopPropagation()}>
            <div class="card-head">
              <h2>{t.fmRenameTitle}</h2>
              <button type="button" class="btn-icon btn-outline" onClick={() => setRenameTarget(null)}>
                <IconX size={14} />
              </button>
            </div>
            <p class="muted small desc">{t.fmRenameHint}</p>
            <div class="mono small muted desc">{renameTarget.path}</div>
            <form onSubmit={handleRenameSubmit}>
              <div class="field">
                <input
                  type="text"
                  maxLength={90}
                  value={renameInput}
                  onInput={(e) => setRenameInput(e.currentTarget.value)}
                  autoFocus
                />
              </div>
              <div class="action-row">
                <button type="button" class="btn-outline" onClick={() => setRenameTarget(null)}>
                  {t.fmCancel}
                </button>
                <button type="submit" class="btn-primary">
                  {t.fmConfirm}
                </button>
              </div>
            </form>
          </div>
        </div>
      )}

      {preview && (
        <div class="modal-backdrop" onClick={() => setPreview(null)}>
          <div class="modal-card modal-wide" onClick={(e) => e.stopPropagation()}>
            <div class="card-head">
              <h2 class="truncate">{preview.entry.name}</h2>
              <button type="button" class="btn-icon btn-outline" onClick={() => setPreview(null)}>
                <IconX size={14} />
              </button>
            </div>
            {preview.truncated && (
              <div class="muted small desc">{t.fmPreviewTrunc(formatBytes(preview.totalSize))}</div>
            )}
            <pre class="preview-box mono">{preview.text}</pre>
            <div class="action-row">
              <button
                type="button"
                class="btn-outline"
                onClick={() => void handleDownload(preview.entry)}
              >
                <IconDownload size={14} />
                <span>{t.fmActDownload}</span>
              </button>
              <button type="button" class="btn-primary" onClick={() => setPreview(null)}>
                {t.fmConfirm}
              </button>
            </div>
          </div>
        </div>
      )}
    </div>
  );
}

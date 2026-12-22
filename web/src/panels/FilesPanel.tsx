import { useEffect, useRef, useState } from 'preact/hooks';
import {
  ApiError,
  deleteBookState,
  deleteFs,
  downloadFsFile,
  getBookState,
  listFs,
  mkdirFs,
  moveFs,
  uploadFsFile,
} from '../api';
import {
  ArrowDown,
  ArrowLeft,
  ArrowUp,
  ArrowUpDown,
  BookOpen,
  Download,
  FileText,
  Folder,
  FolderPlus,
  HardDrive,
  MoreHorizontal,
  Pencil,
  RefreshCw,
  Search,
  Trash2,
  Upload,
  X,
} from '../components/Icons';
import { IconButton, Modal, ProgressBar } from '../components/Ui';
import type { BookStateResponse, FsEntry } from '../generated/schema';
import type { ExtraMessages, Messages } from '../i18n';
import type { ConfirmState, ToastTone } from '../types';
import { fileBaseName, formatBytes, joinVfsPath } from '../utils/format';

interface FilesPanelProps {
  t: Messages;
  extra: ExtraMessages;
  sdMounted: boolean;
  onToast: (text: string, tone?: ToastTone) => void;
  onConfirm: (dialog: ConfirmState) => void;
}

const ROOTS = ['/books', '/fonts', '/mnt/sd'] as const;
type SortKey = 'name' | 'size';
type SortDir = 'asc' | 'desc';

export function FilesPanel({ t, extra, sdMounted, onToast, onConfirm }: FilesPanelProps) {
  const [dir, setDir] = useState('/books');
  const [entries, setEntries] = useState<FsEntry[]>([]);
  const [loading, setLoading] = useState(false);
  const [query, setQuery] = useState('');
  const [sortBy, setSortBy] = useState<SortKey>('name');
  const [sortDir, setSortDir] = useState<SortDir>('asc');
  const [dragging, setDragging] = useState(false);
  const [uploadPct, setUploadPct] = useState<number | null>(null);
  const [uploadLabel, setUploadLabel] = useState('');

  const [mkdirOpen, setMkdirOpen] = useState(false);
  const [mkdirName, setMkdirName] = useState('');

  const [renameTarget, setRenameTarget] = useState<FsEntry | null>(null);
  const [renameName, setRenameName] = useState('');

  const [bookState, setBookState] = useState<BookStateResponse | null>(null);
  const [actionEntry, setActionEntry] = useState<FsEntry | null>(null);
  const [pathInput, setPathInput] = useState('/books');
  const [pathEditing, setPathEditing] = useState(false);
  const searchRef = useRef<HTMLInputElement>(null);

  async function refresh(target = dir) {
    setLoading(true);
    try {
      const res = await listFs(target);
      setDir(res.path);
      setPathInput(res.path);
      setEntries(res.entries);
    } catch (err) {
      const msg = err instanceof ApiError ? err.code : t.common.actionFail;
      onToast(`${t.common.actionFail} - ${msg}`, 'err');
    } finally {
      setLoading(false);
    }
  }

  useEffect(() => {
    void refresh(dir);
  }, []);

  useEffect(() => {
    const onKey = (ev: KeyboardEvent) => {
      const tag = (ev.target as HTMLElement | null)?.tagName;
      if (ev.key === '/' && tag !== 'INPUT' && tag !== 'TEXTAREA') {
        ev.preventDefault();
        searchRef.current?.focus();
      }
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, []);

  function switchRoot(root: string) {
    setQuery('');
    void refresh(root);
  }

  function toggleSort(key: SortKey) {
    if (sortBy === key) {
      setSortDir((prev) => (prev === 'asc' ? 'desc' : 'asc'));
    } else {
      setSortBy(key);
      setSortDir(key === 'size' ? 'desc' : 'asc');
    }
  }

  function renderSortIcon(key: SortKey) {
    if (sortBy !== key) return <ArrowUpDown size={12} />;
    return sortDir === 'asc' ? <ArrowUp size={12} /> : <ArrowDown size={12} />;
  }

  const rootLabels: Record<(typeof ROOTS)[number], string> = {
    '/books': t.files.rootBooks,
    '/fonts': t.files.rootFonts,
    '/mnt/sd': t.files.rootSd,
  };

  function pathSegments(path: string): Array<{ label: string; path: string }> {
    const root = ROOTS.find((item) => path === item || path.startsWith(`${item}/`));
    if (!root) return [];
    const rest = path.slice(root.length).split('/').filter(Boolean);
    return rest.reduce<Array<{ label: string; path: string }>>(
      (segments, label) => [...segments, { label, path: joinVfsPath(segments.at(-1)?.path ?? root, label) }],
      [{ label: rootLabels[root], path: root }],
    );
  }

  function isAllowedPath(path: string): boolean {
    return ROOTS.some((root) => path === root || path.startsWith(`${root}/`));
  }

  function handlePathSubmit(ev: Event) {
    ev.preventDefault();
    const normalized = `/${pathInput.trim().replace(/^\/+|\/+$/g, '')}`;
    if (!isAllowedPath(normalized)) {
      setPathInput(dir);
      onToast(t.common.actionFail, 'err');
      return;
    }
    setQuery('');
    void refresh(normalized);
  }

  const filtered = entries
    .filter((e) => e.name.toLowerCase().includes(query.trim().toLowerCase()))
    .sort((a, b) => {
      if (a.isDir !== b.isDir) return a.isDir ? -1 : 1;
      const cmp =
        sortBy === 'size'
          ? a.size - b.size || a.name.localeCompare(b.name, undefined, { numeric: true, sensitivity: 'base' })
          : a.name.localeCompare(b.name, undefined, { numeric: true, sensitivity: 'base' });
      return sortDir === 'asc' ? cmp : -cmp;
    });

  async function uploadList(list: File[]) {
    if (list.length === 0) return;
    for (let i = 0; i < list.length; i++) {
      const file = list[i];
      if (file.size === 0) {
        onToast(t.transfer.emptyFile, 'err');
        continue;
      }
      const targetPath = joinVfsPath(dir, file.name);
      setUploadLabel(`${i + 1}/${list.length} - ${file.name}`);
      setUploadPct(0);
      try {
        await uploadFsFile(targetPath, file, file.name, (pct) => setUploadPct(pct));
      } catch (err) {
        const msg = err instanceof ApiError ? err.code : t.transfer.uploadFail;
        onToast(`${t.transfer.uploadFail} - ${msg}`, 'err');
        setUploadPct(null);
        setUploadLabel('');
        return;
      }
    }
    setUploadPct(null);
    setUploadLabel('');
    onToast(t.transfer.uploadOk, 'ok');
    await refresh(dir);
  }

  async function handleUpload(ev: Event) {
    const input = ev.currentTarget as HTMLInputElement;
    const files = input.files;
    if (!files || files.length === 0) return;
    const list = Array.from(files);
    input.value = '';
    await uploadList(list);
  }

  function handleDrop(ev: DragEvent) {
    ev.preventDefault();
    setDragging(false);
    const list = Array.from(ev.dataTransfer?.files ?? []);
    if (list.length > 0) void uploadList(list);
  }

  async function handleMkdir(ev: Event) {
    ev.preventDefault();
    const name = mkdirName.trim();
    if (!name || name.includes('/') || name.includes('\\')) return;
    try {
      await mkdirFs(joinVfsPath(dir, name));
      setMkdirOpen(false);
      setMkdirName('');
      onToast(t.files.mkdirOk, 'ok');
      await refresh(dir);
    } catch {
      onToast(t.files.mkdirFail, 'err');
    }
  }

  async function handleRename(ev: Event) {
    ev.preventDefault();
    if (!renameTarget) return;
    const name = renameName.trim();
    if (!name || name.includes('/') || name.includes('\\')) return;
    try {
      await moveFs(joinVfsPath(dir, renameTarget.name), joinVfsPath(dir, name));
      setRenameTarget(null);
      setRenameName('');
      onToast(t.files.renameOk, 'ok');
      await refresh(dir);
    } catch {
      onToast(t.files.renameFail, 'err');
    }
  }

  async function handleDownload(entry: FsEntry) {
    try {
      const blob = await downloadFsFile(joinVfsPath(dir, entry.name));
      const url = URL.createObjectURL(blob);
      const a = document.createElement('a');
      a.href = url;
      a.download = entry.name;
      a.click();
      URL.revokeObjectURL(url);
    } catch {
      onToast(t.files.downloadFail, 'err');
    }
  }

  function handleDelete(entry: FsEntry) {
    const full = joinVfsPath(dir, entry.name);
    onConfirm({
      title: entry.isDir ? t.files.cfmRmdirTitle : t.files.cfmPurgeTitle,
      message: entry.isDir ? t.files.cfmRmdir(entry.name) : t.files.cfmPurge(entry.name),
      danger: true,
      onConfirm: async () => {
        try {
          await deleteFs(full);
          onToast(t.files.purged, 'ok');
          await refresh(dir);
        } catch {
          onToast(t.files.delFail, 'err');
        }
      },
    });
  }

  async function handleInspectBook(entry: FsEntry) {
    const full = joinVfsPath(dir, entry.name);
    try {
      const st = await getBookState(full);
      setBookState(st);
    } catch (err) {
      if (err instanceof ApiError && err.status === 404) {
        onToast(t.files.bookNoState, 'info');
      } else {
        onToast(t.common.actionFail, 'err');
      }
    }
  }

  function handleResetBookState(state: BookStateResponse) {
    const name = fileBaseName(state.path);
    onConfirm({
      title: t.library.resetProgress,
      message: t.library.resetProgressCfm(name),
      danger: true,
      onConfirm: async () => {
        try {
          await deleteBookState(state.path);
          setBookState(null);
          onToast(t.library.progressResetOk, 'ok');
        } catch {
          onToast(t.common.actionFail, 'err');
        }
      },
    });
  }

  function openRename(entry: FsEntry) {
    setRenameTarget(entry);
    setRenameName(entry.name);
  }

  return (
    <div
      className={`card${dragging ? ' drop-active' : ''}`}
      onDragOver={(e) => {
        e.preventDefault();
        setDragging(true);
      }}
      onDragLeave={() => setDragging(false)}
      onDrop={handleDrop}
    >
      <div className="toolbar">
        <div className="path-navigation">
          <div className="path-tabs">
            {ROOTS.map((root) => {
              const disabled = root === '/mnt/sd' && !sdMounted;
              const active = dir === root || dir.startsWith(`${root}/`);
              return (
                <button
                  key={root}
                  type="button"
                  className={`path-tab${active ? ' active' : ''}`}
                  disabled={disabled}
                  title={disabled ? t.files.sdUnavailable : root}
                  onClick={() => switchRoot(root)}
                >
                  <HardDrive size={13} />
                  {rootLabels[root]}
                </button>
              );
            })}
          </div>
          <div className="breadcrumb-row">
            {pathEditing ? (
              <form
                className="path-input"
                onSubmit={(ev) => {
                  handlePathSubmit(ev);
                  setPathEditing(false);
                }}
              >
                <ArrowLeft size={14} aria-hidden="true" />
                <input
                  aria-label={dir}
                  value={pathInput}
                  spellcheck={false}
                  onInput={(e) => setPathInput(e.currentTarget.value)}
                  onFocus={(e) => e.currentTarget.select()}
                  onBlur={() => setPathEditing(false)}
                  autoFocus
                />
              </form>
            ) : (
              <>
                <div className="breadcrumbs" aria-label={dir}>
                  {pathSegments(dir).map((segment, index, segments) => (
                    <span className="breadcrumb-item" key={segment.path}>
                      {index > 0 && <span className="breadcrumb-separator">/</span>}
                      <button
                        type="button"
                        className={index === segments.length - 1 ? 'current' : ''}
                        onClick={() => switchRoot(segment.path)}
                      >
                        {segment.label}
                      </button>
                    </span>
                  ))}
                </div>
                <IconButton label={dir} onClick={() => setPathEditing(true)}>
                  <Pencil size={13} />
                </IconButton>
              </>
            )}
          </div>
        </div>

        <div className="section-bar-actions">
          <label className="button primary" style={{ cursor: 'pointer' }}>
            <Upload size={14} />
            {t.files.uploadHere}
            <input type="file" multiple hidden onChange={handleUpload} />
          </label>
          <IconButton label={t.files.newFolder} onClick={() => setMkdirOpen(true)}>
            <FolderPlus size={16} />
          </IconButton>
          <IconButton label={t.common.refresh} onClick={() => void refresh(dir)} disabled={loading}>
            <RefreshCw size={15} />
          </IconButton>
        </div>
      </div>

      {dragging && <div className="drop-banner">{t.files.dropOverlay}</div>}

      {uploadPct !== null && (
        <div className="card-pad" style={{ borderBottom: '1px solid var(--line-soft)' }}>
          <div className="section-bar" style={{ marginBottom: '8px', fontSize: '12px' }}>
            <span>{uploadLabel}</span>
            <strong>{uploadPct}%</strong>
          </div>
          <ProgressBar value={uploadPct} />
        </div>
      )}

      <div className="search-box">
        <Search size={14} />
        <input
          ref={searchRef}
          value={query}
          onInput={(e) => setQuery(e.currentTarget.value)}
          placeholder={t.files.search}
        />
        {query && (
          <IconButton label={t.aria.clearSearch} onClick={() => setQuery('')}>
            <X size={14} />
          </IconButton>
        )}
      </div>

      <div className="file-head">
        <button
          type="button"
          className={`sort-button${sortBy === 'name' ? ' active' : ''}`}
          aria-label={`${t.files.sortName} - ${sortDir === 'asc' ? extra.sortAsc : extra.sortDesc}`}
          onClick={() => toggleSort('name')}
        >
          <span>{t.files.sortName}</span>
          {renderSortIcon('name')}
        </button>
        <button
          type="button"
          className={`sort-button${sortBy === 'size' ? ' active' : ''}`}
          aria-label={`${t.files.sortSize} - ${sortDir === 'asc' ? extra.sortAsc : extra.sortDesc}`}
          onClick={() => toggleSort('size')}
        >
          <span>{t.files.sortSize}</span>
          {renderSortIcon('size')}
        </button>
        <span />
      </div>

      {filtered.length === 0 ? (
        <div className="empty-state">
          {loading ? t.common.loading : query ? t.files.noMatch : t.files.emptyDir}
        </div>
      ) : (
        filtered.map((entry) => {
          const isTxt = !entry.isDir && entry.name.toLowerCase().endsWith('.txt');
          const sizeLabel = entry.isDir ? t.files.badgeDir : formatBytes(entry.size);
          return (
            <div className="file-row" key={entry.name}>
              <button
                type="button"
                className="file-name"
                onClick={() =>
                  entry.isDir
                    ? void refresh(joinVfsPath(dir, entry.name))
                    : void handleDownload(entry)
                }
              >
                {entry.isDir ? <Folder size={16} /> : <FileText size={16} />}
                <span className="file-name-body">
                  <span className="file-name-text">{entry.name}</span>
                  <small className="file-meta">{sizeLabel}</small>
                </span>
              </button>
              <span className="file-size">{sizeLabel}</span>
              <div className="row-actions row-actions-desktop">
                {isTxt && (
                  <IconButton
                    label={t.library.manageBookmarks}
                    onClick={() => void handleInspectBook(entry)}
                  >
                    <BookOpen size={15} />
                  </IconButton>
                )}
                {!entry.isDir && (
                  <IconButton
                    label={t.files.actDownload}
                    onClick={() => void handleDownload(entry)}
                  >
                    <Download size={15} />
                  </IconButton>
                )}
                <IconButton label={t.files.actRename} onClick={() => openRename(entry)}>
                  <Pencil size={15} />
                </IconButton>
                <IconButton label={t.files.actPurge} danger onClick={() => handleDelete(entry)}>
                  <Trash2 size={15} />
                </IconButton>
              </div>
              <div className="row-actions row-actions-mobile">
                <IconButton
                  label={`${extra.moreActions} - ${entry.name}`}
                  onClick={() => setActionEntry(entry)}
                >
                  <MoreHorizontal size={17} />
                </IconButton>
              </div>
            </div>
          );
        })
      )}

      <div className="table-foot">
        <span>{dir}</span>
        <span>{t.files.itemCount(filtered.length)}</span>
      </div>

      {actionEntry && (
        <Modal
          title={actionEntry.name}
          closeLabel={t.common.close}
          onClose={() => setActionEntry(null)}
        >
          <div className="action-sheet-list">
            {!actionEntry.isDir && actionEntry.name.toLowerCase().endsWith('.txt') && (
              <button
                type="button"
                className="action-sheet-item"
                onClick={() => {
                  const target = actionEntry;
                  setActionEntry(null);
                  void handleInspectBook(target);
                }}
              >
                <BookOpen size={16} />
                <span>{t.library.manageBookmarks}</span>
              </button>
            )}
            {!actionEntry.isDir && (
              <button
                type="button"
                className="action-sheet-item"
                onClick={() => {
                  const target = actionEntry;
                  setActionEntry(null);
                  void handleDownload(target);
                }}
              >
                <Download size={16} />
                <span>{t.files.actDownload}</span>
              </button>
            )}
            <button
              type="button"
              className="action-sheet-item"
              onClick={() => {
                const target = actionEntry;
                setActionEntry(null);
                openRename(target);
              }}
            >
              <Pencil size={16} />
              <span>{t.files.actRename}</span>
            </button>
            <button
              type="button"
              className="action-sheet-item danger"
              onClick={() => {
                const target = actionEntry;
                setActionEntry(null);
                handleDelete(target);
              }}
            >
              <Trash2 size={16} />
              <span>{t.files.actPurge}</span>
            </button>
          </div>
        </Modal>
      )}

      {mkdirOpen && (
        <Modal title={t.files.mkdirTitle} closeLabel={t.common.close} onClose={() => setMkdirOpen(false)}>
          <form onSubmit={handleMkdir}>
            <div className="modal-body">
              <p className="pin-hint">{t.files.mkdirHint}</p>
              <input
                className="input"
                placeholder={t.files.mkdirPlaceholder}
                value={mkdirName}
                onInput={(e) => setMkdirName(e.currentTarget.value)}
                autoFocus
              />
            </div>
            <div className="card-foot">
              <button
                type="button"
                className="button secondary"
                onClick={() => setMkdirOpen(false)}
              >
                {t.common.cancel}
              </button>
              <button type="submit" className="button primary">
                {t.common.confirm}
              </button>
            </div>
          </form>
        </Modal>
      )}

      {renameTarget && (
        <Modal
          title={t.files.renameTitle}
          closeLabel={t.common.close}
          onClose={() => setRenameTarget(null)}
        >
          <form onSubmit={handleRename}>
            <div className="modal-body">
              <p className="pin-hint">{t.files.renameHint}</p>
              <input
                className="input"
                value={renameName}
                onInput={(e) => setRenameName(e.currentTarget.value)}
                autoFocus
              />
            </div>
            <div className="card-foot">
              <button
                type="button"
                className="button secondary"
                onClick={() => setRenameTarget(null)}
              >
                {t.common.cancel}
              </button>
              <button type="submit" className="button primary">
                {t.common.save}
              </button>
            </div>
          </form>
        </Modal>
      )}

      {bookState && (
        <Modal
          title={fileBaseName(bookState.path)}
          closeLabel={t.common.close}
          onClose={() => setBookState(null)}
        >
          <div className="detail-grid">
            <div>
              <span>{t.files.sortSize}</span>
              <strong>{formatBytes(bookState.fileSize)}</strong>
            </div>
            <div>
              <span>{t.files.bookProgress}</span>
              <strong>
                {bookState.fileSize > 0
                  ? `${Math.min(100, Math.round((bookState.resumeOffset / bookState.fileSize) * 100))}%`
                  : '0%'}
              </strong>
            </div>
            <div>
              <span>{t.library.bookmarksTitle}</span>
              <strong>{bookState.bookmarks.length}</strong>
            </div>
          </div>
          <div className="card-foot">
            <button
              type="button"
              className="button danger"
              onClick={() => handleResetBookState(bookState)}
            >
              <Trash2 size={14} />
              {t.library.resetProgress}
            </button>
            <button
              type="button"
              className="button secondary"
              onClick={() => setBookState(null)}
            >
              {t.common.close}
            </button>
          </div>
        </Modal>
      )}
    </div>
  );
}

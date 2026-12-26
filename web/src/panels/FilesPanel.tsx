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
  ICON_SIZE,
} from '../components/Icons';
import { Button, FileButton, IconButton } from '../components/ui/Button';
import { CardFoot } from '../components/ui/Card';
import { EmptyState, ProgressBar, StatGrid } from '../components/ui/Feedback';
import { Dialog } from '../components/ui/Overlay';
import { Segmented, type TabItem } from '../components/ui/Tabs';
import {
  VFS_POLICY,
  type BookStateResponse,
  type FsEntry,
  type PartitionInfo,
} from '../generated/schema';
import type { Messages } from '../i18n';
import type { ConfirmState, ToastTone } from '../types';
import { fileBaseName, formatBytes, isSdPartitionPath, joinVfsPath } from '../utils/format';
import { apiErrorText } from '../utils/errors';

interface FilesPanelProps {
  t: Messages;
  partitions: PartitionInfo[];
  onToast: (text: string, tone?: ToastTone) => void;
  onConfirm: (dialog: ConfirmState) => void;
}

const BASE_ROOTS = VFS_POLICY.userRoots;
type SortKey = 'name' | 'size';
type SortDir = 'asc' | 'desc';

export function FilesPanel({ t, partitions, onToast, onConfirm }: FilesPanelProps) {
  const mountedPartitions = partitions
    .filter((p) => p.state === 'mounted')
    .sort((a, b) => a.number - b.number);
  const roots: string[] = [...BASE_ROOTS, ...mountedPartitions.map((p) => p.path)];
  const [dir, setDir] = useState<string>(BASE_ROOTS[0]);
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
  const [mutating, setMutating] = useState(false);

  const [bookState, setBookState] = useState<BookStateResponse | null>(null);
  const [actionEntry, setActionEntry] = useState<FsEntry | null>(null);
  const [pathInput, setPathInput] = useState<string>(BASE_ROOTS[0]);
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
      onToast(apiErrorText(t, err, t.files.loadFail), 'err');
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
    if (sortBy !== key) return <ArrowUpDown size={ICON_SIZE.xs} />;
    return sortDir === 'asc' ? <ArrowUp size={ICON_SIZE.xs} /> : <ArrowDown size={ICON_SIZE.xs} />;
  }

  function rootLabel(root: string): string {
    if (root === '/books') return t.files.rootBooks;
    if (root === '/fonts') return t.files.rootFonts;
    const p = mountedPartitions.find((item) => item.path === root);
    if (!p) return root;
    return p.label
      ? `${t.files.rootSd} ${p.number} - ${p.label}`
      : `${t.files.rootSd} ${p.number}`;
  }

  function pathSegments(path: string): Array<{ label: string; path: string }> {
    const root = roots.find((item) => path === item || path.startsWith(`${item}/`));
    if (!root) return [];
    const rest = path.slice(root.length).split('/').filter(Boolean);
    return rest.reduce<Array<{ label: string; path: string }>>(
      (segments, label) => [
        ...segments,
        { label, path: joinVfsPath(segments.at(-1)?.path ?? root, label) },
      ],
      [{ label: rootLabel(root), path: root }],
    );
  }

  function isAllowedPath(path: string): boolean {
    return roots.some((root) => path === root || path.startsWith(`${root}/`));
  }

  function handlePathSubmit(ev: Event) {
    ev.preventDefault();
    const normalized = `/${pathInput.trim().replace(/^\/+|\/+$/g, '')}`;
    if (!isAllowedPath(normalized)) {
      setPathInput(dir);
      onToast(t.files.invalidPath, 'err');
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
          ? a.size - b.size ||
            a.name.localeCompare(b.name, undefined, { numeric: true, sensitivity: 'base' })
          : a.name.localeCompare(b.name, undefined, { numeric: true, sensitivity: 'base' });
      return sortDir === 'asc' ? cmp : -cmp;
    });

  async function uploadList(list: File[]) {
    if (list.length === 0) return;
    let succeeded = 0;
    let attempted = 0;
    for (let i = 0; i < list.length; i++) {
      const file = list[i];
      if (file.size === 0) {
        onToast(`${file.name}: ${t.transfer.emptyFile}`, 'err');
        continue;
      }
      attempted = i + 1;
      const targetPath = joinVfsPath(dir, file.name);
      setUploadLabel(t.transfer.uploadingProgress(i + 1, list.length, file.name));
      setUploadPct(0);
      try {
        await uploadFsFile(targetPath, file, file.name, (pct) => setUploadPct(pct));
        succeeded += 1;
      } catch (err) {
        onToast(`${file.name}: ${apiErrorText(t, err, t.transfer.uploadFail)}`, 'err');
        setUploadPct(null);
        setUploadLabel('');
        onToast(t.transfer.uploadPartial(succeeded, list.length), succeeded > 0 ? 'info' : 'err');
        await refresh(dir);
        return;
      }
    }
    setUploadPct(null);
    setUploadLabel('');
    if (succeeded > 0) {
      onToast(
        list.length === 1
          ? t.transfer.uploadOk
          : t.transfer.uploadPartial(succeeded, attempted),
        'ok',
      );
    }
    await refresh(dir);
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
    setMutating(true);
    try {
      await mkdirFs(joinVfsPath(dir, name));
      setMkdirOpen(false);
      setMkdirName('');
      onToast(t.files.mkdirOk, 'ok');
      await refresh(dir);
    } catch (err) {
      onToast(apiErrorText(t, err, t.files.mkdirFail), 'err');
    } finally {
      setMutating(false);
    }
  }

  async function handleRename(ev: Event) {
    ev.preventDefault();
    if (!renameTarget) return;
    const name = renameName.trim();
    if (!name || name.includes('\\')) return;
    const from = joinVfsPath(dir, renameTarget.name);
    const to = name.startsWith('/') ? name : joinVfsPath(dir, name);
    setMutating(true);
    try {
      await moveFs(from, to);
      setRenameTarget(null);
      setRenameName('');
      onToast(t.files.renameOk, 'ok');
      await refresh(dir);
    } catch (err) {
      onToast(apiErrorText(t, err, t.files.renameFail), 'err');
    } finally {
      setMutating(false);
    }
  }

  async function handleDownload(entry: FsEntry) {
    setMutating(true);
    onToast(t.files.downloading(entry.name), 'info');
    try {
      const blob = await downloadFsFile(joinVfsPath(dir, entry.name));
      const url = URL.createObjectURL(blob);
      const a = document.createElement('a');
      a.href = url;
      a.download = entry.name;
      a.click();
      URL.revokeObjectURL(url);
    } catch (err) {
      onToast(apiErrorText(t, err, t.files.downloadFail), 'err');
    } finally {
      setMutating(false);
    }
  }

  function handleDelete(entry: FsEntry) {
    const full = joinVfsPath(dir, entry.name);
    onConfirm({
      title: entry.isDir ? t.files.cfmRmdirTitle : t.files.cfmPurgeTitle,
      message: entry.isDir ? t.files.cfmRmdir(entry.name) : t.files.cfmPurge(entry.name),
      danger: true,
      busyLabel: t.files.deleting,
      onConfirm: async () => {
        try {
          await deleteFs(full);
          onToast(t.files.purged, 'ok');
          await refresh(dir);
        } catch (err) {
          onToast(apiErrorText(t, err, t.files.delFail), 'err');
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
        onToast(apiErrorText(t, err, t.common.actionFail), 'err');
      }
    }
  }

  function handleResetBookState(state: BookStateResponse) {
    const name = fileBaseName(state.path);
    onConfirm({
      title: t.library.resetProgress,
      message: t.library.resetProgressCfm(name),
      danger: true,
      busyLabel: t.files.deleting,
      onConfirm: async () => {
        try {
          await deleteBookState(state.path);
          setBookState(null);
          onToast(t.library.progressResetOk, 'ok');
        } catch (err) {
          onToast(apiErrorText(t, err, t.common.actionFail), 'err');
        }
      },
    });
  }

  function openRename(entry: FsEntry) {
    setRenameTarget(entry);
    setRenameName(entry.name);
  }

  const activeRoot = roots.find((root) => dir === root || dir.startsWith(`${root}/`)) ?? roots[0];
  const segments = pathSegments(dir);

  const rootItems: TabItem<string>[] = roots.map((root) => {
    return {
      id: root,
      label: rootLabel(root),
      icon: isSdPartitionPath(root) ? <HardDrive size={ICON_SIZE.sm} /> : <Folder size={ICON_SIZE.sm} />,
      title: root,
    };
  });

  return (
    <div
      class="card files-zone"
      onDragOver={(e) => {
        e.preventDefault();
        setDragging(true);
      }}
      onDragLeave={() => setDragging(false)}
      onDrop={handleDrop}
    >
      <div class="files-toolbar">
        <div class="files-row">
          <div class="files-location">
            <Segmented
              items={rootItems}
              value={activeRoot}
              onChange={switchRoot}
              label={t.files.title}
            />
            {pathEditing ? (
              <form
                class="path-edit"
                onSubmit={(ev) => {
                  handlePathSubmit(ev);
                  setPathEditing(false);
                }}
              >
                <ArrowLeft size={ICON_SIZE.sm} />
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
                {segments.length > 1 && (
                  <div class="crumbs" aria-label={dir}>
                    {segments.map((segment, index) => (
                      <span key={segment.path}>
                        {index > 0 && <span class="crumb-sep"> / </span>}
                        <button
                          type="button"
                          class="crumb"
                          aria-current={index === segments.length - 1 ? 'page' : undefined}
                          onClick={() => switchRoot(segment.path)}
                        >
                          {segment.label}
                        </button>
                      </span>
                    ))}
                  </div>
                )}
                <IconButton label={dir} onClick={() => setPathEditing(true)}>
                  <Pencil size={ICON_SIZE.sm} />
                </IconButton>
              </>
            )}
          </div>

          <div class="files-tools">
            <FileButton
              variant="primary"
              label={t.files.uploadHere}
              multiple
              onFiles={(files) => void uploadList(files)}
            >
              <Upload size={ICON_SIZE.sm} />
            </FileButton>
            <IconButton label={t.files.newFolder} onClick={() => setMkdirOpen(true)}>
              <FolderPlus size={ICON_SIZE.md} />
            </IconButton>
            <IconButton
              label={t.common.refresh}
              onClick={() => void refresh(dir)}
              disabled={loading}
            >
              <RefreshCw size={ICON_SIZE.md} />
            </IconButton>
          </div>
        </div>

        <div class="files-row">
          <div class="search-field">
            <Search size={ICON_SIZE.sm} />
            <input
              ref={searchRef}
              value={query}
              onInput={(e) => setQuery(e.currentTarget.value)}
              placeholder={t.files.search}
              aria-label={t.files.search}
            />
            {query && (
              <IconButton label={t.aria.clearSearch} onClick={() => setQuery('')}>
                <X size={ICON_SIZE.sm} />
              </IconButton>
            )}
          </div>
        </div>
      </div>

      {dragging && <div class="drop-overlay">{t.files.dropOverlay}</div>}

      {uploadPct !== null && (
        <div class="upload-panel" role="status">
          <ProgressBar value={uploadPct} label={uploadLabel || t.transfer.uploading} />
        </div>
      )}

      <div class="row row--head">
        <button
          type="button"
          class="row-sort"
          data-active={sortBy === 'name'}
          aria-label={`${t.files.sortName} - ${sortDir === 'asc' ? t.files.sortAsc : t.files.sortDesc}`}
          onClick={() => toggleSort('name')}
        >
          <span>{t.files.sortName}</span>
          {renderSortIcon('name')}
        </button>
        <button
          type="button"
          class="row-sort row-sort--end row-sort--size"
          data-active={sortBy === 'size'}
          aria-label={`${t.files.sortSize} - ${sortDir === 'asc' ? t.files.sortAsc : t.files.sortDesc}`}
          onClick={() => toggleSort('size')}
        >
          <span>{t.files.sortSize}</span>
          {renderSortIcon('size')}
        </button>
        <span />
      </div>

      {filtered.length === 0 ? (
        <EmptyState
          icon={<Folder size={ICON_SIZE.lg} />}
          title={loading ? t.files.readingDir : query ? t.files.noMatch : t.files.emptyDir}
        />
      ) : (
        <div class="rows">
          {filtered.map((entry) => {
            const isTxt = !entry.isDir && entry.name.toLowerCase().endsWith('.txt');
            const sizeLabel = entry.isDir ? t.files.badgeDir : formatBytes(entry.size);
            return (
              <div class="row" key={entry.name}>
                <button
                  type="button"
                  class="row-name"
                  onClick={() =>
                    entry.isDir
                      ? void refresh(joinVfsPath(dir, entry.name))
                      : void handleDownload(entry)
                  }
                >
                  {entry.isDir ? (
                    <Folder size={ICON_SIZE.md} class="row-icon" />
                  ) : (
                    <FileText size={ICON_SIZE.md} class="row-icon--muted" />
                  )}
                  <span class="row-body">
                    <span class="row-title">{entry.name}</span>
                    <span class="row-meta">{sizeLabel}</span>
                  </span>
                </button>
                <span class="row-size">{sizeLabel}</span>
                <div class="row-actions">
                  {isTxt && (
                    <IconButton
                      label={t.library.manageBookmarks}
                      onClick={() => void handleInspectBook(entry)}
                    >
                      <BookOpen size={ICON_SIZE.md} />
                    </IconButton>
                  )}
                  {!entry.isDir && (
                    <IconButton
                      label={t.files.actDownload}
                      onClick={() => void handleDownload(entry)}
                    >
                      <Download size={ICON_SIZE.md} />
                    </IconButton>
                  )}
                  <IconButton label={t.files.actRename} onClick={() => openRename(entry)}>
                    <Pencil size={ICON_SIZE.md} />
                  </IconButton>
                  <IconButton label={t.files.actPurge} danger onClick={() => handleDelete(entry)}>
                    <Trash2 size={ICON_SIZE.md} />
                  </IconButton>
                </div>
                <div class="row-actions row-actions--mobile">
                  <IconButton
                    label={`${t.files.moreActions} - ${entry.name}`}
                    onClick={() => setActionEntry(entry)}
                  >
                    <MoreHorizontal size={ICON_SIZE.md} />
                  </IconButton>
                </div>
              </div>
            );
          })}
        </div>
      )}

      <CardFoot>
        <span class="mono muted push">{dir}</span>
        <span class="muted">{t.files.itemCount(filtered.length)}</span>
      </CardFoot>

      {actionEntry && (
        <Dialog
          title={actionEntry.name}
          closeLabel={t.common.close}
          onClose={() => setActionEntry(null)}
        >
          <div class="sheet-list">
            {!actionEntry.isDir && actionEntry.name.toLowerCase().endsWith('.txt') && (
              <button
                type="button"
                class="sheet-item"
                onClick={() => {
                  const target = actionEntry;
                  setActionEntry(null);
                  void handleInspectBook(target);
                }}
              >
                <BookOpen size={ICON_SIZE.md} />
                <span>{t.library.manageBookmarks}</span>
              </button>
            )}
            {!actionEntry.isDir && (
              <button
                type="button"
                class="sheet-item"
                onClick={() => {
                  const target = actionEntry;
                  setActionEntry(null);
                  void handleDownload(target);
                }}
              >
                <Download size={ICON_SIZE.md} />
                <span>{t.files.actDownload}</span>
              </button>
            )}
            <button
              type="button"
              class="sheet-item"
              onClick={() => {
                const target = actionEntry;
                setActionEntry(null);
                openRename(target);
              }}
            >
              <Pencil size={ICON_SIZE.md} />
              <span>{t.files.actRename}</span>
            </button>
            <button
              type="button"
              class="sheet-item sheet-item--danger"
              onClick={() => {
                const target = actionEntry;
                setActionEntry(null);
                handleDelete(target);
              }}
            >
              <Trash2 size={ICON_SIZE.md} />
              <span>{t.files.actPurge}</span>
            </button>
          </div>
        </Dialog>
      )}

      {mkdirOpen && (
        <Dialog
          title={t.files.mkdirTitle}
          closeLabel={t.common.close}
          onClose={() => setMkdirOpen(false)}
          footer={
            <>
              <Button onClick={() => setMkdirOpen(false)} disabled={mutating}>{t.common.cancel}</Button>
              <Button type="submit" form="files-mkdir-form" variant="primary" disabled={mutating}>
                {mutating ? t.files.creatingDir : t.common.confirm}
              </Button>
            </>
          }
        >
          <form id="files-mkdir-form" class="field" onSubmit={handleMkdir}>
            <p class="field-hint">{t.files.mkdirHint}</p>
            <input
              class="input"
              placeholder={t.files.mkdirPlaceholder}
              value={mkdirName}
              onInput={(e) => setMkdirName(e.currentTarget.value)}
              autoFocus
            />
          </form>
        </Dialog>
      )}

      {renameTarget && (
        <Dialog
          title={t.files.renameTitle}
          closeLabel={t.common.close}
          onClose={() => setRenameTarget(null)}
          footer={
            <>
              <Button onClick={() => setRenameTarget(null)} disabled={mutating}>{t.common.cancel}</Button>
              <Button type="submit" form="files-rename-form" variant="primary" disabled={mutating}>
                {mutating ? t.files.renamingBtn : t.common.save}
              </Button>
            </>
          }
        >
          <form id="files-rename-form" class="field" onSubmit={handleRename}>
            <p class="field-hint">{t.files.renameHint}</p>
            <input
              class="input"
              value={renameName}
              onInput={(e) => setRenameName(e.currentTarget.value)}
              autoFocus
            />
          </form>
        </Dialog>
      )}

      {bookState && (
        <Dialog
          title={fileBaseName(bookState.path)}
          closeLabel={t.common.close}
          onClose={() => setBookState(null)}
          footer={
            <>
              <Button
                variant="danger"
                class="push"
                onClick={() => handleResetBookState(bookState)}
              >
                <Trash2 size={ICON_SIZE.sm} />
                {t.library.resetProgress}
              </Button>
              <Button onClick={() => setBookState(null)}>{t.common.close}</Button>
            </>
          }
        >
          <StatGrid
            items={[
              { label: t.files.sortSize, value: formatBytes(bookState.fileSize) },
              {
                label: t.files.bookProgress,
                value:
                  bookState.fileSize > 0
                    ? `${Math.min(100, Math.round((bookState.resumeOffset / bookState.fileSize) * 100))}%`
                    : '0%',
              },
              { label: t.library.bookmarksTitle, value: bookState.bookmarks.length },
            ]}
          />
        </Dialog>
      )}
    </div>
  );
}

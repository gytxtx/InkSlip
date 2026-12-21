import { useTextReview } from './TextReview';
import { useCallback, useEffect, useMemo, useRef, useState } from 'preact/hooks';
import {
  AuthRequiredError,
  deleteBook,
  deleteBookBookmark,
  deleteFsItem,
  downloadFsFile,
  fetchBookBookmarks,
  fetchBooks,
  previewFsFile,
  resetBookProgress,
  restoreBook,
  uploadBookFile,
} from '../api';
import type { Messages } from '../i18n';
import { formatBytes } from '../i18n';
import type { BookBookmarksResult, BookItem, ConfirmOptions, FontItem } from '../types';
import { uploadFilesSequential, utf8ByteLength } from '../utils/browser';
import {
  IconBookmark,
  IconBookOpen,
  IconCheck,
  IconDownload,
  IconEye,
  IconFileText,
  IconRefresh,
  IconRotateCcw,
  IconTrash,
  IconType,
  IconUpload,
} from './Icons';
import {
  InkCheckbox,
  InkSearchInput,
  Modal,
  OverflowMenu,
  TextPreviewModal,
  type MenuAction,
} from './UiPrimitives';

interface LibraryTabProps {
  sdAvailable: boolean;
  t: Messages;
  books: BookItem[];
  booksLoaded: boolean;
  onBooksLoaded: (books: BookItem[]) => void;
  fonts: FontItem[];
  fontsLoaded: boolean;
  onEnsureFonts: () => Promise<void>;
  activeFont: string;
  onSelectFont: (path: string) => Promise<void>;
  onNotify: (msg: string) => void;
  onConfirm: (opts: ConfirmOptions) => Promise<boolean>;
  onChanged: (withFonts?: boolean) => Promise<void>;
}

type LibSection = 'books' | 'fonts';
type BookSubFilter = 'active' | 'trash';

export function LibraryTab({
  sdAvailable,
  t,
  books,
  booksLoaded,
  onBooksLoaded,
  fonts,
  fontsLoaded,
  onEnsureFonts,
  activeFont,
  onSelectFont,
  onNotify,
  onConfirm,
  onChanged,
}: LibraryTabProps) {
  const [section, setSection] = useState<LibSection>('books');
  const [booksLoading, setBooksLoading] = useState(false);
  const [bookFilter, setBookFilter] = useState<BookSubFilter>('active');
  const [query, setQuery] = useState('');
  const [preferSd, setPreferSd] = useState(true);
  const fontToSd = sdAvailable && preferSd;
  const [autoUtf8, setAutoUtf8] = useState(true);
  const review = useTextReview(t);
  const [uploadPct, setUploadPct] = useState<number | null>(null);
  const [busyKey, setBusyKey] = useState<string | null>(null);

  // Modals
  const [bmkTarget, setBmkTarget] = useState<BookItem | null>(null);
  const [bmkData, setBmkData] = useState<BookBookmarksResult | null>(null);
  const [bmkLoading, setBmkLoading] = useState(false);
  const [preview, setPreview] = useState<{
    book: BookItem;
    text: string;
    truncated: boolean;
    totalSize: number;
  } | null>(null);

  const bookInputRef = useRef<HTMLInputElement>(null);
  const fontInputRef = useRef<HTMLInputElement>(null);

  const loadBooks = useCallback(async () => {
    setBooksLoading(true);
    try {
      const list = await fetchBooks();
      onBooksLoaded(list);
    } catch (err) {
      if (!(err instanceof AuthRequiredError)) onNotify(t.errConn);
    } finally {
      setBooksLoading(false);
    }
  }, [onBooksLoaded, onNotify, t.errConn]);

  useEffect(() => {
    if (!booksLoaded) void loadBooks();
  }, [booksLoaded, loadBooks]);

  useEffect(() => {
    if (section === 'fonts' && !fontsLoaded) {
      void onEnsureFonts();
    }
  }, [section, fontsLoaded, onEnsureFonts]);

  const activeBooksCount = useMemo(() => books.filter((b) => !b.deleted).length, [books]);
  const trashBooksCount = useMemo(() => books.filter((b) => Boolean(b.deleted)).length, [books]);

  const visibleBooks = useMemo(() => {
    const q = query.trim().toLowerCase();
    return books
      .filter((b) => (bookFilter === 'trash' ? Boolean(b.deleted) : !b.deleted))
      .filter((b) => !q || b.name.toLowerCase().includes(q) || b.path.toLowerCase().includes(q))
      .sort((a, b) => {
        if (Boolean(a.active) !== Boolean(b.active)) return a.active ? -1 : 1;
        return a.name.localeCompare(b.name);
      });
  }, [books, bookFilter, query]);

  async function handleUploadBooks(list: FileList | null) {
    if (!list || !list.length || uploadPct !== null) return;
    const files = Array.from(list).filter((f) => f.name.toLowerCase().endsWith('.txt'));
    if (!files.length) {
      onNotify(t.pickFile);
      return;
    }
    setUploadPct(0);
    const res = await uploadFilesSequential(
      files,
      (file, onPct) => uploadBookFile(file, onPct),
      { prepare: autoUtf8 ? review.prepare : undefined, onProgress: (_cur, _total, pct) => setUploadPct(pct) },
    );
    setUploadPct(null);
    if (bookInputRef.current) bookInputRef.current.value = '';
    if (res.cancelled || res.unauthorized) return;
    onNotify(
      res.ok
        ? res.transcodedEnc
          ? `${t.uploadOk} | ${t.transcodedNote(res.transcodedEnc)}`
          : t.uploadOk
        : res.conflict
          ? t.conflict
          : t.uploadFail,
    );
    await loadBooks();
    await onChanged(false);
  }

  async function handleUploadFonts(list: FileList | null) {
    if (!list || !list.length || uploadPct !== null) return;
    const files = Array.from(list).filter((f) => f.name.toLowerCase().endsWith('.rfnt'));
    if (!files.length) {
      onNotify(t.pickFile);
      return;
    }
    // The device stores the active path without a medium, and its path buffer includes the NUL.
    const paths = new Set(fonts.map((font) => font.path.toLowerCase()));
    for (const file of files) {
      const path = '/fonts/' + file.name;
      const duplicate = paths.has(path.toLowerCase());
      if (duplicate || utf8ByteLength(path) >= 48) {
        onNotify(duplicate ? t.conflict : t.fontNameTooLong);
        if (fontInputRef.current) fontInputRef.current.value = '';
        return;
      }
      paths.add(path.toLowerCase());
    }
    const res = await uploadFilesSequential(
      files,
      (file, onPct) => uploadBookFile(file, onPct, fontToSd),
      { onProgress: (_cur, _total, pct) => setUploadPct(pct) },
    );
    setUploadPct(null);
    if (fontInputRef.current) fontInputRef.current.value = '';
    if (res.unauthorized) return;
    onNotify(res.ok ? t.fontUploadOk : res.conflict ? t.conflict : t.uploadFail);
    await onChanged(true);
  }

  async function openBookmarks(book: BookItem) {
    setBmkTarget(book);
    setBmkData(null);
    setBmkLoading(true);
    try {
      const res = await fetchBookBookmarks(book.path, book.sd);
      setBmkData(res);
    } catch (err) {
      if (!(err instanceof AuthRequiredError)) onNotify(t.errConn);
      setBmkTarget(null);
    } finally {
      setBmkLoading(false);
    }
  }

  async function handleDeleteOneBookmark(offset: number) {
    if (!bmkTarget) return;
    const ok = await deleteBookBookmark(bmkTarget.path, bmkTarget.sd, offset);
    if (!ok) {
      onNotify(t.libActionFail);
      return;
    }
    onNotify(t.libBmkDeleted);
    const updated = await fetchBookBookmarks(bmkTarget.path, bmkTarget.sd);
    setBmkData(updated);
    await loadBooks();
    await onChanged();
  }

  async function handleClearBookmarks() {
    if (!bmkTarget) return;
    const ok = await deleteBookBookmark(bmkTarget.path, bmkTarget.sd);
    if (!ok) {
      onNotify(t.libActionFail);
      return;
    }
    onNotify(t.libBmkCleared);
    const updated = await fetchBookBookmarks(bmkTarget.path, bmkTarget.sd);
    setBmkData(updated);
    await loadBooks();
    await onChanged();
  }

  async function handleResetProgress() {
    if (!bmkTarget) return;
    const confirmed = await onConfirm({
      title: t.libResetProgress,
      message: t.libResetProgressCfm(bmkTarget.name),
      confirmLabel: t.fmConfirm,
    });
    if (!confirmed) return;
    const ok = await resetBookProgress(bmkTarget.path, bmkTarget.sd);
    if (!ok) {
      onNotify(t.libActionFail);
      return;
    }
    onNotify(t.libProgressResetOk);
    const updated = await fetchBookBookmarks(bmkTarget.path, bmkTarget.sd);
    setBmkData(updated);
    await loadBooks();
    await onChanged();
  }

  async function handleSoftDeleteBook(book: BookItem) {
    if (book.active) {
      onNotify(t.fmInUse);
      return;
    }
    const okConfirm = await onConfirm({
      title: t.fmCfmSoftDelTitle,
      message: t.fmCfmSoftDel(book.name),
      confirmLabel: t.fmActDelete,
    });
    if (!okConfirm) return;
    const key = `${book.sd ? 1 : 0}:${book.path}`;
    setBusyKey(key);
    try {
      const ok = await deleteBook(book.path, book.sd);
      onNotify(ok ? t.deleted : t.delFail);
      if (ok) {
        await loadBooks();
        await onChanged();
      }
    } finally {
      setBusyKey(null);
    }
  }

  async function handleRestoreBook(book: BookItem) {
    const key = `${book.sd ? 1 : 0}:${book.path}`;
    setBusyKey(key);
    try {
      const ok = await restoreBook(book.path, book.sd);
      onNotify(ok ? t.fmRestored : t.fmRestoreFail);
      if (ok) {
        await loadBooks();
        await onChanged();
      }
    } finally {
      setBusyKey(null);
    }
  }

  async function handlePurgeBook(book: BookItem) {
    if (book.active) {
      onNotify(t.fmInUse);
      return;
    }
    const okConfirm = await onConfirm({
      title: t.fmCfmPurgeTitle,
      message: t.fmCfmPurge(book.name),
      confirmLabel: t.fmActPurge,
      danger: true,
    });
    if (!okConfirm) return;
    const key = `${book.sd ? 1 : 0}:${book.path}`;
    setBusyKey(key);
    try {
      const res = await deleteFsItem(book.sd, book.path, true);
      if (res.status === 401) return;
      onNotify(res.ok ? t.fmPurged : res.status === 409 ? t.fmInUse : t.delFail);
      if (res.ok) {
        await loadBooks();
        await onChanged();
      }
    } finally {
      setBusyKey(null);
    }
  }

  async function handlePreviewBook(book: BookItem) {
    const key = `${book.sd ? 1 : 0}:${book.path}`;
    setBusyKey(key);
    try {
      const res = await previewFsFile(book.sd, book.path);
      if (!res.ok) {
        onNotify(t.fmPreviewFail);
        return;
      }
      setPreview({
        book,
        text: res.text,
        truncated: res.truncated,
        totalSize: res.totalSize,
      });
    } finally {
      setBusyKey(null);
    }
  }

  async function handleDownloadBook(book: BookItem) {
    const key = `${book.sd ? 1 : 0}:${book.path}`;
    setBusyKey(key);
    try {
      const ok = await downloadFsFile(book.sd, book.path, book.name);
      if (!ok) onNotify(t.fmDownloadFail);
    } finally {
      setBusyKey(null);
    }
  }

  async function handleSelectFont(path: string) {
    if (busyKey) return;
    setBusyKey(`font:${path}`);
    try {
      await onSelectFont(path);
    } finally {
      setBusyKey(null);
    }
  }

  async function handleDeleteFont(font: FontItem) {
    if (busyKey || font.path === activeFont) return;
    const okConfirm = await onConfirm({
      title: t.fmCfmPurgeTitle,
      message: t.fmCfmPurge(font.name),
      confirmLabel: t.fmActPurge,
      danger: true,
    });
    if (!okConfirm) return;
    setBusyKey(`font:${font.path}`);
    try {
      const res = await deleteFsItem(Boolean(font.sd), font.path, true);
      if (res.status === 401) return;
      onNotify(res.ok ? t.fmPurged : res.status === 409 ? t.fmInUse : t.delFail);
      if (res.ok) await onChanged(true);
    } finally {
      setBusyKey(null);
    }
  }

  return (
    <div class="stack">
      <div class="page-head">
        <h1 class="page-title">{t.libTitle}</h1>
        <div class="page-meta">
          <button
            type="button"
            class="btn-sm btn-outline"
            disabled={booksLoading}
            onClick={() => {
              if (section === 'books') {
                void loadBooks();
                void onChanged(false);
              } else {
                void onChanged(true);
              }
            }}
          >
            <IconRefresh size={13} />
            <span>{t.refresh}</span>
          </button>
        </div>
      </div>

      {/* Primary Section Switch: Bookshelf | Bitmap Fonts */}
      <div class="seg-row seg-2" style="margin-bottom:0;">
        <button
          type="button"
          class={`seg-btn${section === 'books' ? ' active' : ''}`}
          onClick={() => setSection('books')}
        >
          <IconBookOpen size={14} />
          <span>
            {t.libTabBooks} ({activeBooksCount})
          </span>
        </button>
        <button
          type="button"
          class={`seg-btn${section === 'fonts' ? ' active' : ''}`}
          onClick={() => setSection('fonts')}
        >
          <IconType size={14} />
          <span>
            {t.libTabFonts}
            {fontsLoaded ? ` (${fonts.length})` : ''}
          </span>
        </button>
      </div>

      {section === 'books' ? (
        <section class="card">
          <div class="fm-toolbar">
            <div class="seg-row seg-2" style="margin-bottom:0;min-width:190px;">
              <button
                type="button"
                class={`seg-btn${bookFilter === 'active' ? ' active' : ''}`}
                onClick={() => setBookFilter('active')}
              >
                {t.libSubAll} ({activeBooksCount})
              </button>
              <button
                type="button"
                class={`seg-btn${bookFilter === 'trash' ? ' active' : ''}`}
                onClick={() => setBookFilter('trash')}
              >
                {t.libSubTrash} ({trashBooksCount})
              </button>
            </div>
            <button
              type="button"
              class="btn-primary btn-sm"
              style="margin-left:auto;"
              disabled={uploadPct !== null}
              onClick={() => bookInputRef.current?.click()}
            >
              <IconUpload size={13} />
              <span>{uploadPct !== null ? `${t.uploading} ${uploadPct}%` : t.libUploadTxt}</span>
            </button>
            <input
              ref={bookInputRef}
              type="file"
              accept=".txt,text/plain"
              multiple
              class="sr-only"
              onChange={(e) => void handleUploadBooks((e.currentTarget as HTMLInputElement).files)}
            />
          </div>

          <InkCheckbox checked={autoUtf8} label={t.autoUtf8Label} onChange={setAutoUtf8} />

          {uploadPct !== null && (
            <div class="upload-bar">
              <div class="progress-track">
                <div class="progress-fill" style={`width:${uploadPct}%`} />
              </div>
            </div>
          )}

          <InkSearchInput
            value={query}
            placeholder={t.libSearchBooks}
            clearLabel={t.ariaClearSearch}
            onInput={setQuery}
          />

          {booksLoading && books.length === 0 ? (
            <div class="empty-state muted">...</div>
          ) : visibleBooks.length === 0 ? (
            <div class="empty-state muted">
              {bookFilter === 'trash' ? t.libEmptyTrash : t.libEmptyBooks}
            </div>
          ) : (
            <div class="list">
              {visibleBooks.map((book) => {
                const key = `${book.sd ? 1 : 0}:${book.path}`;
                const busy = busyKey === key;
                const pct = book.progressPct ?? 0;
                const bmkCnt = book.bookmarkCount ?? 0;

                const menuItems: MenuAction[] = book.deleted
                  ? [
                      {
                        label: t.fmActPreview,
                        icon: <IconEye size={13} />,
                        onClick: () => void handlePreviewBook(book),
                      },
                      {
                        label: t.fmActDownload,
                        icon: <IconDownload size={13} />,
                        onClick: () => void handleDownloadBook(book),
                      },
                      {
                        label: t.fmActPurge,
                        icon: <IconTrash size={13} />,
                        danger: true,
                        onClick: () => void handlePurgeBook(book),
                      },
                    ]
                  : [
                      {
                        label: t.fmActPreview,
                        icon: <IconEye size={13} />,
                        onClick: () => void handlePreviewBook(book),
                      },
                      {
                        label: t.fmActDownload,
                        icon: <IconDownload size={13} />,
                        onClick: () => void handleDownloadBook(book),
                      },
                      {
                        label: t.fmActDelete,
                        icon: <IconTrash size={13} />,
                        disabled: Boolean(book.active),
                        onClick: () => void handleSoftDeleteBook(book),
                      },
                      {
                        label: t.fmActPurge,
                        icon: <IconTrash size={13} />,
                        danger: true,
                        disabled: Boolean(book.active),
                        onClick: () => void handlePurgeBook(book),
                      },
                    ];

                return (
                  <div class="row-item" key={key}>
                    <div class="row-main">
                      <div class="row-title">
                        <IconFileText size={14} />
                        <span class="truncate">{book.name}</span>
                        {book.active && <span class="pill pill-solid">{t.fmBadgeActive}</span>}
                        {book.deleted && <span class="pill">{t.fmBadgeDeleted}</span>}
                      </div>
                      <div class="row-meta">
                        <span class="pill pill-muted">{book.sd ? 'SD' : 'Flash'}</span>
                        <span class="mono">{formatBytes(book.size)}</span>
                        <span class="mono">{t.bookmarksCount(bmkCnt)}</span>
                      </div>
                      <div class="book-progress-row">
                        <div class="progress-track" style="flex:1;">
                          <div class="progress-fill" style={`width:${pct}%`} />
                        </div>
                        <span class="mono small muted">{pct}%</span>
                      </div>
                    </div>

                    <div class="row-actions">
                      {book.deleted ? (
                        <button
                          type="button"
                          class="btn-sm btn-primary"
                          disabled={busy}
                          onClick={() => void handleRestoreBook(book)}
                        >
                          <IconRotateCcw size={13} />
                          <span>{t.fmActRestore}</span>
                        </button>
                      ) : (
                        <button
                          type="button"
                          class="btn-sm btn-outline"
                          disabled={busy}
                          onClick={() => void openBookmarks(book)}
                        >
                          <IconBookmark size={13} />
                          <span>{t.libManageBmk}</span>
                        </button>
                      )}
                      <OverflowMenu label={t.fmActMore} items={menuItems} disabled={busy} />
                    </div>
                  </div>
                );
              })}
            </div>
          )}
        </section>
      ) : (
        <section class="card">
          <div class="card-head">
            <div class="card-title">
              <IconType size={15} />
              <h2>{t.fontMgr}</h2>
            </div>
          </div>
          <p class="desc">{t.fontDesc}</p>
          <div class="fm-toolbar">
            <span class="muted" style="align-self:center;">{t.fontUploadTarget}</span>
            <div class="seg-row seg-2" role="group" aria-label={t.fontUploadTarget} style="margin-bottom:0;min-width:190px;">
              <button
                type="button"
                class={fontToSd ? 'seg-btn active' : 'seg-btn'}
                aria-pressed={fontToSd}
                disabled={!sdAvailable || uploadPct !== null}
                onClick={() => setPreferSd(true)}
              >
                {t.fmStorageSd}
              </button>
              <button
                type="button"
                class={fontToSd ? 'seg-btn' : 'seg-btn active'}
                aria-pressed={!fontToSd}
                disabled={uploadPct !== null}
                onClick={() => setPreferSd(false)}
              >
                {t.fmStorageFlash}
              </button>
            </div>
            <button
              type="button"
              class="btn-primary btn-sm"
              disabled={uploadPct !== null}
              style="margin-left:auto;"
              onClick={() => fontInputRef.current?.click()}
            >
              <IconUpload size={13} />
              <span>{uploadPct !== null ? `${t.uploading} ${uploadPct}%` : t.fontUploadBtn}</span>
            </button>
            <input
              ref={fontInputRef}
              type="file"
              accept=".rfnt"
              multiple
              class="sr-only"
              onChange={(e) => void handleUploadFonts((e.currentTarget as HTMLInputElement).files)}
            />
          </div>

          {uploadPct !== null && (
            <div class="upload-bar">
              <div class="progress-track">
                <div class="progress-fill" style={`width:${uploadPct}%`} />
              </div>
            </div>
          )}

          {!fontsLoaded && fonts.length === 0 ? (
            <div class="empty-state muted">...</div>
          ) : fonts.length === 0 ? (
            <div class="empty-state muted">{t.noFonts}</div>
          ) : (
            <div class="list">
              {fonts.map((font) => {
                const isBuiltin = Boolean(font.builtin || font.path === '');
                const isActive = isBuiltin ? !activeFont : font.path === activeFont;
                const busy = busyKey === `font:${font.path}`;
                const hasMeta =
                  typeof font.pixelSize === 'number' &&
                  font.pixelSize > 0 &&
                  typeof font.glyphCount === 'number' &&
                  font.glyphCount > 0;
                const displayName = isBuiltin ? t.fontBuiltin : font.name;
                return (
                  <div class="row-item" key={isBuiltin ? 'builtin' : `${font.sd ? '1' : '0'}:${font.path}`}>
                    <div class="row-main">
                      <div class="row-title">
                        <IconType size={14} />
                        <span class="truncate">{displayName}</span>
                        {isActive && <span class="pill pill-solid">{t.fontActive}</span>}
                      </div>
                      <div class="row-meta">
                        <span class="pill pill-muted">
                          {isBuiltin ? t.fontBadgeBuiltin : font.sd === false ? 'Flash' : 'SD'}
                        </span>
                        {font.size > 0 && <span class="mono">{formatBytes(font.size)}</span>}
                        {hasMeta && (
                          <span class="pill">{t.fontMeta(font.pixelSize!, font.glyphCount!)}</span>
                        )}
                        <span class={isBuiltin ? 'truncate muted' : 'mono truncate'}>
                          {isBuiltin ? t.fontBuiltinDesc : font.path}
                        </span>
                      </div>
                    </div>
                    <div class="row-actions">
                      <button
                        type="button"
                        class={isActive ? 'btn-sm btn-active' : 'btn-sm btn-outline'}
                        disabled={busy || isActive}
                        onClick={() => void handleSelectFont(font.path)}
                      >
                        {isActive && <IconCheck size={13} />}
                        <span>{isActive ? t.fontActive : t.fontUse}</span>
                      </button>
                      {!isActive && !isBuiltin && (
                        <OverflowMenu
                          label={t.fmActMore}
                          disabled={busy}
                          items={[
                            {
                              label: t.fmActPurge,
                              icon: <IconTrash size={13} />,
                              danger: true,
                              onClick: () => void handleDeleteFont(font),
                            },
                          ]}
                        />
                      )}
                    </div>
                  </div>
                );
              })}
            </div>
          )}
        </section>
      )}

      {review.dialog}
      {/* Bookmarks & Progress Modal */}
      <Modal
        open={Boolean(bmkTarget)}
        title={t.libBmkTitle}
        onClose={() => setBmkTarget(null)}
      >
        <div class="row-title truncate" style="margin-bottom:6px;">
          {bmkTarget?.name}
        </div>
        {bmkLoading || !bmkData ? (
          <div class="empty-state muted">...</div>
        ) : (
          <div class="stack-sm">
            <div class="card-flat">
              <div class="space-head small">
                <span>{t.libProgressFmt(bmkData.progressPct)}</span>
                <span class="mono muted">
                  {formatBytes(bmkData.resumeOffset)} / {formatBytes(bmkData.size)}
                </span>
              </div>
              <div class="progress-track" style="margin-bottom:10px;">
                <div class="progress-fill" style={`width:${bmkData.progressPct}%`} />
              </div>
              <button
                type="button"
                class="btn-sm btn-outline full"
                disabled={bmkData.resumeOffset === 0}
                onClick={() => void handleResetProgress()}
              >
                <IconRotateCcw size={13} />
                <span>{t.libResetProgress}</span>
              </button>
            </div>

            {bmkData.bookmarks.length === 0 ? (
              <div class="empty-state muted">{t.libBmkEmpty}</div>
            ) : (
              <div class="list">
                {bmkData.bookmarks.map((b, idx) => (
                  <div class="row-item" key={b.offset}>
                    <div class="row-main">
                      <div class="row-title mono">
                        <IconBookmark size={13} />
                        <span>
                          #{idx + 1} | {b.pct}%
                        </span>
                      </div>
                      <div class="row-meta mono">Offset {b.offset} B</div>
                    </div>
                    <button
                      type="button"
                      class="btn-icon btn-danger"
                      title={t.delBtn}
                      onClick={() => void handleDeleteOneBookmark(b.offset)}
                    >
                      <IconTrash size={13} />
                    </button>
                  </div>
                ))}
              </div>
            )}

            {bmkData.bookmarks.length > 0 && (
              <button
                type="button"
                class="btn-danger btn-sm full"
                onClick={() => void handleClearBookmarks()}
              >
                <IconTrash size={13} />
                <span>{t.libBmkClearAll}</span>
              </button>
            )}
          </div>
        )}
      </Modal>

      {/* Text Preview Modal */}
      <TextPreviewModal
        open={Boolean(preview)}
        title={preview?.book.name || ''}
        text={preview?.text || ''}
        truncated={Boolean(preview?.truncated)}
        totalSize={preview?.totalSize || 0}
        truncatedLabel={t.fmPreviewTrunc}
        downloadLabel={t.fmActDownload}
        confirmLabel={t.fmConfirm}
        onDownload={() => preview && void handleDownloadBook(preview.book)}
        onClose={() => setPreview(null)}
      />
    </div>
  );
}

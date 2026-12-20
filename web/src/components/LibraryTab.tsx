import { useCallback, useEffect, useMemo, useRef, useState } from 'preact/hooks';
import {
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
import { maybeConvertTxtToUtf8 } from '../utils/textEncode';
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
  IconX,
} from './Icons';
import { InkCheckbox, InkSearchInput, OverflowMenu, type MenuAction } from './UiPrimitives';

interface LibraryTabProps {
  sdAvailable: boolean;
  t: Messages;
  fonts: FontItem[];
  activeFont: string;
  onSelectFont: (path: string) => Promise<void>;
  onNotify: (msg: string) => void;
  onConfirm: (opts: ConfirmOptions) => Promise<boolean>;
  onChanged: () => Promise<void>;
}

type LibSection = 'books' | 'fonts';
type BookSubFilter = 'active' | 'trash';

export function LibraryTab({
  sdAvailable,
  t,
  fonts,
  activeFont,
  onSelectFont,
  onNotify,
  onConfirm,
  onChanged,
}: LibraryTabProps) {
  const [section, setSection] = useState<LibSection>('books');
  const [books, setBooks] = useState<BookItem[]>([]);
  const [booksLoading, setBooksLoading] = useState(false);
  const [bookFilter, setBookFilter] = useState<BookSubFilter>('active');
  const [query, setQuery] = useState('');
  const [preferSd, setPreferSd] = useState(true);
  const fontToSd = sdAvailable && preferSd;
  const [autoUtf8, setAutoUtf8] = useState(true);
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
      setBooks(list);
    } catch {
      onNotify(t.errConn);
    } finally {
      setBooksLoading(false);
    }
  }, [onNotify, t.errConn]);

  useEffect(() => {
    void loadBooks();
  }, [loadBooks]);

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
    let okAll = true;
    let transcodedEnc = '';
    for (const rawFile of files) {
      let f = rawFile;
      if (autoUtf8) {
        const conv = await maybeConvertTxtToUtf8(rawFile);
        f = conv.file;
        if (conv.converted) transcodedEnc = conv.sourceEncoding;
      }
      setUploadPct(0);
      const res = await uploadBookFile(f, (pct) => setUploadPct(pct));
      if (!res.ok) {
        okAll = false;
        onNotify(res.status === 409 ? t.conflict : t.uploadFail);
        break;
      }
    }
    setUploadPct(null);
    if (bookInputRef.current) bookInputRef.current.value = '';
    if (okAll) {
      onNotify(transcodedEnc ? `${t.uploadOk} | ${t.transcodedNote(transcodedEnc)}` : t.uploadOk);
    }
    await loadBooks();
    await onChanged();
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
      if (duplicate || new TextEncoder().encode(path).length >= 48) {
        onNotify(duplicate ? t.conflict : t.fontNameTooLong);
        if (fontInputRef.current) fontInputRef.current.value = '';
        return;
      }
      paths.add(path.toLowerCase());
    }
    let okAll = true;
    for (const f of files) {
      setUploadPct(0);
      const res = await uploadBookFile(f, (pct) => setUploadPct(pct), fontToSd);
      if (!res.ok) {
        okAll = false;
        onNotify(res.status === 409 ? t.conflict : t.uploadFail);
        break;
      }
    }
    setUploadPct(null);
    if (fontInputRef.current) fontInputRef.current.value = '';
    if (okAll) onNotify(t.fontUploadOk);
    await onChanged();
  }

  async function openBookmarks(book: BookItem) {
    setBmkTarget(book);
    setBmkData(null);
    setBmkLoading(true);
    try {
      const res = await fetchBookBookmarks(book.path, book.sd);
      setBmkData(res);
    } catch {
      onNotify(t.errConn);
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
      onNotify(res.ok ? t.fmPurged : res.status === 409 ? t.fmInUse : t.delFail);
      if (res.ok) await onChanged();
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
              void loadBooks();
              void onChanged();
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
            {t.libTabFonts} ({fonts.length})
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

          {fonts.length === 0 ? (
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

      {/* Bookmarks & Progress Modal */}
      {bmkTarget && (
        <div class="modal-backdrop" role="dialog" aria-modal="true" onClick={() => setBmkTarget(null)}>
          <div class="modal-card" onClick={(e) => e.stopPropagation()}>
            <div class="card-head">
              <h2 class="truncate">{t.libBmkTitle}</h2>
              <button
                type="button"
                class="btn-icon btn-outline"
                onClick={() => setBmkTarget(null)}
              >
                <IconX size={14} />
              </button>
            </div>
            <div class="row-title truncate" style="margin-bottom:6px;">
              {bmkTarget.name}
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
          </div>
        </div>
      )}

      {/* Text Preview Modal */}
      {preview && (
        <div class="modal-backdrop" role="dialog" aria-modal="true" onClick={() => setPreview(null)}>
          <div class="modal-card modal-wide" onClick={(e) => e.stopPropagation()}>
            <div class="card-head">
              <h2 class="truncate">{preview.book.name}</h2>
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
                onClick={() => void handleDownloadBook(preview.book)}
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

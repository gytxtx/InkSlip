import { useEffect, useRef, useState } from 'preact/hooks';
import { deleteSleepWallpaper, fetchSleepNote, saveSleepNote, uploadSleepWallpaper } from '../api';
import type { Messages } from '../i18n';
import type { ScreenSnapshot, SleepNoteData } from '../types';
import {
  type DitherMode,
  EPD_H,
  EPD_W,
  ditherLuminanceToEpd1Bit,
  extractEpdLuminance,
} from '../utils/dither1bit';
import { truncateUtf8Bytes } from '../utils/browser';
import { EinkScreenCanvas } from './EinkScreenCanvas';
import { IconImage, IconTrash, IconUpload } from './Icons';
import { InkCheckbox, InkSelect } from './UiPrimitives';

interface EinkSlipCardProps {
  t: Messages;
  hasSleepNote?: boolean;
  hasSleepWallpaper?: boolean;
  onNotify: (msg: string) => void;
  onChanged: () => void;
}

export function EinkSlipCard({
  t,
  hasSleepNote,
  hasSleepWallpaper,
  onNotify,
  onChanged,
}: EinkSlipCardProps) {
  const [modeTab, setModeTab] = useState<'note' | 'wall'>('note');
  const [note, setNote] = useState<SleepNoteData>({ title: '', body: '', qr: '' });
  const [noteLoaded, setNoteLoaded] = useState(false);
  const [noteBusy, setNoteBusy] = useState(false);

  const imgInputRef = useRef<HTMLInputElement>(null);
  const cachedLumRef = useRef<Float32Array | null>(null);
  const [ditherMode, setDitherMode] = useState<DitherMode>('atkinson');
  const [threshold, setThreshold] = useState(128);
  const [wallInvert, setWallInvert] = useState(false);
  const [wallPreview, setWallPreview] = useState<ScreenSnapshot | null>(null);
  const [wallBusy, setWallBusy] = useState(false);

  useEffect(() => {
    if (noteLoaded || hasSleepNote === undefined) return;
    setNoteLoaded(true);
    if (!hasSleepNote) {
      setNote({ title: '', body: '', qr: '' });
      return;
    }
    void fetchSleepNote()
      .then((data) => {
        if (data) setNote(data);
      })
      .catch(() => undefined);
  }, [hasSleepNote, noteLoaded]);

  useEffect(() => {
    const lum = cachedLumRef.current;
    if (!lum) return;
    const bytes = ditherLuminanceToEpd1Bit(lum, ditherMode, threshold, wallInvert);
    setWallPreview({ width: EPD_W, height: EPD_H, portrait: false, bytes });
  }, [ditherMode, threshold, wallInvert]);

  function handlePickImage(file: File | null) {
    if (!file) return;
    const url = URL.createObjectURL(file);
    const img = new Image();
    img.onload = () => {
      URL.revokeObjectURL(url);
      const lum = extractEpdLuminance(img);
      cachedLumRef.current = lum;
      const bytes = ditherLuminanceToEpd1Bit(lum, ditherMode, threshold, wallInvert);
      setWallPreview({ width: EPD_W, height: EPD_H, portrait: false, bytes });
    };
    img.onerror = () => {
      URL.revokeObjectURL(url);
      onNotify(t.wallUploadFail);
    };
    img.src = url;
  }

  async function handleSaveNote(next: SleepNoteData) {
    if (noteBusy) return;
    const clamped: SleepNoteData = {
      title: truncateUtf8Bytes(next.title, 39),
      body: truncateUtf8Bytes(next.body, 239),
      qr: truncateUtf8Bytes(next.qr, 95),
    };
    setNoteBusy(true);
    try {
      const ok = await saveSleepNote(clamped);
      onNotify(ok ? t.noteSaved : t.noteSaveFail);
      if (ok) {
        setNote(clamped);
        onChanged();
      }
    } finally {
      setNoteBusy(false);
    }
  }

  async function handleUploadWallpaper() {
    if (!wallPreview || wallBusy) return;
    setWallBusy(true);
    try {
      const ok = await uploadSleepWallpaper(wallPreview.bytes);
      onNotify(ok ? t.wallUploaded : t.wallUploadFail);
      if (ok) onChanged();
    } finally {
      setWallBusy(false);
    }
  }

  async function handleClearWallpaper() {
    if (wallBusy) return;
    setWallBusy(true);
    try {
      const ok = await deleteSleepWallpaper();
      onNotify(ok ? t.wallCleared : t.wallUploadFail);
      if (ok) {
        cachedLumRef.current = null;
        setWallPreview(null);
        if (imgInputRef.current) imgInputRef.current.value = '';
        onChanged();
      }
    } finally {
      setWallBusy(false);
    }
  }

  return (
    <section class="card">
      <div class="card-head">
        <div class="card-title">
          <IconImage size={15} />
          <h2>{t.einkCardTitle}</h2>
          <span class="pill pill-muted mono">{t.einkCardSub}</span>
        </div>
        <div class="row-meta">
          {hasSleepNote && <span class="pill">{t.noteHasData}</span>}
          {hasSleepWallpaper && <span class="pill">{t.wallHasData}</span>}
        </div>
      </div>

      <div class="seg-row" style="margin-bottom:12px;">
        <button
          type="button"
          class={`seg-btn${modeTab === 'note' ? ' active' : ''}`}
          onClick={() => setModeTab('note')}
        >
          {t.einkTabNote}
        </button>
        <button
          type="button"
          class={`seg-btn${modeTab === 'wall' ? ' active' : ''}`}
          onClick={() => setModeTab('wall')}
        >
          {t.einkTabWall}
        </button>
      </div>

      {modeTab === 'note' ? (
        <div class="stack-sm">
          <div class="field">
            <label for="slipTitle">{t.noteTitleLbl}</label>
            <input
              id="slipTitle"
              type="text"
              maxLength={36}
              placeholder={t.noteTitlePh}
              value={note.title}
              onInput={(e) => setNote({ ...note, title: truncateUtf8Bytes(e.currentTarget.value, 39) })}
            />
          </div>
          <div class="field">
            <label for="slipBody">{t.noteBodyLbl}</label>
            <textarea
              id="slipBody"
              rows={3}
              maxLength={239}
              placeholder={t.noteBodyPh}
              value={note.body}
              onInput={(e) => setNote({ ...note, body: truncateUtf8Bytes(e.currentTarget.value, 239) })}
            />
          </div>
          <div class="field">
            <label for="slipQr">{t.noteQrLbl}</label>
            <input
              id="slipQr"
              type="text"
              maxLength={95}
              placeholder={t.noteQrPh}
              value={note.qr}
              onInput={(e) => setNote({ ...note, qr: truncateUtf8Bytes(e.currentTarget.value, 95) })}
            />
          </div>
          <div class="action-row">
            <button
              type="button"
              class="btn-primary"
              style="flex:1;"
              disabled={noteBusy}
              onClick={() => void handleSaveNote(note)}
            >
              {t.noteSaveBtn}
            </button>
            <button
              type="button"
              class="btn-outline"
              disabled={noteBusy}
              onClick={() => void handleSaveNote({ title: '', body: '', qr: '' })}
            >
              <IconTrash size={13} />
              <span>{t.noteClearBtn}</span>
            </button>
          </div>
        </div>
      ) : (
        <div class="stack-sm">
          <button
            type="button"
            class="btn-outline full"
            disabled={wallBusy}
            onClick={() => imgInputRef.current?.click()}
          >
            <IconUpload size={14} />
            <span>{t.wallPickBtn}</span>
          </button>
          <input
            ref={imgInputRef}
            type="file"
            accept="image/*"
            class="sr-only"
            onChange={(e) => handlePickImage((e.currentTarget as HTMLInputElement).files?.[0] || null)}
          />

          <EinkScreenCanvas snapshot={wallPreview} emptyText={t.wallEmptyHint} />

          <div class="grid2">
            <div class="field">
              <label for="wallDither">{t.wallDitherLbl}</label>
              <InkSelect
                id="wallDither"
                value={ditherMode}
                options={[
                  { value: 'atkinson', label: t.wallOptAtkinson },
                  { value: 'floyd', label: t.wallOptFs },
                  { value: 'bayer', label: t.wallOptBayer },
                ]}
                onChange={setDitherMode}
              />
            </div>
            <div class="field">
              <label for="wallThresh">
                {t.wallContrastLbl}: <span class="mono">{threshold}</span>
              </label>
              <input
                id="wallThresh"
                type="range"
                min={64}
                max={192}
                step={4}
                value={threshold}
                onInput={(e) => setThreshold(Number(e.currentTarget.value))}
              />
            </div>
          </div>

          <InkCheckbox checked={wallInvert} label={t.wallInvertLbl} onChange={setWallInvert} />

          <div class="action-row">
            <button
              type="button"
              class="btn-primary"
              style="flex:1;"
              disabled={!wallPreview || wallBusy}
              onClick={() => void handleUploadWallpaper()}
            >
              {t.wallUploadBtn}
            </button>
            <button
              type="button"
              class="btn-outline"
              disabled={!hasSleepWallpaper || wallBusy}
              onClick={() => void handleClearWallpaper()}
            >
              <IconTrash size={13} />
              <span>{t.wallClearBtn}</span>
            </button>
          </div>
        </div>
      )}
    </section>
  );
}

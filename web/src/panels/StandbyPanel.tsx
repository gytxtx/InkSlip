import { useEffect, useRef, useState } from 'preact/hooks';
import {
  deleteWallpaper,
  getMemo,
  putMemo,
  putWallpaper,
  putWeather,
} from '../api';
import { CloudSun, Image, Save, Trash2, Upload } from '../components/Icons';
import { WEATHER_COND_KEYS } from '../generated/i18n';
import type { Messages } from '../i18n';
import type { ConfirmState, ToastTone } from '../types';
import { displayResolution, utf8ByteLength } from '../utils/format';
import { type DitherAlgo, ditherTo1Bit, drawPbmToCanvas } from '../utils/pbm';

interface StandbyPanelProps {
  t: Messages;
  caps: number;
  onToast: (text: string, tone?: ToastTone) => void;
  onConfirm: (dialog: ConfirmState) => void;
}

type SubTab = 'memo' | 'wallpaper' | 'weather';

export function StandbyPanel({ t, caps, onToast, onConfirm }: StandbyPanelProps) {
  const [sub, setSub] = useState<SubTab>('memo');
  const [busy, setBusy] = useState(false);

  const [title, setTitle] = useState('');
  const [body, setBody] = useState('');
  const [qrPayload, setQrPayload] = useState('');

  const { width, height } = displayResolution(caps);
  const rawWallBytes = Math.ceil(width / 8) * height;
  const [algo, setAlgo] = useState<DitherAlgo>('atkinson');
  const [threshold, setThreshold] = useState(128);
  const [invert, setInvert] = useState(false);
  const [sourceRgba, setSourceRgba] = useState<Uint8ClampedArray | null>(null);
  const [packedWall, setPackedWall] = useState<Uint8Array | null>(null);
  const canvasRef = useRef<HTMLCanvasElement>(null);

  const [city, setCity] = useState('');
  const [condCode, setCondCode] = useState(0);
  const [tempC, setTempC] = useState('22.0');
  const [minC, setMinC] = useState('18');
  const [maxC, setMaxC] = useState('26');
  const [humidity, setHumidity] = useState('55');

  useEffect(() => {
    void (async () => {
      try {
        const slip = await getMemo();
        setTitle(slip.title);
        setBody(slip.body);
        setQrPayload(slip.qrPayload);
      } catch {
        // MemoSlip may not exist yet (404).
      }
    })();
  }, []);

  useEffect(() => {
    if (!sourceRgba || !canvasRef.current) return;
    const packed = ditherTo1Bit(sourceRgba, width, height, algo, threshold, invert);
    setPackedWall(packed);
    drawPbmToCanvas({ width, height, data: packed }, canvasRef.current);
  }, [sourceRgba, width, height, algo, threshold, invert]);

  const titleBytes = utf8ByteLength(title);
  const bodyBytes = utf8ByteLength(body);
  const qrBytes = utf8ByteLength(qrPayload);
  const memoOver = titleBytes > 39 || bodyBytes > 239 || qrBytes > 95;

  async function saveMemo(ev: Event) {
    ev.preventDefault();
    if (memoOver) {
      onToast(t.standby.memoOverLimit, 'err');
      return;
    }
    setBusy(true);
    try {
      await putMemo({ title, body, qrPayload });
      onToast(t.standby.memoSaved, 'ok');
    } catch {
      onToast(t.standby.memoSaveFail, 'err');
    } finally {
      setBusy(false);
    }
  }

  function handlePickImage(ev: Event) {
    const input = ev.currentTarget as HTMLInputElement;
    const file = input.files?.[0];
    input.value = '';
    if (!file) return;
    const img = new window.Image();
    const url = URL.createObjectURL(file);
    img.onload = () => {
      URL.revokeObjectURL(url);
      const off = document.createElement('canvas');
      off.width = width;
      off.height = height;
      const ctx = off.getContext('2d');
      if (!ctx) return;
      ctx.fillStyle = '#ffffff';
      ctx.fillRect(0, 0, width, height);
      const scale = Math.max(width / img.width, height / img.height);
      const dw = img.width * scale;
      const dh = img.height * scale;
      ctx.drawImage(img, (width - dw) / 2, (height - dh) / 2, dw, dh);
      setSourceRgba(ctx.getImageData(0, 0, width, height).data);
    };
    img.src = url;
  }

  async function handleUploadWall() {
    if (!packedWall) return;
    setBusy(true);
    try {
      const copy = new Uint8Array(packedWall.byteLength);
      copy.set(packedWall);
      await putWallpaper(new Blob([copy], { type: 'application/octet-stream' }));
      onToast(t.standby.wallUploaded, 'ok');
    } catch {
      onToast(t.standby.wallUploadFail, 'err');
    } finally {
      setBusy(false);
    }
  }

  function handleClearWall() {
    onConfirm({
      title: t.standby.cfmWallClearTitle,
      message: t.standby.cfmWallClearMsg,
      danger: true,
      onConfirm: async () => {
        setBusy(true);
        try {
          await deleteWallpaper();
          setSourceRgba(null);
          setPackedWall(null);
          onToast(t.standby.wallCleared, 'ok');
        } catch {
          onToast(t.common.actionFail, 'err');
        } finally {
          setBusy(false);
        }
      },
    });
  }

  async function saveWeather(ev: Event) {
    ev.preventDefault();
    const tVal = Math.round(Number(tempC) * 10);
    if (!Number.isFinite(tVal)) return;
    const condKey = WEATHER_COND_KEYS[condCode] ?? 'clear';
    setBusy(true);
    try {
      await putWeather({
        city: city.trim() || undefined,
        condCode,
        condition: t.weather.cond[condKey],
        tempTenths: tVal,
        minTenths: Number.isFinite(Number(minC)) ? Math.round(Number(minC) * 10) : undefined,
        maxTenths: Number.isFinite(Number(maxC)) ? Math.round(Number(maxC) * 10) : undefined,
        humidityPct: Number.isFinite(Number(humidity)) ? Math.round(Number(humidity)) : undefined,
      });
      onToast(t.weather.syncOk, 'ok');
    } catch {
      onToast(t.weather.syncFail, 'err');
    } finally {
      setBusy(false);
    }
  }

  return (
    <div className="card">
      <div className="toolbar">
        <div className="sub-tabs">
          <button
            type="button"
            className={`path-tab${sub === 'memo' ? ' active' : ''}`}
            onClick={() => setSub('memo')}
          >
            {t.standby.tabMemo}
          </button>
          <button
            type="button"
            className={`path-tab${sub === 'wallpaper' ? ' active' : ''}`}
            onClick={() => setSub('wallpaper')}
          >
            <Image size={13} />
            {t.standby.tabWallpaper}
          </button>
          <button
            type="button"
            className={`path-tab${sub === 'weather' ? ' active' : ''}`}
            onClick={() => setSub('weather')}
          >
            <CloudSun size={13} />
            {t.weather.cardTitle}
          </button>
        </div>
      </div>

      {sub === 'memo' && (
        <form onSubmit={saveMemo}>
          <div className="hint-bar">{t.standby.memoHint}</div>
          <div className="form-grid">
            <div className="field full">
              <label>
                <span>{t.standby.memoTitleLbl}</span>
                <span className={titleBytes > 39 ? 'count-over' : ''}>{t.standby.byteCount(titleBytes, 39)}</span>
              </label>
              <input
                className="input"
                value={title}
                placeholder={t.standby.memoTitlePh}
                onInput={(e) => setTitle(e.currentTarget.value)}
              />
            </div>

            <div className="field full">
              <label>
                <span>{t.standby.memoBodyLbl}</span>
                <span className={bodyBytes > 239 ? 'count-over' : ''}>{t.standby.byteCount(bodyBytes, 239)}</span>
              </label>
              <textarea
                className="textarea"
                value={body}
                placeholder={t.standby.memoBodyPh}
                onInput={(e) => setBody(e.currentTarget.value)}
              />
            </div>

            <div className="field full">
              <label>
                <span>{t.standby.memoQrLbl}</span>
                <span className={qrBytes > 95 ? 'count-over' : ''}>{t.standby.byteCount(qrBytes, 95)}</span>
              </label>
              <input
                className="input"
                value={qrPayload}
                placeholder={t.standby.memoQrPh}
                onInput={(e) => setQrPayload(e.currentTarget.value)}
              />
            </div>
          </div>

          <div className="card-foot">
            <button type="submit" className="button primary" disabled={busy || memoOver}>
              <Save size={14} />
              {t.standby.memoSaveBtn}
            </button>
          </div>
        </form>
      )}

      {sub === 'wallpaper' && (
        <>
          <div className="hint-bar">{t.standby.wallHint(width, height, rawWallBytes)}</div>
          <div className="canvas-frame">
            {sourceRgba ? (
              <canvas ref={canvasRef} />
            ) : (
              <div className="empty-state">{t.standby.wallEmpty(width, height)}</div>
            )}
          </div>
          <div className="form-grid">
            <div className="field">
              <label>{t.standby.wallDitherLbl}</label>
              <select
                className="select"
                value={algo}
                onChange={(e) => setAlgo(e.currentTarget.value as DitherAlgo)}
              >
                <option value="atkinson">{t.standby.wallOptAtkinson}</option>
                <option value="floyd">{t.standby.wallOptFs}</option>
                <option value="bayer">{t.standby.wallOptBayer}</option>
              </select>
            </div>
            <div className="field">
              <label>
                <span>{t.standby.wallThresholdLbl}</span>
                <span>{threshold}</span>
              </label>
              <input
                type="range"
                min={32}
                max={224}
                value={threshold}
                onInput={(e) => setThreshold(Number(e.currentTarget.value))}
              />
            </div>
            <label className="check-field full">
              <span>{t.standby.wallInvertLbl}</span>
              <input
                type="checkbox"
                checked={invert}
                onChange={(e) => setInvert(e.currentTarget.checked)}
              />
            </label>
          </div>
          <div className="card-foot">
            <label className="button secondary" style={{ cursor: 'pointer', marginRight: 'auto' }}>
              <Upload size={14} />
              {t.standby.wallPickBtn}
              <input type="file" accept="image/*" hidden onChange={handlePickImage} />
            </label>
            <button
              type="button"
              className="button danger"
              disabled={busy}
              onClick={handleClearWall}
            >
              <Trash2 size={14} />
              {t.standby.wallClearBtn}
            </button>
            <button
              type="button"
              className="button primary"
              disabled={busy || !packedWall}
              onClick={() => void handleUploadWall()}
            >
              <Save size={14} />
              {t.standby.wallUploadBtn}
            </button>
          </div>
        </>
      )}

      {sub === 'weather' && (
        <form onSubmit={saveWeather}>
          <div className="hint-bar">{t.weather.hint}</div>
          <div className="form-grid">
            <div className="field">
              <label>{t.weather.lblCity}</label>
              <input
                className="input"
                value={city}
                placeholder={t.weather.phCity}
                onInput={(e) => setCity(e.currentTarget.value)}
              />
            </div>
            <div className="field">
              <label>{t.weather.lblCond}</label>
              <select
                className="select"
                value={condCode}
                onChange={(e) => setCondCode(Number(e.currentTarget.value))}
              >
                {WEATHER_COND_KEYS.map((key, idx) => (
                  <option key={key} value={idx}>
                    {t.weather.cond[key]}
                  </option>
                ))}
              </select>
            </div>
            <div className="field">
              <label>{t.weather.lblTemp}</label>
              <input
                className="input"
                type="number"
                step="0.5"
                value={tempC}
                onInput={(e) => setTempC(e.currentTarget.value)}
              />
            </div>
            <div className="field">
              <label>{t.weather.lblHumi}</label>
              <input
                className="input"
                type="number"
                min={0}
                max={100}
                value={humidity}
                onInput={(e) => setHumidity(e.currentTarget.value)}
              />
            </div>
            <div className="field">
              <label>{t.weather.lblMin}</label>
              <input
                className="input"
                type="number"
                value={minC}
                onInput={(e) => setMinC(e.currentTarget.value)}
              />
            </div>
            <div className="field">
              <label>{t.weather.lblMax}</label>
              <input
                className="input"
                type="number"
                value={maxC}
                onInput={(e) => setMaxC(e.currentTarget.value)}
              />
            </div>
          </div>
          <div className="card-foot">
            <button type="submit" className="button primary" disabled={busy}>
              <Save size={14} />
              {t.weather.syncBtn}
            </button>
          </div>
        </form>
      )}
    </div>
  );
}

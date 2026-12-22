import { useEffect, useRef, useState } from 'preact/hooks';
import {
  deleteWallpaper,
  getMemo,
  putMemo,
  putWallpaper,
  putWeather,
} from '../api';
import { CloudSun, Image, Save, Trash2, Upload } from '../components/Icons';
import { Button, FileButton } from '../components/ui/Button';
import { Card, CardFoot } from '../components/ui/Card';
import { EmptyState } from '../components/ui/Feedback';
import {
  SelectField,
  SliderField,
  TextAreaField,
  TextField,
  ToggleField,
} from '../components/ui/Form';
import { Tabs, type TabItem } from '../components/ui/Tabs';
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

const DITHER_ALGOS: DitherAlgo[] = ['atkinson', 'floyd', 'bayer'];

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

  function pickImage(file: File | undefined) {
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

  const tabItems: TabItem<SubTab>[] = [
    { id: 'memo', label: t.standby.tabMemo },
    { id: 'wallpaper', label: t.standby.tabWallpaper, icon: <Image size={13} /> },
    { id: 'weather', label: t.weather.cardTitle, icon: <CloudSun size={13} /> },
  ];

  const ditherOptions = DITHER_ALGOS.map((value) => ({
    value,
    label:
      value === 'atkinson'
        ? t.standby.wallOptAtkinson
        : value === 'floyd'
          ? t.standby.wallOptFs
          : t.standby.wallOptBayer,
  }));

  const condOptions = WEATHER_COND_KEYS.map((key, idx) => ({
    value: idx,
    label: t.weather.cond[key],
  }));

  return (
    <Card>
      <div class="card-toolbar">
        <Tabs items={tabItems} value={sub} onChange={setSub} label={t.standby.cardTitle} />
      </div>

      {sub === 'memo' && (
        <form onSubmit={saveMemo}>
          <p class="note">{t.standby.memoHint}</p>
          <div class="form-grid">
            <TextField
              full
              label={t.standby.memoTitleLbl}
              value={title}
              placeholder={t.standby.memoTitlePh}
              counter={t.standby.byteCount(titleBytes, 39)}
              over={titleBytes > 39}
              onInput={setTitle}
            />
            <TextAreaField
              full
              label={t.standby.memoBodyLbl}
              value={body}
              rows={4}
              placeholder={t.standby.memoBodyPh}
              counter={t.standby.byteCount(bodyBytes, 239)}
              over={bodyBytes > 239}
              onInput={setBody}
            />
            <TextField
              full
              label={t.standby.memoQrLbl}
              value={qrPayload}
              placeholder={t.standby.memoQrPh}
              counter={t.standby.byteCount(qrBytes, 95)}
              over={qrBytes > 95}
              onInput={setQrPayload}
            />
          </div>
          <CardFoot>
            <Button variant="primary" type="submit" disabled={busy || memoOver}>
              <Save size={14} />
              {t.standby.memoSaveBtn}
            </Button>
          </CardFoot>
        </form>
      )}

      {sub === 'wallpaper' && (
        <>
          <p class="note">{t.standby.wallHint(width, height, rawWallBytes)}</p>
          <div class="canvas-frame">
            {sourceRgba ? (
              <canvas ref={canvasRef} />
            ) : (
              <EmptyState
                icon={<Image size={22} />}
                title={t.standby.wallEmpty(width, height)}
                hint={t.standby.wallEmptyHint}
              />
            )}
          </div>
          <div class="form-grid">
            <SelectField
              label={t.standby.wallDitherLbl}
              value={algo}
              options={ditherOptions}
              onChange={(value) => setAlgo(value as DitherAlgo)}
            />
            <SliderField
              label={t.standby.wallThresholdLbl}
              value={threshold}
              min={32}
              max={224}
              onChange={setThreshold}
            />
            <ToggleField
              full
              label={t.standby.wallInvertLbl}
              checked={invert}
              onChange={setInvert}
            />
          </div>
          <CardFoot>
            <FileButton
              variant="secondary"
              class="push"
              label={t.standby.wallPickBtn}
              accept="image/*"
              onFiles={(files) => pickImage(files[0])}
            >
              <Upload size={14} />
            </FileButton>
            <Button variant="danger" disabled={busy} onClick={handleClearWall}>
              <Trash2 size={14} />
              {t.standby.wallClearBtn}
            </Button>
            <Button
              variant="primary"
              disabled={busy || !packedWall}
              onClick={() => void handleUploadWall()}
            >
              <Save size={14} />
              {t.standby.wallUploadBtn}
            </Button>
          </CardFoot>
        </>
      )}

      {sub === 'weather' && (
        <form onSubmit={saveWeather}>
          <p class="note">{t.weather.hint}</p>
          <div class="form-grid">
            <TextField
              label={t.weather.lblCity}
              value={city}
              placeholder={t.weather.phCity}
              onInput={setCity}
            />
            <SelectField
              label={t.weather.lblCond}
              value={condCode}
              options={condOptions}
              onChange={(value) => setCondCode(Number(value))}
            />
            <TextField
              label={t.weather.lblTemp}
              type="number"
              step="0.5"
              value={tempC}
              onInput={setTempC}
            />
            <TextField
              label={t.weather.lblHumi}
              type="number"
              min={0}
              max={100}
              value={humidity}
              onInput={setHumidity}
            />
            <TextField
              label={t.weather.lblMin}
              type="number"
              value={minC}
              onInput={setMinC}
            />
            <TextField
              label={t.weather.lblMax}
              type="number"
              value={maxC}
              onInput={setMaxC}
            />
          </div>
          <CardFoot>
            <Button variant="primary" type="submit" disabled={busy}>
              <Save size={14} />
              {t.weather.syncBtn}
            </Button>
          </CardFoot>
        </form>
      )}
    </Card>
  );
}

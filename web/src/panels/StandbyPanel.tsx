import { useEffect, useRef, useState } from 'preact/hooks';
import {
  deleteWallpaper,
  getConfig,
  getMemo,
  getWeather,
  patchConfig,
  putMemo,
  putWallpaper,
  putWeather,
  syncWeather,
} from '../api';
import { CloudSun, Image, RefreshCw, Save, Trash2, Upload } from '../components/Icons';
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
import type { WeatherProvider, WeatherStatusResponse } from '../generated/schema';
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

interface DayForm {
  condCode: number;
  lowC: string;
  highC: string;
}

const DITHER_ALGOS: DitherAlgo[] = ['atkinson', 'floyd', 'bayer'];
const EMPTY_DAYS: DayForm[] = [
  { condCode: 1, lowC: '18', highC: '26' },
  { condCode: 2, lowC: '17', highC: '25' },
  { condCode: 1, lowC: '19', highC: '27' },
];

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
  const [sourceImg, setSourceImg] = useState<HTMLImageElement | null>(null);
  const [packedWall, setPackedWall] = useState<Uint8Array | null>(null);
  const canvasRef = useRef<HTMLCanvasElement>(null);

  // Live weather + indoor status from GET /api/weather
  const [weatherStatus, setWeatherStatus] = useState<WeatherStatusResponse | null>(null);
  // Online weather sync config
  const [syncEnabled, setSyncEnabled] = useState(false);
  const [provider, setProvider] = useState<WeatherProvider>('seniverse');
  const [location, setLocation] = useState('');
  const [apiKey, setApiKey] = useState('');
  const [syncMinutes, setSyncMinutes] = useState('60');

  // Manual weather push override (condCode 1..12 matches firmware WeatherCondCode)
  const [city, setCity] = useState('');
  const [condCode, setCondCode] = useState(1);
  const [tempC, setTempC] = useState('22.0');
  const [minC, setMinC] = useState('18');
  const [maxC, setMaxC] = useState('26');
  const [humidity, setHumidity] = useState('55');
  const [days, setDays] = useState<DayForm[]>(EMPTY_DAYS);

  async function refreshWeatherState() {
    try {
      const [ws, cfg] = await Promise.all([getWeather(), getConfig()]);
      setWeatherStatus(ws);
      setSyncEnabled(cfg.weatherSyncEnabled);
      setProvider(cfg.weatherProvider);
      setLocation(cfg.weatherLocation);
      setSyncMinutes(String(cfg.weatherSyncMinutes));
      if (ws.hasWeather) {
        if (ws.city !== undefined) setCity(ws.city);
        if (ws.condCode && ws.condCode >= 1 && ws.condCode <= WEATHER_COND_KEYS.length) {
          setCondCode(ws.condCode);
        }
        if (ws.tempTenths !== undefined) setTempC((ws.tempTenths / 10).toFixed(1));
        if (ws.minTenths !== undefined) setMinC(String(Math.round(ws.minTenths / 10)));
        if (ws.maxTenths !== undefined) setMaxC(String(Math.round(ws.maxTenths / 10)));
        if (ws.humidityPct !== undefined && ws.humidityPct <= 100) setHumidity(String(ws.humidityPct));
        if (ws.days && ws.days.length > 0) {
          setDays([0, 1, 2].map((i) => {
            const d = ws.days?.[i];
            if (!d) return EMPTY_DAYS[i];
            const cc = d.condCode && d.condCode >= 1 && d.condCode <= WEATHER_COND_KEYS.length ? d.condCode : 1;
            return { condCode: cc, lowC: String(d.lowC), highC: String(d.highC) };
          }));
        }
      }
    } catch {
      // Ignore if endpoint unavailable.
    }
  }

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
    if (sub === 'weather') {
      void refreshWeatherState();
    }
  }, [sub]);

  useEffect(() => {
    if (!sourceImg || !canvasRef.current) return;
    const off = document.createElement('canvas');
    off.width = width;
    off.height = height;
    const ctx = off.getContext('2d');
    if (!ctx) return;
    ctx.fillStyle = '#ffffff';
    ctx.fillRect(0, 0, width, height);
    const scale = Math.max(width / sourceImg.width, height / sourceImg.height);
    const dw = sourceImg.width * scale;
    const dh = sourceImg.height * scale;
    ctx.drawImage(sourceImg, (width - dw) / 2, (height - dh) / 2, dw, dh);
    const rgba = ctx.getImageData(0, 0, width, height).data;
    const packed = ditherTo1Bit(rgba, width, height, algo, threshold, invert);
    setPackedWall(packed);
    drawPbmToCanvas({ width, height, data: packed }, canvasRef.current);
  }, [sourceImg, algo, threshold, invert, width, height]);

  const titleBytes = utf8ByteLength(title);
  const bodyBytes = utf8ByteLength(body);
  const qrBytes = utf8ByteLength(qrPayload);
  const memoOver = titleBytes > 39 || bodyBytes > 239 || qrBytes > 95;

  async function saveMemo(ev: Event) {
    ev.preventDefault();
    if (memoOver) return;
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
      setSourceImg(img);
    };
    img.onerror = () => {
      URL.revokeObjectURL(url);
    };
    img.src = url;
  }

  async function handleUploadWall() {
    if (!packedWall) return;
    setBusy(true);
    try {
      await putWallpaper(new Blob([new Uint8Array(packedWall)], { type: 'application/octet-stream' }));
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
          setSourceImg(null);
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

  async function saveWeatherConfig(ev: Event) {
    ev.preventDefault();
    setBusy(true);
    try {
      const patch: Record<string, unknown> = {
        weatherSyncEnabled: syncEnabled,
        weatherProvider: provider,
        weatherLocation: location.trim(),
        weatherSyncMinutes: Number(syncMinutes),
      };
      if (apiKey.trim() !== '') {
        patch.weatherApiKey = apiKey.trim();
      }
      await patchConfig(patch);
      setApiKey('');
      onToast(t.weather.syncOk, 'ok');
      await refreshWeatherState();
    } catch {
      onToast(t.common.actionFail, 'err');
    } finally {
      setBusy(false);
    }
  }

  async function handleSyncNow() {
    setBusy(true);
    try {
      await syncWeather();
      onToast(t.weather.syncOk, 'ok');
      setTimeout(() => void refreshWeatherState(), 1500);
    } catch {
      onToast(t.weather.syncFail, 'err');
    } finally {
      setBusy(false);
    }
  }

  async function saveWeather(ev: Event) {
    ev.preventDefault();
    const tempTrim = tempC.trim();
    const tVal = tempTrim !== '' ? Math.round(Number(tempTrim) * 10) : Number.NaN;
    if (!Number.isFinite(tVal)) {
      onToast(t.weather.syncFail, 'err');
      return;
    }
    const parseOptNum = (raw: string, scale: number) => {
      const s = raw.trim();
      if (s === '') return undefined;
      const n = Number(s);
      return Number.isFinite(n) ? Math.round(n * scale) : undefined;
    };
    const condKey = WEATHER_COND_KEYS[condCode - 1] ?? 'clear';
    const forecastDays = days
      .map((d, idx) => {
        const lowC = Number(d.lowC);
        const highC = Number(d.highC);
        if (!Number.isFinite(lowC) || !Number.isFinite(highC)) return null;
        const dk = WEATHER_COND_KEYS[d.condCode - 1] ?? 'clear';
        return {
          labelSlot: idx + 1,
          condCode: d.condCode,
          cond: t.weather.cond[dk],
          lowC: Math.round(lowC),
          highC: Math.round(highC),
        };
      })
      .filter((x): x is NonNullable<typeof x> => x !== null);
    setBusy(true);
    try {
      await putWeather({
        city: city.trim() || undefined,
        condCode,
        condition: t.weather.cond[condKey],
        tempTenths: tVal,
        minTenths: parseOptNum(minC, 10),
        maxTenths: parseOptNum(maxC, 10),
        humidityPct: parseOptNum(humidity, 1),
        days: forecastDays,
      });
      onToast(t.weather.syncOk, 'ok');
      await refreshWeatherState();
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

  // Firmware WeatherCondCode reserves 0 = kCustom, 1..12 = kClear..kWindy.
  const condOptions = WEATHER_COND_KEYS.map((key, idx) => ({
    value: idx + 1,
    label: t.weather.cond[key],
  }));

  const providerOptions = [
    { value: 'seniverse', label: 'Seniverse (HTTP)' },
    { value: 'amap', label: 'AMap (HTTP)' },
    { value: 'custom_http', label: 'Custom HTTP JSON' },
  ];

  const intervalOptions = [
    { value: '30', label: '30 min' },
    { value: '60', label: '60 min' },
    { value: '180', label: '180 min' },
    { value: '360', label: '360 min' },
  ];

  const indoorSummary = !weatherStatus
    ? '--'
    : !weatherStatus.indoorSupported
      ? 'N/A'
      : !weatherStatus.indoorValid || weatherStatus.indoorTempTenths === undefined
        ? '--'
        : `${(weatherStatus.indoorTempTenths / 10).toFixed(1)}°C  ${weatherStatus.indoorHumiPct ?? '--'}%` +
          (weatherStatus.indoorRangeValid &&
          weatherStatus.indoorMinTempTenths !== undefined &&
          weatherStatus.indoorMaxTempTenths !== undefined
            ? ` (${(weatherStatus.indoorMinTempTenths / 10).toFixed(1)}/${(weatherStatus.indoorMaxTempTenths / 10).toFixed(1)}°C)`
            : '');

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
            {sourceImg ? (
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
        <>
          <p class="note">
            Indoor: {indoorSummary}
            {weatherStatus
              ? `  |  Sync: ${weatherStatus.syncState}${weatherStatus.syncError ? ` (${weatherStatus.syncError})` : ''}${weatherStatus.stale ? '  Stale' : ''}`
              : ''}
          </p>

          <form onSubmit={saveWeatherConfig}>
            <div class="form-grid">
              <ToggleField
                full
                label="Auto Online Sync (Wi-Fi STA)"
                checked={syncEnabled}
                onChange={setSyncEnabled}
              />
              <SelectField
                label="Provider"
                value={provider}
                options={providerOptions}
                onChange={(v) => setProvider(v as WeatherProvider)}
              />
              <SelectField
                label="Sync Interval"
                value={syncMinutes}
                options={intervalOptions}
                onChange={setSyncMinutes}
              />
              <TextField
                full
                label={provider === 'custom_http' ? 'HTTP JSON URL' : provider === 'amap' ? 'City adcode' : 'Location'}
                value={location}
                placeholder={provider === 'custom_http' ? '192.168.1.10/weather.json' : provider === 'amap' ? '110000' : 'beijing'}
                onInput={setLocation}
              />
              {provider !== 'custom_http' && (
                <TextField
                  full
                  label="API Key (write-only)"
                  type="password"
                  value={apiKey}
                  placeholder="Leave blank to keep existing key"
                  onInput={setApiKey}
                />
              )}
            </div>
            <CardFoot>
              <Button variant="secondary" type="button" disabled={busy} onClick={() => void handleSyncNow()}>
                <RefreshCw size={14} />
                Sync Now
              </Button>
              <Button variant="primary" type="submit" disabled={busy}>
                <Save size={14} />
                Save Sync Config
              </Button>
            </CardFoot>
          </form>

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
              {days.map((d, idx) => (
                <div key={idx} class="form-grid" style="grid-column: 1 / -1;">
                  <SelectField
                    label={`Day ${idx + 1}`}
                    value={d.condCode}
                    options={condOptions}
                    onChange={(v) =>
                      setDays((prev) =>
                        prev.map((item, i) => (i === idx ? { ...item, condCode: Number(v) } : item)),
                      )
                    }
                  />
                  <TextField
                    label={`Low / High (${idx + 1})`}
                    value={`${d.lowC}/${d.highC}`}
                    onInput={(raw) => {
                      const [lo = '', hi = ''] = raw.split('/');
                      setDays((prev) =>
                        prev.map((item, i) => (i === idx ? { ...item, lowC: lo, highC: hi } : item)),
                      );
                    }}
                  />
                </div>
              ))}
            </div>
            <CardFoot>
              <Button variant="primary" type="submit" disabled={busy}>
                <Save size={14} />
                {t.weather.syncBtn}
              </Button>
            </CardFoot>
          </form>
        </>
      )}
    </Card>
  );
}

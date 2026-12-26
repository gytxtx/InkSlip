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
import { CloudSun, Image, RefreshCw, Save, Trash2, Upload, ICON_SIZE } from '../components/Icons';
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
import { apiErrorText } from '../utils/errors';
import { formatIndoorSummary, formatWeatherSyncSummary } from '../utils/weatherStatus';
import { type DitherAlgo, ditherTo1Bit, drawPbmToCanvas } from '../utils/pbm';

interface StandbyPanelProps {
  t: Messages;
  caps: number;
  utcOffsetMinutes?: number;
  onToast: (text: string, tone?: ToastTone) => void;
  onConfirm: (dialog: ConfirmState) => void;
}

type SubTab = 'memo' | 'wallpaper' | 'weather';

interface DayForm {
  condCode: number;
  lowC: string;
  highC: string;
  popPct: string;
}

const DITHER_ALGOS: DitherAlgo[] = ['atkinson', 'floyd', 'bayer'];
const EMPTY_DAYS: DayForm[] = [
  { condCode: 1, lowC: '18', highC: '26', popPct: '' },
  { condCode: 2, lowC: '17', highC: '25', popPct: '' },
  { condCode: 1, lowC: '19', highC: '27', popPct: '' },
];

export function StandbyPanel({
  t,
  caps,
  utcOffsetMinutes = 0,
  onToast,
  onConfirm,
}: StandbyPanelProps) {
  const [sub, setSub] = useState<SubTab>('memo');
  const [busyAction, setBusyAction] = useState<string | null>(null);
  const busy = busyAction !== null;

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
  const [windScale, setWindScale] = useState('');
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
        setWindScale(ws.windScale !== undefined && ws.windScale <= 17 ? String(ws.windScale) : '');
        if (ws.days && ws.days.length > 0) {
          setDays([0, 1, 2].map((i) => {
            const d = ws.days?.[i];
            if (!d) return EMPTY_DAYS[i];
            const cc = d.condCode && d.condCode >= 1 && d.condCode <= WEATHER_COND_KEYS.length ? d.condCode : 1;
            return {
              condCode: cc,
              lowC: String(d.lowC),
              highC: String(d.highC),
              popPct: d.popPct !== undefined && d.popPct <= 100 ? String(d.popPct) : '',
            };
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
    setBusyAction(t.standby.memoSavingBtn);
    try {
      await putMemo({ title, body, qrPayload });
      onToast(t.standby.memoSaved, 'ok');
    } catch (err) {
      onToast(apiErrorText(t, err, t.standby.memoSaveFail), 'err');
    } finally {
      setBusyAction(null);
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
    setBusyAction(t.standby.wallSavingBtn);
    try {
      await putWallpaper(new Blob([new Uint8Array(packedWall)], { type: 'application/octet-stream' }));
      onToast(t.standby.wallUploaded, 'ok');
    } catch (err) {
      onToast(apiErrorText(t, err, t.standby.wallUploadFail), 'err');
    } finally {
      setBusyAction(null);
    }
  }

  function handleClearWall() {
    onConfirm({
      title: t.standby.cfmWallClearTitle,
      message: t.standby.cfmWallClearMsg,
      danger: true,
      busyLabel: t.standby.wallSavingBtn,
      onConfirm: async () => {
        setBusyAction(t.standby.wallSavingBtn);
        try {
          await deleteWallpaper();
          setSourceImg(null);
          setPackedWall(null);
          onToast(t.standby.wallCleared, 'ok');
        } catch (err) {
          onToast(apiErrorText(t, err, t.standby.wallClearFail), 'err');
        } finally {
          setBusyAction(null);
        }
      },
    });
  }

  async function saveWeatherConfig(ev: Event) {
    ev.preventDefault();
    setBusyAction(t.weather.savingSyncCfgBtn);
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
      onToast(t.weather.syncCfgSaved, 'ok');
      await refreshWeatherState();
    } catch (err) {
      onToast(apiErrorText(t, err, t.weather.syncCfgSaveFail), 'err');
    } finally {
      setBusyAction(null);
    }
  }

  async function handleSyncNow() {
    setBusyAction(t.weather.syncingNowBtn);
    try {
      await syncWeather();
      onToast(t.weather.syncTriggered, 'ok');
      setTimeout(() => void refreshWeatherState(), 1500);
      setTimeout(() => void refreshWeatherState(), 5000);
    } catch (err) {
      onToast(apiErrorText(t, err, t.weather.syncFail), 'err');
    } finally {
      setBusyAction(null);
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
          popPct: d.popPct.trim() !== '' ? parseOptNum(d.popPct, 1) : undefined,
        };
      })
      .filter((x): x is NonNullable<typeof x> => x !== null);
    setBusyAction(t.weather.savingManualBtn);
    try {
      await putWeather({
        city: city.trim() || undefined,
        condCode,
        condition: t.weather.cond[condKey],
        tempTenths: tVal,
        minTenths: parseOptNum(minC, 10),
        maxTenths: parseOptNum(maxC, 10),
        humidityPct: parseOptNum(humidity, 1),
        windScale: windScale.trim() !== '' ? parseOptNum(windScale, 1) : undefined,
        days: forecastDays,
      });
      onToast(t.weather.syncOk, 'ok');
      await refreshWeatherState();
    } catch (err) {
      onToast(apiErrorText(t, err, t.weather.syncFail), 'err');
    } finally {
      setBusyAction(null);
    }
  }

  const tabItems: TabItem<SubTab>[] = [
    { id: 'memo', label: t.standby.tabMemo },
    { id: 'wallpaper', label: t.standby.tabWallpaper, icon: <Image size={ICON_SIZE.sm} /> },
    { id: 'weather', label: t.weather.cardTitle, icon: <CloudSun size={ICON_SIZE.sm} /> },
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
    { value: 'seniverse', label: t.weather.providerSeniverse },
    { value: 'amap', label: t.weather.providerAmap },
    { value: 'custom_http', label: t.weather.providerCustom },
  ];

  const intervalOptions = [30, 60, 180, 360].map((min) => ({
    value: String(min),
    label: t.weather.intervalMin(min),
  }));

  const locationLabel =
    provider === 'custom_http'
      ? t.weather.lblLocationUrl
      : provider === 'amap'
        ? t.weather.lblLocationAdcode
        : t.weather.lblLocationCity;
  const locationPlaceholder =
    provider === 'custom_http'
      ? t.weather.phLocationUrl
      : provider === 'amap'
        ? t.weather.phLocationAdcode
        : t.weather.phLocationCity;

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
              <Save size={ICON_SIZE.sm} />
              {busyAction === t.standby.memoSavingBtn ? busyAction : t.standby.memoSaveBtn}
            </Button>
            {busyAction && busyAction !== t.standby.memoSavingBtn && (
              <span class="muted" role="status">{busyAction}</span>
            )}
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
                icon={<Image size={ICON_SIZE.lg} />}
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
              <Upload size={ICON_SIZE.sm} />
            </FileButton>
            <Button variant="danger" disabled={busy} onClick={handleClearWall}>
              <Trash2 size={ICON_SIZE.sm} />
              {t.standby.wallClearBtn}
            </Button>
            <Button
              variant="primary"
              disabled={busy || !packedWall}
              onClick={() => void handleUploadWall()}
            >
              <Save size={ICON_SIZE.sm} />
              {busyAction === t.standby.wallSavingBtn ? busyAction : t.standby.wallSaveBtn}
            </Button>
            {busyAction && (
              <span class="muted" role="status">{busyAction}</span>
            )}
          </CardFoot>
        </>
      )}

      {sub === 'weather' && (
        <>
          <div class="weather-status-box">
            <p class="note">
              <strong>{t.weather.indoorLabel}</strong>: {formatIndoorSummary(weatherStatus, t)}
            </p>
            <p class="note" role="status">
              {formatWeatherSyncSummary(weatherStatus, t, utcOffsetMinutes)}
            </p>
          </div>

          <form onSubmit={saveWeatherConfig}>
            <p class="note">{t.weather.hintAutoSync}</p>
            <div class="form-grid">
              <ToggleField
                full
                label={t.weather.lblAutoSync}
                checked={syncEnabled}
                onChange={setSyncEnabled}
              />
              <SelectField
                label={t.weather.lblProvider}
                value={provider}
                options={providerOptions}
                onChange={(v) => setProvider(v as WeatherProvider)}
              />
              <SelectField
                label={t.weather.lblSyncInterval}
                value={syncMinutes}
                options={intervalOptions}
                onChange={setSyncMinutes}
              />
              <TextField
                full
                label={locationLabel}
                value={location}
                placeholder={locationPlaceholder}
                onInput={setLocation}
              />
              {provider !== 'custom_http' && (
                <TextField
                  full
                  label={t.weather.lblApiKey}
                  type="password"
                  value={apiKey}
                  placeholder={t.weather.phApiKey}
                  onInput={setApiKey}
                />
              )}
            </div>
            <CardFoot>
              <Button variant="secondary" type="button" disabled={busy} onClick={() => void handleSyncNow()}>
                <RefreshCw size={ICON_SIZE.sm} />
                {busyAction === t.weather.syncingNowBtn ? busyAction : t.weather.syncNowBtn}
              </Button>
              <Button variant="primary" type="submit" disabled={busy}>
                <Save size={ICON_SIZE.sm} />
                {busyAction === t.weather.savingSyncCfgBtn ? busyAction : t.weather.saveSyncCfgBtn}
              </Button>
            </CardFoot>
          </form>

          <form onSubmit={saveWeather}>
            <p class="note">{t.weather.hint}</p>
            <p class="note">{t.weather.forecastHint}</p>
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
              <TextField
                label={t.weather.lblWindScale}
                type="number"
                value={windScale}
                onInput={setWindScale}
              />
              {days.map((d, idx) => (
                <div key={idx} class="form-grid" style="grid-column: 1 / -1;">
                  <SelectField
                    label={t.weather.forecastLbl(idx + 1)}
                    value={d.condCode}
                    options={condOptions}
                    onChange={(v) =>
                      setDays((prev) =>
                        prev.map((item, i) => (i === idx ? { ...item, condCode: Number(v) } : item)),
                      )
                    }
                  />
                  <TextField
                    label={t.weather.forecastRangeLbl(idx + 1)}
                    value={`${d.lowC}/${d.highC}`}
                    onInput={(raw) => {
                      const [lo = '', hi = ''] = raw.split('/');
                      setDays((prev) =>
                        prev.map((item, i) => (i === idx ? { ...item, lowC: lo, highC: hi } : item)),
                      );
                    }}
                  />
                  <TextField
                    label={t.weather.lblPopPct}
                    type="number"
                    value={d.popPct}
                    onInput={(v) =>
                      setDays((prev) =>
                        prev.map((item, i) => (i === idx ? { ...item, popPct: v } : item)),
                      )
                    }
                  />
                </div>
              ))}
            </div>
            <CardFoot>
              <Button variant="primary" type="submit" disabled={busy}>
                <Save size={ICON_SIZE.sm} />
                {busyAction === t.weather.savingManualBtn ? busyAction : t.weather.manualSaveBtn}
              </Button>
            </CardFoot>
          </form>
        </>
      )}
    </Card>
  );
}

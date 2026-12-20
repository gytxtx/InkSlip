import { useRef, useState } from 'preact/hooks';
import type { Messages } from '../i18n';
import { formatBytes, formatUptime } from '../i18n';
import type { DeviceStatus, Lang, WeatherForm } from '../types';
import { fetchOpenMeteoWeather } from '../utils/openMeteo';
import { maybeConvertTxtToUtf8 } from '../utils/textEncode';
import {
  IconClock,
  IconCloudSun,
  IconFileText,
  IconRefresh,
  IconType,
  IconUpload,
  IconWifi,
} from './Icons';

interface HomeTabProps {
  t: Messages;
  lang: Lang;
  status: DeviceStatus | null;
  loading: boolean;
  onRefresh: () => void;
  onSyncTime: () => void;
  onUploadFiles: (
    files: File[],
    onProgress: (cur: number, total: number, pct: number) => void,
  ) => Promise<boolean>;
  onSyncWeather: (form: WeatherForm) => Promise<boolean>;
  onNotify: (msg: string) => void;
}

const EMPTY_FORECAST = () => [
  { label: '', cond: '', low: '', high: '' },
  { label: '', cond: '', low: '', high: '' },
  { label: '', cond: '', low: '', high: '' },
];

export function HomeTab({
  t,
  lang,
  status,
  loading,
  onRefresh,
  onSyncTime,
  onUploadFiles,
  onSyncWeather,
  onNotify,
}: HomeTabProps) {
  const fileRef = useRef<HTMLInputElement>(null);
  const [files, setFiles] = useState<File[]>([]);
  const [autoUtf8, setAutoUtf8] = useState(true);
  const [dragging, setDragging] = useState(false);
  const [uploadState, setUploadState] = useState<{ cur: number; total: number; pct: number } | null>(null);
  const [wxBusy, setWxBusy] = useState(false);
  const [wxFetching, setWxFetching] = useState(false);
  const [wx, setWx] = useState<WeatherForm>({
    city: '',
    cond: '',
    temp: '',
    min: '',
    max: '',
    humi: '',
    forecast: EMPTY_FORECAST(),
  });

  function addFiles(list: FileList | null) {
    if (!list || !list.length) return;
    const incoming = Array.from(list).filter((f) => {
      const lower = f.name.toLowerCase();
      return lower.endsWith('.txt') || lower.endsWith('.rfnt');
    });
    if (!incoming.length) return;
    setFiles((prev) => {
      const seen = new Set(prev.map((f) => `${f.name}:${f.size}`));
      return [...prev, ...incoming.filter((f) => !seen.has(`${f.name}:${f.size}`))];
    });
  }

  async function handleUpload() {
    if (!files.length || uploadState) return;
    const prepared: File[] = [];
    let transcodedEnc = '';
    for (const f of files) {
      if (autoUtf8 && f.name.toLowerCase().endsWith('.txt')) {
        const res = await maybeConvertTxtToUtf8(f);
        prepared.push(res.file);
        if (res.converted) transcodedEnc = res.sourceEncoding;
      } else {
        prepared.push(f);
      }
    }
    setUploadState({ cur: 1, total: prepared.length, pct: 0 });
    try {
      const ok = await onUploadFiles(prepared, (cur, total, pct) => {
        setUploadState({ cur, total, pct });
      });
      if (ok) {
        if (transcodedEnc) onNotify(`${t.uploadOk} · ${t.transcodedNote(transcodedEnc)}`);
        setFiles([]);
        if (fileRef.current) fileRef.current.value = '';
      }
    } finally {
      setUploadState(null);
    }
  }

  async function handleAutoFetchWeather() {
    if (wxFetching) return;
    const q = wx.city.trim();
    if (!q) {
      onNotify(t.wxAutoFail);
      return;
    }
    setWxFetching(true);
    try {
      const fetched = await fetchOpenMeteoWeather(q, lang);
      setWx(fetched);
      onNotify(t.wxAutoOk);
    } catch {
      onNotify(t.wxAutoFail);
    } finally {
      setWxFetching(false);
    }
  }

  async function handleWeatherSubmit(e: Event) {
    e.preventDefault();
    if (wxBusy) return;
    setWxBusy(true);
    try {
      await onSyncWeather(wx);
    } finally {
      setWxBusy(false);
    }
  }

  function updateForecast(idx: number, field: 'label' | 'cond' | 'low' | 'high', val: string) {
    setWx((prev) => {
      const next = prev.forecast.map((d, i) => (i === idx ? { ...d, [field]: val } : d));
      return { ...prev, forecast: next };
    });
  }

  const heapText = status
    ? `${Math.round(status.heap / 1024)}K${status.maxBlock ? ` / ${Math.round(status.maxBlock / 1024)}K` : ''}`
    : '--';

  const envText = status
    ? `${status.indoorTemp || '--'} ${status.indoorHumi || '--'} · ${status.weather || '--'}`
    : '--';

  const diagText = status
    ? `F${status.fullRefreshes || 0} / P${status.partialRefreshes || 0} · ${status.sessionMin || 0}m`
    : '--';

  const sdPct =
    status && status.sdTotal > 0 ? Math.min(100, Math.round((status.sdUsed * 100) / status.sdTotal)) : 0;
  const fsPct =
    status && status.fsTotal > 0 ? Math.min(100, Math.round((status.fsUsed * 100) / status.fsTotal)) : 0;

  return (
    <div class="stack">
      <section class="card hero-card">
        <div class="hero-top">
          <div class="conn-badge">
            <IconWifi size={16} />
            <span>{status ? (status.ap ? t.modeAp : t.modeLan) : t.devStatus}</span>
          </div>
          <span class="mono muted">{status?.ip || '--'}</span>
        </div>

        <div class="kpi-pair">
          <div class="kpi">
            <span class="muted">{t.battery}</span>
            <strong class="kpi-val">{status ? `${status.bat}%` : '--'}</strong>
          </div>
          <div class="kpi">
            <span class="muted">{t.sdCard}</span>
            <strong class="kpi-val">{status ? (status.sd ? t.sdMounted : t.sdNone) : '--'}</strong>
            {status?.sdDiag && <span class="kpi-sub muted">{status.sdDiag}</span>}
          </div>
        </div>

        {status && (status.sdTotal > 0 || status.fsTotal > 0) && (
          <div class="storage-bars">
            {status.sd && status.sdTotal > 0 && (
              <div class="storage-row">
                <div class="space-head small muted">
                  <span>{t.sdCard}</span>
                  <span class="mono">
                    {formatBytes(status.sdUsed)} / {formatBytes(status.sdTotal)} ({sdPct}%)
                  </span>
                </div>
                <div class="progress-track">
                  <div class="progress-fill" style={`width:${sdPct}%`} />
                </div>
              </div>
            )}
            {status.fsTotal > 0 && (
              <div class="storage-row">
                <div class="space-head small muted">
                  <span>{t.flashStorage}</span>
                  <span class="mono">
                    {formatBytes(status.fsUsed)} / {formatBytes(status.fsTotal)} ({fsPct}%)
                  </span>
                </div>
                <div class="progress-track">
                  <div class="progress-fill" style={`width:${fsPct}%`} />
                </div>
              </div>
            )}
          </div>
        )}

        <div class="stat-grid">
          <div class="stat">
            <span class="muted">{t.freeHeap}</span>
            <b>{heapText}</b>
          </div>
          <div class="stat">
            <span class="muted">{t.activeFont}</span>
            <b class="truncate">{status ? status.font.replace('/fonts/', '') : '--'}</b>
          </div>
          <div class="stat">
            <span class="muted">{t.envStat}</span>
            <b>{envText}</b>
          </div>
          <div class="stat">
            <span class="muted">{t.diagStat}</span>
            <b>
              {diagText}
              {status ? ` (${formatUptime(status.uptimeSec)})` : ''}
            </b>
          </div>
        </div>

        <div class="action-row">
          <button type="button" class="btn-outline" onClick={onSyncTime}>
            <IconClock size={15} />
            <span>{t.syncTime}</span>
          </button>
          <button type="button" class="btn-outline" onClick={onRefresh} disabled={loading}>
            <IconRefresh size={15} />
            <span>{t.refresh}</span>
          </button>
        </div>
      </section>

      <section class="card">
        <div class="card-head">
          <div class="card-title">
            <IconUpload size={16} />
            <h2>{t.quickTransfer}</h2>
          </div>
          {files.length > 0 && (
            <button
              type="button"
              class="btn-link"
              onClick={() => {
                setFiles([]);
                if (fileRef.current) fileRef.current.value = '';
              }}
            >
              {t.clearFiles}
            </button>
          )}
        </div>
        <p class="muted desc">{t.transferDesc}</p>

        <div
          class={`dropzone${dragging ? ' dragging' : ''}`}
          role="button"
          tabIndex={0}
          onClick={() => fileRef.current?.click()}
          onKeyDown={(e) => {
            if (e.key === 'Enter' || e.key === ' ') fileRef.current?.click();
          }}
          onDragOver={(e) => {
            e.preventDefault();
            setDragging(true);
          }}
          onDragLeave={() => setDragging(false)}
          onDrop={(e) => {
            e.preventDefault();
            setDragging(false);
            addFiles(e.dataTransfer?.files || null);
          }}
        >
          <IconUpload size={20} />
          <div class="drop-title">{t.dropHint}</div>
          <div class="muted small">{t.dropSub}</div>
          <input
            ref={fileRef}
            type="file"
            accept=".txt,.rfnt,text/plain"
            multiple
            class="sr-only"
            onChange={(e) => addFiles((e.currentTarget as HTMLInputElement).files)}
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

        {files.length > 0 && (
          <div class="file-queue">
            {files.map((f, idx) => (
              <div class="queue-item" key={`${f.name}-${idx}`}>
                <div class="queue-info">
                  {f.name.toLowerCase().endsWith('.rfnt') ? (
                    <IconType size={15} />
                  ) : (
                    <IconFileText size={15} />
                  )}
                  <span class="truncate">{f.name}</span>
                  <span class="muted small">{formatBytes(f.size)}</span>
                </div>
                <button
                  type="button"
                  class="btn-link"
                  aria-label="Remove"
                  onClick={() => setFiles((prev) => prev.filter((_, i) => i !== idx))}
                >
                  ×
                </button>
              </div>
            ))}
          </div>
        )}

        {uploadState && (
          <div class="upload-bar">
            <div class="small">{t.uploadingIdx(uploadState.cur, uploadState.total, uploadState.pct)}</div>
            <div class="progress-track">
              <div class="progress-fill" style={`width:${uploadState.pct}%`} />
            </div>
          </div>
        )}

        <button
          type="button"
          class="btn-primary full"
          disabled={Boolean(uploadState)}
          onClick={handleUpload}
        >
          {uploadState
            ? t.uploading
            : files.length > 0
              ? t.uploadCount(files.length)
              : t.uploadBtn}
        </button>
      </section>

      <section class="card">
        <div class="card-head">
          <div class="card-title">
            <IconCloudSun size={16} />
            <h2>{t.wxCard}</h2>
          </div>
        </div>
        <form onSubmit={handleWeatherSubmit}>
          <div class="field">
            <label for="wxCity">{t.lblCity}</label>
            <div class="input-with-btn">
              <input
                id="wxCity"
                type="text"
                maxLength={20}
                placeholder="Shanghai / 上海"
                value={wx.city}
                onInput={(e) => setWx({ ...wx, city: e.currentTarget.value })}
              />
              <button
                type="button"
                class="btn-outline"
                disabled={wxFetching}
                onClick={() => void handleAutoFetchWeather()}
              >
                {wxFetching ? t.wxFetching : t.wxAutoBtn}
              </button>
            </div>
          </div>

          <div class="grid2">
            <div class="field">
              <label for="wxCond">{t.lblCond}</label>
              <input
                id="wxCond"
                type="text"
                maxLength={16}
                placeholder="晴 / Clear"
                value={wx.cond}
                onInput={(e) => setWx({ ...wx, cond: e.currentTarget.value })}
              />
            </div>
            <div class="field">
              <label for="wxTemp">{t.lblTemp}</label>
              <input
                id="wxTemp"
                type="number"
                step="0.5"
                placeholder="18"
                value={wx.temp}
                onInput={(e) => setWx({ ...wx, temp: e.currentTarget.value })}
              />
            </div>
            <div class="field">
              <label for="wxMin">{t.lblRange}</label>
              <div class="inline-pair">
                <input
                  id="wxMin"
                  type="number"
                  step="1"
                  placeholder="10"
                  value={wx.min}
                  onInput={(e) => setWx({ ...wx, min: e.currentTarget.value })}
                />
                <input
                  id="wxMax"
                  type="number"
                  step="1"
                  placeholder="22"
                  value={wx.max}
                  onInput={(e) => setWx({ ...wx, max: e.currentTarget.value })}
                />
              </div>
            </div>
            <div class="field">
              <label for="wxHumi">{t.lblHumi}</label>
              <input
                id="wxHumi"
                type="number"
                min={0}
                max={100}
                step="1"
                placeholder="50"
                value={wx.humi}
                onInput={(e) => setWx({ ...wx, humi: e.currentTarget.value })}
              />
            </div>
          </div>

          <div class="field">
            <label>{t.wxForecastTitle}</label>
            <div class="muted small desc">{t.wxForecastHint}</div>
            <div class="forecast-grid">
              {wx.forecast.map((d, idx) => (
                <div class="forecast-row" key={idx}>
                  <input
                    type="text"
                    maxLength={7}
                    placeholder={idx === 0 ? '今天' : idx === 1 ? '明天' : '后天'}
                    value={d.label}
                    onInput={(e) => updateForecast(idx, 'label', e.currentTarget.value)}
                  />
                  <input
                    type="text"
                    maxLength={11}
                    placeholder="晴"
                    value={d.cond}
                    onInput={(e) => updateForecast(idx, 'cond', e.currentTarget.value)}
                  />
                  <input
                    type="number"
                    placeholder="10"
                    value={d.low}
                    onInput={(e) => updateForecast(idx, 'low', e.currentTarget.value)}
                  />
                  <input
                    type="number"
                    placeholder="22"
                    value={d.high}
                    onInput={(e) => updateForecast(idx, 'high', e.currentTarget.value)}
                  />
                </div>
              ))}
            </div>
          </div>

          <button type="submit" class="btn-primary full" disabled={wxBusy}>
            {t.wxBtn}
          </button>
        </form>
      </section>
    </div>
  );
}

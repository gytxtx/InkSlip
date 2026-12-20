import { useEffect, useRef, useState } from 'preact/hooks';
import type { Messages } from '../i18n';
import { formatBytes, formatUptime, weatherCondText, weatherDaySlotText } from '../i18n';
import type {
  ConfirmOptions,
  DeviceActionName,
  DeviceStatus,
  Lang,
  ScreenSnapshot,
  WeatherData,
  WeatherForm,
} from '../types';
import { fetchOpenMeteoWeather } from '../utils/openMeteo';
import { maybeConvertTxtToUtf8 } from '../utils/textEncode';
import { EinkScreenCanvas } from './EinkScreenCanvas';
import { EinkSlipCard } from './EinkSlipCard';
import { InkCheckbox } from './UiPrimitives';
import {
  IconBookmark,
  IconBookOpen,
  IconClock,
  IconCloudSun,
  IconDownload,
  IconEdit,
  IconFileText,
  IconLogOut,
  IconMonitor,
  IconPower,
  IconRefresh,
  IconType,
  IconUpload,
  IconWifi,
  IconX,
} from './Icons';

interface OverviewTabProps {
  t: Messages;
  lang: Lang;
  status: DeviceStatus | null;
  screen: ScreenSnapshot | null;
  loading: boolean;
  screenLoading: boolean;
  onRefresh: () => void;
  onRefreshScreen: () => void;
  onSyncTime: () => void;
  onDeviceAction: (action: DeviceActionName) => Promise<void>;
  onUploadFiles: (
    files: File[],
    onProgress: (cur: number, total: number, pct: number) => void,
  ) => Promise<boolean>;
  onSyncWeather: (form: WeatherForm) => Promise<boolean>;
  onGoLibrary: () => void;
  onNotify: (msg: string) => void;
  onConfirm: (opts: ConfirmOptions) => Promise<boolean>;
}

function emptyForecast() {
  return [
    { label: '', cond: '', low: '', high: '', labelSlot: 0, condCode: 0 },
    { label: '', cond: '', low: '', high: '', labelSlot: 0, condCode: 0 },
    { label: '', cond: '', low: '', high: '', labelSlot: 0, condCode: 0 },
  ];
}

function weatherDataToForm(wd?: WeatherData, lang?: Lang): WeatherForm {
  const fc = emptyForecast();
  if (wd?.forecast) {
    for (let i = 0; i < Math.min(3, wd.forecast.length); i++) {
      const d = wd.forecast[i];
      fc[i] = {
        label: lang ? weatherDaySlotText(lang, d.labelSlot, d.label || '') : d.label || '',
        cond: lang ? weatherCondText(lang, d.condCode, d.cond || '') : d.cond || '',
        low: d.low || '',
        high: d.high || '',
        labelSlot: d.labelSlot ?? 0,
        condCode: d.condCode ?? 0,
      };
    }
  }
  return {
    city: wd?.city || '',
    cond: lang ? weatherCondText(lang, wd?.condCode, wd?.cond || '') : wd?.cond || '',
    condCode: wd?.condCode ?? 0,
    temp: wd?.temp || '',
    min: wd?.min || '',
    max: wd?.max || '',
    humi: wd?.humi || '',
    forecast: fc,
  };
}

export function OverviewTab({
  t,
  lang,
  status,
  screen,
  loading,
  screenLoading,
  onRefresh,
  onRefreshScreen,
  onSyncTime,
  onDeviceAction,
  onUploadFiles,
  onSyncWeather,
  onGoLibrary,
  onNotify,
  onConfirm,
}: OverviewTabProps) {
  const fileRef = useRef<HTMLInputElement>(null);
  const screenCanvasRef = useRef<HTMLCanvasElement | null>(null);
  const [files, setFiles] = useState<File[]>([]);
  const [autoUtf8, setAutoUtf8] = useState(true);
  const [dragging, setDragging] = useState(false);
  const [uploadState, setUploadState] = useState<{ cur: number; total: number; pct: number } | null>(null);
  const [actionBusy, setActionBusy] = useState<DeviceActionName | null>(null);

  // Weather modal + quick sync
  const [wxModalOpen, setWxModalOpen] = useState(false);
  const [wxBusy, setWxBusy] = useState(false);
  const [wxFetching, setWxFetching] = useState(false);
  const [wx, setWx] = useState<WeatherForm>(() => weatherDataToForm(status?.weatherData, lang));

  useEffect(() => {
    if (!wxModalOpen && status?.weatherData) {
      setWx(weatherDataToForm(status.weatherData, lang));
    }
  }, [status?.weatherData, wxModalOpen, lang]);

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
        if (transcodedEnc) onNotify(`${t.uploadOk} | ${t.transcodedNote(transcodedEnc)}`);
        setFiles([]);
        if (fileRef.current) fileRef.current.value = '';
      }
    } finally {
      setUploadState(null);
    }
  }

  function handleExportPng() {
    const cvs = screenCanvasRef.current;
    if (!cvs || !screen) return;
    const url = cvs.toDataURL('image/png');
    const a = document.createElement('a');
    a.href = url;
    a.download = `inkslip-screen-${Date.now()}.png`;
    document.body.appendChild(a);
    a.click();
    a.remove();
    onNotify(t.screenSavedPng);
  }

  async function runAction(action: DeviceActionName) {
    if (actionBusy) return;
    if (action === 'exit_transfer') {
      const ok = await onConfirm({
        title: t.cfmExitTitle,
        message: t.cfmExitMsg,
        confirmLabel: t.actExitTransfer,
      });
      if (!ok) return;
    } else if (action === 'sleep') {
      const ok = await onConfirm({
        title: t.cfmSleepTitle,
        message: t.cfmSleepMsg,
        confirmLabel: t.actSleep,
      });
      if (!ok) return;
    } else if (action === 'storage_clear') {
      const ok = await onConfirm({
        title: t.cfmStorageClearTitle,
        message: t.cfmStorageClearMsg,
        confirmLabel: t.actStorageClear,
      });
      if (!ok) return;
    } else if (action === 'reboot') {
      const ok = await onConfirm({
        title: t.cfmRebootTitle,
        message: t.cfmRebootMsg,
        confirmLabel: t.actReboot,
        danger: true,
      });
      if (!ok) return;
    }
    setActionBusy(action);
    try {
      await onDeviceAction(action);
    } finally {
      setActionBusy(null);
    }
  }

  async function handleAutoFetchWeather(autoPush = false) {
    if (wxFetching || wxBusy) return;
    const q = (autoPush ? status?.weatherData?.city || wx.city : wx.city).trim();
    if (!q) {
      setWxModalOpen(true);
      return;
    }
    setWxFetching(true);
    try {
      const fetched = await fetchOpenMeteoWeather(q, lang);
      setWx(fetched);
      if (autoPush) {
        setWxBusy(true);
        try {
          await onSyncWeather(fetched);
        } finally {
          setWxBusy(false);
        }
      } else {
        onNotify(t.wxAutoOk);
      }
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
      const ok = await onSyncWeather(wx);
      if (ok) setWxModalOpen(false);
    } finally {
      setWxBusy(false);
    }
  }

  function updateForecast(idx: number, field: 'label' | 'cond' | 'low' | 'high', val: string) {
    setWx((prev) => ({
      ...prev,
      forecast: prev.forecast.map((d, i) => {
        if (i !== idx) return d;
        const next = { ...d, [field]: val };
        if (field === 'label') next.labelSlot = 0;
        if (field === 'cond') next.condCode = 0;
        return next;
      }),
    }));
  }

  const heapText = status
    ? `${Math.round(status.heap / 1024)}K${status.maxBlock ? ` / ${Math.round(status.maxBlock / 1024)}K` : ''}`
    : '--';
  const diagText = status
    ? t.diagSummary(status.fullRefreshes || 0, status.partialRefreshes || 0, status.sessionMin || 0)
    : '--';
  const sdPct =
    status && status.sdTotal > 0 ? Math.min(100, Math.round((status.sdUsed * 100) / status.sdTotal)) : 0;
  const fsPct =
    status && status.fsTotal > 0 ? Math.min(100, Math.round((status.fsUsed * 100) / status.fsTotal)) : 0;
  const wd = status?.weatherData;
  const activeBook = status?.activeBook;

  return (
    <div>
      <div class="page-head">
        <div>
          <h1 class="page-title">{t.navOverview}</h1>
          <div class="row-meta mono" style="margin-top:4px;">
            <span class="pill pill-solid">
              <IconWifi size={11} />
              <span>{status ? (status.ap ? t.modeAp : t.modeLan) : t.devStatus}</span>
            </span>
            <span>{status?.ip || '--'}</span>
            {status?.version && <span>v{status.version}</span>}
            {status?.timeText && (
              <span>
                {status.timeText}
                {status.dateText ? ` | ${status.dateText}` : ''}
              </span>
            )}
          </div>
        </div>
        <div class="page-meta">
          <button type="button" class="btn-sm btn-outline" onClick={onSyncTime}>
            <IconClock size={13} />
            <span>{t.syncTime}</span>
          </button>
          <button type="button" class="btn-sm btn-outline" onClick={onRefresh} disabled={loading}>
            <IconRefresh size={13} />
            <span>{t.refresh}</span>
          </button>
        </div>
      </div>

      <div class="bento-grid">
        {/* Left Primary Column: Live Screen + Remote Actions, Now Reading, Weather Summary */}
        <div class="stack">
          <section class="card">
            <div class="card-head">
              <div class="card-title">
                <IconMonitor size={15} />
                <h2>{t.screenTitle}</h2>
                <span class="pill pill-muted mono">{t.screenSub}</span>
              </div>
              <div class="card-actions">
                <button
                  type="button"
                  class="btn-sm btn-subtle"
                  disabled={screenLoading}
                  onClick={onRefreshScreen}
                >
                  <IconRefresh size={13} />
                  <span>{t.screenRefresh}</span>
                </button>
                <button
                  type="button"
                  class="btn-sm btn-outline"
                  disabled={!screen}
                  onClick={handleExportPng}
                >
                  <IconDownload size={13} />
                  <span>{t.screenExportPng}</span>
                </button>
              </div>
            </div>

            <EinkScreenCanvas
              snapshot={screen}
              emptyText={t.screenUnavailable}
              onCanvasReady={(c) => {
                screenCanvasRef.current = c;
              }}
            />

            <div class="remote-grid">
              <button
                type="button"
                class="btn-sm btn-outline"
                disabled={actionBusy !== null}
                onClick={() => void runAction('full_refresh')}
              >
                <IconRefresh size={13} />
                <span>{t.actFullClean}</span>
              </button>
              <button
                type="button"
                class="btn-sm btn-outline"
                disabled={actionBusy !== null}
                onClick={() => void runAction('exit_transfer')}
              >
                <IconLogOut size={13} />
                <span>{t.actExitTransfer}</span>
              </button>
              <button
                type="button"
                class="btn-sm btn-outline"
                disabled={actionBusy !== null}
                onClick={() => void runAction('sleep')}
              >
                <IconPower size={13} />
                <span>{t.actSleep}</span>
              </button>
              <button
                type="button"
                class="btn-sm btn-outline"
                disabled={actionBusy !== null}
                onClick={() => void runAction('storage_clear')}
              >
                <IconMonitor size={13} />
                <span>{t.actStorageClear}</span>
              </button>
              <button
                type="button"
                class="btn-sm btn-danger"
                disabled={actionBusy !== null}
                onClick={() => void runAction('reboot')}
              >
                <IconRefresh size={13} />
                <span>{t.actReboot}</span>
              </button>
            </div>
          </section>

          <section class="card">
            <div class="card-head">
              <div class="card-title">
                <IconBookOpen size={15} />
                <h2>{t.nowReading}</h2>
              </div>
              <button type="button" class="btn-sm btn-subtle" onClick={onGoLibrary}>
                <span>{t.navLibrary}</span>
              </button>
            </div>

            {activeBook ? (
              <div class="reading-spotlight">
                <div class="reading-head">
                  <div class="reading-title truncate">{activeBook.name}</div>
                  <span class="pill pill-solid mono">{activeBook.progressPct}%</span>
                </div>
                <div class="progress-track">
                  <div class="progress-fill" style={`width:${activeBook.progressPct}%`} />
                </div>
                <div class="reading-meta">
                  <span class="row-meta">
                    <span class="pill">{activeBook.sd ? t.badgeSd : t.badgeFlash}</span>
                    <span class="mono">{formatBytes(activeBook.size)}</span>
                    <span class="mono">{activeBook.path}</span>
                  </span>
                  <span class="row-meta mono">
                    <IconBookmark size={12} />
                    <span>{t.bookmarksCount(activeBook.bookmarkCount)}</span>
                  </span>
                </div>
              </div>
            ) : (
              <div class="empty-state muted">{t.noActiveBook}</div>
            )}
          </section>

          <section class="card">
            <div class="card-head">
              <div class="card-title">
                <IconCloudSun size={15} />
                <h2>{t.wxCard}</h2>
              </div>
              <div class="card-actions">
                {wd?.city && (
                  <button
                    type="button"
                    class="btn-sm btn-primary"
                    disabled={wxFetching || wxBusy}
                    onClick={() => void handleAutoFetchWeather(true)}
                  >
                    <span>{wxFetching ? t.wxFetching : t.wxQuickSyncBtn}</span>
                  </button>
                )}
                <button
                  type="button"
                  class="btn-sm btn-outline"
                  onClick={() => {
                    setWx(weatherDataToForm(status?.weatherData, lang));
                    setWxModalOpen(true);
                  }}
                >
                  <IconEdit size={13} />
                  <span>{t.wxEditBtn}</span>
                </button>
              </div>
            </div>

            {wd?.hasData ? (
              <div class="wx-summary">
                <div class="wx-hero">
                  <div>
                    <div style="font-weight:800;font-size:15px;">
                      {wd.city || '--'} | {weatherCondText(lang, wd.condCode, wd.cond) || '--'}
                    </div>
                    <div class="mono muted small" style="margin-top:3px;">
                      {wd.min && wd.max ? `${wd.min}° ~ ${wd.max}°C` : '--'}
                      {wd.humi ? ` | ${t.wxHumiShort(wd.humi)}` : ''}
                    </div>
                  </div>
                  <div class="wx-temp-big mono">{wd.temp ? `${wd.temp}°C` : '--'}</div>
                </div>
                {wd.forecast.length > 0 && (
                  <div class="wx-forecast-strip">
                    {wd.forecast.slice(0, 3).map((d, idx) => (
                      <div class="wx-day-chip" key={idx}>
                        <span style="font-weight:700;">{weatherDaySlotText(lang, d.labelSlot, d.label)}</span>
                        <span class="muted">{weatherCondText(lang, d.condCode, d.cond)}</span>
                        <span class="mono">
                          {d.low}°~{d.high}°
                        </span>
                      </div>
                    ))}
                  </div>
                )}
              </div>
            ) : (
              <div class="empty-state muted">{t.wxNoData}</div>
            )}
          </section>
        </div>

        {/* Right Secondary Column: Telemetry + Quick Transfer */}
        <div class="stack">
          <section class="card">
            <div class="card-head">
              <h2>{t.devStatus}</h2>
              {status && <span class="mono muted small">{formatUptime(status.uptimeSec, lang)}</span>}
            </div>

            <div class="kpi-grid">
              <div class="kpi-box">
                <div class="kpi-label">{t.battery}</div>
                <div class="kpi-value mono">{status ? `${status.bat}%` : '--'}</div>
              </div>
              <div class="kpi-box">
                <div class="kpi-label">{t.indoorEnv}</div>
                <div class="kpi-value mono">{status?.indoorTemp || '--'}</div>
                <div class="kpi-sub mono">{status?.indoorHumi || '--'}</div>
              </div>
            </div>

            {status && (status.sdTotal > 0 || status.fsTotal > 0) && (
              <div class="storage-stack">
                {status.sd && status.sdTotal > 0 && (
                  <div>
                    <div class="space-head small">
                      <span style="font-weight:700;">
                        {t.sdCard}
                        {status.sdDiag ? ` (${status.sdDiag})` : ''}
                      </span>
                      <span class="mono muted">
                        {formatBytes(status.sdUsed)} / {formatBytes(status.sdTotal)} ({sdPct}%)
                      </span>
                    </div>
                    <div class="progress-track">
                      <div class="progress-fill" style={`width:${sdPct}%`} />
                    </div>
                  </div>
                )}
                {status.fsTotal > 0 && (
                  <div>
                    <div class="space-head small">
                      <span style="font-weight:700;">{t.flashStorage}</span>
                      <span class="mono muted">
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

            <div class="kv-grid">
              <div class="kv-item">
                <span>{t.freeHeap}</span>
                <b class="mono">{heapText}</b>
              </div>
              <div class="kv-item">
                <span>{t.activeFont}</span>
                <b class="truncate mono">
                  {status
                    ? status.font
                      ? status.font.replace('/fonts/', '')
                      : `${t.fontBuiltin} (${status.builtinFontPx ?? 12}px)`
                    : '--'}
                </b>
              </div>
              <div class="kv-item">
                <span>{t.diagStat}</span>
                <b class="mono">{diagText}</b>
              </div>
              <div class="kv-item">
                <span>{t.sdCard}</span>
                <b>{status ? (status.sd ? t.sdMounted : t.sdNone) : '--'}</b>
              </div>
            </div>
          </section>

          <section class="card">
            <div class="card-head">
              <div class="card-title">
                <IconUpload size={15} />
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
            <p class="desc">{t.transferDesc}</p>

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
              <IconUpload size={18} />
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

            <InkCheckbox
              checked={autoUtf8}
              label={t.autoUtf8Label}
              onChange={setAutoUtf8}
            />

            {files.length > 0 && (
              <div class="file-queue">
                {files.map((f, idx) => (
                  <div class="queue-item" key={`${f.name}-${idx}`}>
                    <div class="queue-info">
                      {f.name.toLowerCase().endsWith('.rfnt') ? (
                        <IconType size={14} />
                      ) : (
                        <IconFileText size={14} />
                      )}
                      <span class="truncate">{f.name}</span>
                      <span class="muted mono small">{formatBytes(f.size)}</span>
                    </div>
                    <button
                      type="button"
                      class="btn-icon btn-subtle"
                      aria-label={t.ariaRemoveFile}
                      onClick={() => setFiles((prev) => prev.filter((_, i) => i !== idx))}
                    >
                      <IconX size={13} />
                    </button>
                  </div>
                ))}
              </div>
            )}

            {uploadState && (
              <div class="upload-bar">
                <div class="small mono">
                  {t.uploadingIdx(uploadState.cur, uploadState.total, uploadState.pct)}
                </div>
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

          <EinkSlipCard
            t={t}
            hasSleepNote={status?.hasSleepNote}
            hasSleepWallpaper={status?.hasSleepWallpaper}
            onNotify={onNotify}
            onChanged={onRefresh}
          />
        </div>
      </div>

      {/* Weather Edit Modal */}
      {wxModalOpen && (
        <div class="modal-backdrop" role="dialog" aria-modal="true" onClick={() => setWxModalOpen(false)}>
          <div class="modal-card modal-wide" onClick={(e) => e.stopPropagation()}>
            <div class="card-head">
              <h2>{t.wxModalTitle}</h2>
              <button
                type="button"
                class="btn-icon btn-outline"
                aria-label={t.ariaClose}
                onClick={() => setWxModalOpen(false)}
              >
                <IconX size={14} />
              </button>
            </div>
            <form onSubmit={handleWeatherSubmit}>
              <div class="field">
                <label for="wxCity">{t.lblCity}</label>
                <div class="input-with-btn">
                  <input
                    id="wxCity"
                    type="text"
                    maxLength={20}
                    placeholder={t.phCity}
                    value={wx.city}
                    onInput={(e) => setWx({ ...wx, city: e.currentTarget.value })}
                  />
                  <button
                    type="button"
                    class="btn-outline"
                    disabled={wxFetching}
                    onClick={() => void handleAutoFetchWeather(false)}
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
                    placeholder={t.phCond}
                    value={wx.cond}
                    onInput={(e) => setWx({ ...wx, cond: e.currentTarget.value, condCode: 0 })}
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
                        placeholder={
                          idx === 0
                            ? t.weather.day.today
                            : idx === 1
                              ? t.weather.day.tomorrow
                              : t.weather.day.day3
                        }
                        value={d.label}
                        onInput={(e) => updateForecast(idx, 'label', e.currentTarget.value)}
                      />
                      <input
                        type="text"
                        maxLength={11}
                        placeholder={t.weather.cond.clear}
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

              <div class="action-row" style="margin-top:14px;">
                <button
                  type="button"
                  class="btn-outline"
                  onClick={() => setWxModalOpen(false)}
                >
                  {t.fmCancel}
                </button>
                <button type="submit" class="btn-primary" disabled={wxBusy}>
                  {t.wxBtn}
                </button>
              </div>
            </form>
          </div>
        </div>
      )}
    </div>
  );
}

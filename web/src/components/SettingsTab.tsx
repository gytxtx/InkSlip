import { useEffect, useMemo, useRef, useState } from 'preact/hooks';
import { AuthRequiredError, scanWifi, uploadOtaFirmware } from '../api';
import type { Messages } from '../i18n';
import { SUPPORTED_LOCALES, formatBytes } from '../i18n';
import { CONFIG_BACKUP_SCHEMA, configKeys, defaultDeviceConfig, fontSizes, parseConfigBackup } from '../deviceConfig';
import type { ConfirmOptions, ConfigForm, DeviceStatus, Lang, ThemeMode, WifiNetwork } from '../types';
import { triggerBrowserDownload } from '../utils/browser';
import { IconCpu, IconDownload, IconLock, IconRotateCcw, IconUpload, IconWifi } from './Icons';
import { InkSelect } from './UiPrimitives';

interface SettingsTabProps {
  t: Messages;
  status: DeviceStatus | null;
  theme: ThemeMode;
  onThemeChange: (mode: ThemeMode) => void;
  onLanguageChange: (locale: Lang) => Promise<void>;
  onSave: (cfg: ConfigForm) => Promise<boolean>;
  onReset: () => Promise<void>;
  onNotify: (msg: string) => void;
  onConfirm: (opts: ConfirmOptions) => Promise<boolean>;
}

type SettingsSubTab = 'reading' | 'hardware' | 'network' | 'system';

function statusToForm(status: DeviceStatus | null): ConfigForm {
  return { ...(status?.config ?? defaultDeviceConfig), wifiPassword: '' };
}

export function SettingsTab({
  t,
  status,
  theme,
  onThemeChange,
  onLanguageChange,
  onSave,
  onReset,
  onNotify,
  onConfirm,
}: SettingsTabProps) {
  const [subTab, setSubTab] = useState<SettingsSubTab>('reading');
  const baseline = useMemo(() => statusToForm(status), [status]);
  const [form, setForm] = useState<ConfigForm>(baseline);
  const [saving, setSaving] = useState(false);
  const [scanning, setScanning] = useState(false);
  const [networks, setNetworks] = useState<WifiNetwork[]>([]);
  const [otaFile, setOtaFile] = useState<File | null>(null);
  const [otaPct, setOtaPct] = useState<number | null>(null);
  const otaRef = useRef<HTMLInputElement>(null);
  const importRef = useRef<HTMLInputElement>(null);

  useEffect(() => {
    setForm(baseline);
  }, [baseline]);

  const dirtyCount = useMemo(() => {
    let n = form.wifiPassword ? 1 : 0;
    for (const k of configKeys) {
      if (form[k] !== baseline[k]) n++;
    }
    return n;
  }, [form, baseline]);

  const zones = useMemo(() => {
    const opts: Array<{ value: number; label: string }> = [];
    for (let m = -720; m <= 840; m += 15) {
      const abs = Math.abs(m);
      const hh = String(Math.floor(abs / 60)).padStart(2, '0');
      const mm = String(abs % 60).padStart(2, '0');
      opts.push({ value: m, label: `UTC${m < 0 ? '-' : '+'}${hh}:${mm}` });
    }
    return opts;
  }, []);

  function setNum(key: 'fullCleanEveryPages' | 'autoSleepMinutes' | 'batteryCalibrationMv', raw: string) {
    if (raw.trim() === '') return;
    const n = Number(raw);
    if (!Number.isFinite(n)) return;
    setForm((prev) => ({ ...prev, [key]: Math.trunc(n) }));
  }

  async function handleSaveNow() {
    if (saving) return;
    setSaving(true);
    try {
      const ok = await onSave(form);
      if (ok) setForm((prev) => ({ ...prev, wifiPassword: '' }));
    } finally {
      setSaving(false);
    }
  }

  async function handleScanWifi() {
    if (scanning) return;
    setScanning(true);
    try {
      const list = await scanWifi();
      setNetworks(list);
      if (list.length === 0) onNotify(t.scanEmpty);
    } catch (err) {
      if (!(err instanceof AuthRequiredError)) onNotify(t.scanFail);
    } finally {
      setScanning(false);
    }
  }

  async function handleOtaFlash() {
    if (!otaFile || otaPct !== null) return;
    const okConfirm = await onConfirm({
      title: t.otaCfmTitle,
      message: t.otaCfm(otaFile.name, formatBytes(otaFile.size)),
      confirmLabel: t.otaStartBtn,
      danger: true,
    });
    if (!okConfirm) return;
    setOtaPct(0);
    try {
      const res = await uploadOtaFirmware(otaFile, (pct) => setOtaPct(pct));
      if (res.status === 401) return;
      if (res.ok) {
        onNotify(t.otaOk);
        setOtaFile(null);
        if (otaRef.current) otaRef.current.value = '';
      } else {
        onNotify(t.otaFail(res.error || 'unknown'));
      }
    } finally {
      setOtaPct(null);
    }
  }

  function handleExportJson() {
    const config = Object.fromEntries(configKeys.map((key) => [key, form[key]]));
    const payload = {
      schema: CONFIG_BACKUP_SCHEMA,
      exportedAt: new Date().toISOString(),
      firmwareVersion: status?.version || '',
      config,
    };
    const blob = new Blob([JSON.stringify(payload, null, 2)], { type: 'application/json' });
    triggerBrowserDownload(blob, `inkslip-config-${new Date().toISOString().slice(0, 10)}.json`);
    onNotify(t.backupExportOk);
  }

  async function handleImportJson(file: File | null) {
    if (!file) return;
    try {
      const config = parseConfigBackup(JSON.parse(await file.text()));
      if (!config) throw new Error('invalid configuration backup');

      const next: ConfigForm = { ...form, ...config, wifiPassword: '' };
      setSaving(true);
      try {
        const ok = await onSave(next);
        onNotify(ok ? t.backupImportOk : t.backupImportFail);
      } finally {
        setSaving(false);
      }
    } catch {
      onNotify(t.backupImportFail);
    } finally {
      if (importRef.current) importRef.current.value = '';
    }
  }

  return (
    <div class="stack" style={dirtyCount > 0 ? 'padding-bottom:68px;' : undefined}>
      <div class="page-head">
        <h1 class="page-title">{t.settingsTitle}</h1>
        {status?.version && <span class="pill pill-muted mono">v{status.version}</span>}
      </div>

      {/* 4 Sub-tabs */}
      <div class="seg-row seg-4" style="margin-bottom:0;">
        {(
          [
            ['reading', t.setTabReading],
            ['hardware', t.setTabHardware],
            ['network', t.setTabNetwork],
            ['system', t.setTabSystem],
          ] as Array<[SettingsSubTab, string]>
        ).map(([key, label]) => (
          <button
            key={key}
            type="button"
            class={`seg-btn${subTab === key ? ' active' : ''}`}
            onClick={() => setSubTab(key)}
          >
            {label}
          </button>
        ))}
      </div>

      {subTab === 'reading' && (
        <section class="card">
          <div class="card-head">
            <h2>{t.secReading}</h2>
          </div>

          <div class="field">
            <label for="cfgLang">{t.lblLang}</label>
            <InkSelect
              id="cfgLang"
              value={form.locale}
              options={SUPPORTED_LOCALES.map((loc) => ({
                value: loc.code,
                label: loc.nativeName,
              }))}
              onChange={(locale) => {
                setForm((prev) => ({ ...prev, locale }));
                void onLanguageChange(locale);
              }}
            />
          </div>

          <div class="grid2">
            <div class="field">
              <label for="cfgPortrait">{t.lblPortrait}</label>
              <InkSelect
                id="cfgPortrait"
                value={form.readerOrientation}
                options={[
                  { value: 'landscape', label: t.optLand },
                  { value: 'portrait', label: t.optPort },
                ]}
                onChange={(v) => setForm((prev) => ({ ...prev, readerOrientation: v }))}
              />
            </div>
            <div class="field">
              <label for="cfgFontSize">{t.lblFontSize}</label>
              <InkSelect
                id="cfgFontSize"
                value={form.fontSizePx}
                options={fontSizes.map((sz) => ({ value: sz, label: `${sz} px` }))}
                onChange={(v) => setForm((prev) => ({ ...prev, fontSizePx: v }))}
              />
            </div>
          </div>

          <div class="field">
            <label for="cfgLayout">{t.lblLayout}</label>
            <InkSelect
              id="cfgLayout"
              value={form.layoutPreset}
              options={[
                { value: 'standard', label: t.optLayout0 },
                { value: 'compact', label: t.optLayout1 },
                { value: 'comfort', label: t.optLayout2 },
                { value: 'large', label: t.optLayout3 },
              ]}
              onChange={(v) => setForm((prev) => ({ ...prev, layoutPreset: v }))}
            />
          </div>

          <div class="grid2">
            <div class="field">
              <label for="cfgStatusBar">{t.lblStatusBar}</label>
              <InkSelect
                id="cfgStatusBar"
                value={form.showStatusBar ? 1 : 0}
                options={[
                  { value: 1, label: t.optBarShow },
                  { value: 0, label: t.optBarHide },
                ]}
                onChange={(v) => setForm((prev) => ({ ...prev, showStatusBar: v === 1 }))}
              />
            </div>
            <div class="field">
              <label for="cfgInvertDisplay">{t.lblInvertDisplay}</label>
              <InkSelect
                id="cfgInvertDisplay"
                value={form.invertDisplay ? 1 : 0}
                options={[
                  { value: 0, label: t.optOff },
                  { value: 1, label: t.optOn },
                ]}
                onChange={(v) => setForm((prev) => ({ ...prev, invertDisplay: v === 1 }))}
              />
            </div>
          </div>

          <div class="grid2">
            <div class="field">
              <label for="cfgKinsoku">{t.lblKinsoku}</label>
              <InkSelect
                id="cfgKinsoku"
                value={form.kinsoku ? 1 : 0}
                options={[
                  { value: 1, label: t.optOn },
                  { value: 0, label: t.optOff },
                ]}
                onChange={(v) => setForm((prev) => ({ ...prev, kinsoku: v === 1 }))}
              />
            </div>
            <div class="field">
              <label for="cfgWordWrap">{t.lblWordWrap}</label>
              <InkSelect
                id="cfgWordWrap"
                value={form.keepAsciiWords ? 1 : 0}
                options={[
                  { value: 1, label: t.optWrapKeep },
                  { value: 0, label: t.optWrapSplit },
                ]}
                onChange={(v) => setForm((prev) => ({ ...prev, keepAsciiWords: v === 1 }))}
              />
            </div>
          </div>
        </section>
      )}

      {subTab === 'hardware' && (
        <section class="card">
          <div class="card-head">
            <h2>{t.secDisplay}</h2>
          </div>

          <div class="grid2">
            <div class="field">
              <label for="cfgClean">{t.lblClean}</label>
              <input
                id="cfgClean"
                type="number"
                min={1}
                max={50}
                value={form.fullCleanEveryPages}
                onInput={(e) => setNum('fullCleanEveryPages', e.currentTarget.value)}
              />
            </div>
            <div class="field">
              <label for="cfgSleep">{t.lblSleep}</label>
              <input
                id="cfgSleep"
                type="number"
                min={0}
                max={120}
                value={form.autoSleepMinutes}
                onInput={(e) => setNum('autoSleepMinutes', e.currentTarget.value)}
              />
            </div>
          </div>

          <div class="grid2">
            <div class="field">
              <label for="cfgSleepMode">{t.lblSleepMode}</label>
              <InkSelect
                id="cfgSleepMode"
                value={form.sleepMode}
                options={[
                  { value: 'card', label: t.optSleepCard },
                  { value: 'freeze', label: t.optSleepFreeze },
                  { value: 'note', label: t.optSleepNote },
                  { value: 'wallpaper', label: t.optSleepWall },
                ]}
                onChange={(v) => setForm((prev) => ({ ...prev, sleepMode: v }))}
              />
            </div>
            <div class="field">
              <label for="cfgLowPowerIdle">{t.lblLowPowerIdle}</label>
              <InkSelect
                id="cfgLowPowerIdle"
                value={form.lowPowerIdle ? 1 : 0}
                options={[
                  { value: 1, label: t.optOn },
                  { value: 0, label: t.optOff },
                ]}
                onChange={(v) => setForm((prev) => ({ ...prev, lowPowerIdle: v === 1 }))}
              />
            </div>
          </div>

          <div class="grid2">
            <div class="field">
              <label for="cfgRight2s">{t.lblRight2s}</label>
              <InkSelect
                id="cfgRight2s"
                value={form.rightHoldAction}
                options={[
                  { value: 'sleep', label: t.optR2sSleep },
                  { value: 'web-transfer', label: t.optR2sSync },
                  { value: 'full-refresh', label: t.optR2sClean },
                ]}
                onChange={(v) => setForm((prev) => ({ ...prev, rightHoldAction: v }))}
              />
            </div>
            <div class="field">
              <label for="cfgBootPage">{t.lblBootPage}</label>
              <InkSelect
                id="cfgBootPage"
                value={form.startupPage}
                options={[
                  { value: 'mode-select', label: t.optBootModes },
                  { value: 'reader', label: t.optBootReader },
                ]}
                onChange={(v) => setForm((prev) => ({ ...prev, startupPage: v }))}
              />
            </div>
          </div>

          <div class="field">
            <label for="cfgZone">{t.lblZone}</label>
            <InkSelect
              id="cfgZone"
              value={form.utcOffsetMinutes}
              options={zones}
              onChange={(v) => setForm((prev) => ({ ...prev, utcOffsetMinutes: v }))}
            />
          </div>

          <div class="grid2">
            <div class="field">
              <label for="cfgRtcChip">{t.lblRtcChip}</label>
              <InkSelect
                id="cfgRtcChip"
                value={form.rtcChip}
                options={[
                  { value: 'bl8025t', label: t.optRtcBl },
                  { value: 'rx8025t', label: 'RX8025T' },
                ]}
                onChange={(v) => setForm((prev) => ({ ...prev, rtcChip: v }))}
              />
            </div>
            <div class="field">
              <label for="cfgRightPin">{t.lblRightPin}</label>
              <InkSelect
                id="cfgRightPin"
                value={form.rightKeyPin}
                options={[
                  { value: 'auto', label: t.optPinAuto },
                  { value: 'gpio3', label: 'GPIO3 (V2.41+)' },
                  { value: 'gpio5', label: 'GPIO5 (V2.3x)' },
                ]}
                onChange={(v) => setForm((prev) => ({ ...prev, rightKeyPin: v }))}
              />
            </div>
          </div>

          <div class="field">
            <label for="cfgBatCal">{t.lblBatCal}</label>
            <input
              id="cfgBatCal"
              type="number"
              min={-200}
              max={200}
              step={10}
              value={form.batteryCalibrationMv}
              onInput={(e) => setNum('batteryCalibrationMv', e.currentTarget.value)}
            />
          </div>
        </section>
      )}

      {subTab === 'network' && (
        <section class="card">
          <div class="card-head">
            <h2>{t.secNetwork}</h2>
            <button
              type="button"
              class="btn-sm btn-outline"
              disabled={scanning}
              onClick={() => void handleScanWifi()}
            >
              <IconWifi size={13} />
              <span>{scanning ? t.scanningWifi : t.scanWifiBtn}</span>
            </button>
          </div>

          {networks.length > 0 && (
            <div class="wifi-list">
              {networks.map((n) => (
                <button
                  type="button"
                  key={n.ssid}
                  class={`wifi-item${form.wifiSsid === n.ssid ? ' active' : ''}`}
                  onClick={() => setForm((prev) => ({ ...prev, wifiSsid: n.ssid }))}
                >
                  <span class="truncate">{n.ssid}</span>
                  <span class="row-meta mono">
                    {n.enc && <IconLock size={12} />}
                    <span>{n.rssi} dBm</span>
                  </span>
                </button>
              ))}
            </div>
          )}

          <div class="field">
            <label for="cfgSsid">{t.lblSsid}</label>
            <input
              id="cfgSsid"
              type="text"
              maxLength={32}
              placeholder={t.phSsid}
              value={form.wifiSsid}
              onInput={(e) => setForm({ ...form, wifiSsid: e.currentTarget.value })}
            />
          </div>

          <div class="field">
            <label for="cfgPass">{t.lblPass}</label>
            <input
              id="cfgPass"
              type="password"
              maxLength={32}
              placeholder={t.phPass}
              value={form.wifiPassword}
              onInput={(e) => setForm({ ...form, wifiPassword: e.currentTarget.value })}
            />
          </div>

          <div class="field">
            <label for="cfgNtp">{t.lblNtp}</label>
            <input
              id="cfgNtp"
              type="text"
              maxLength={32}
              placeholder={t.phNtp}
              value={form.ntpServer}
              onInput={(e) => setForm({ ...form, ntpServer: e.currentTarget.value })}
            />
          </div>
        </section>
      )}

      {subTab === 'system' && (
        <div class="stack">
          <section class="card">
            <div class="card-head">
              <h2>{t.secWebUi}</h2>
            </div>
            <div class="field">
              <label>{t.lblTheme}</label>
              <div class="seg-row" style="margin-bottom:0;">
                {(['system', 'light', 'dark'] as ThemeMode[]).map((mode) => (
                  <button
                    key={mode}
                    type="button"
                    class={`seg-btn${theme === mode ? ' active' : ''}`}
                    onClick={() => onThemeChange(mode)}
                  >
                    {mode === 'system' ? t.themeSystem : mode === 'light' ? t.themeLight : t.themeDark}
                  </button>
                ))}
              </div>
            </div>
          </section>

          <section class="card">
            <div class="card-head">
              <h2>{t.secBackup}</h2>
            </div>
            <p class="desc">{t.backupDesc}</p>
            <div class="action-row">
              <button type="button" class="btn-outline" onClick={handleExportJson}>
                <IconDownload size={14} />
                <span>{t.backupExportBtn}</span>
              </button>
              <button
                type="button"
                class="btn-outline"
                disabled={saving}
                onClick={() => importRef.current?.click()}
              >
                <IconUpload size={14} />
                <span>{t.backupImportBtn}</span>
              </button>
              <input
                ref={importRef}
                type="file"
                accept=".json,application/json"
                class="sr-only"
                onChange={(e) => void handleImportJson((e.currentTarget as HTMLInputElement).files?.[0] || null)}
              />
            </div>
          </section>

          <section class="card">
            <div class="card-head">
              <div class="card-title">
                <IconCpu size={15} />
                <h2>{t.secOta}</h2>
              </div>
            </div>
            <p class="desc">{t.otaDesc}</p>
            <div class="stack-sm">
              <button
                type="button"
                class="btn-outline full"
                disabled={otaPct !== null}
                onClick={() => otaRef.current?.click()}
              >
                {otaFile ? `${otaFile.name} (${formatBytes(otaFile.size)})` : t.otaPickBtn}
              </button>
              <input
                ref={otaRef}
                type="file"
                accept=".bin"
                class="sr-only"
                onChange={(e) => {
                  const f = (e.currentTarget as HTMLInputElement).files?.[0] || null;
                  setOtaFile(f);
                }}
              />
              {otaPct !== null && (
                <div class="upload-bar">
                  <div class="small mono">{t.otaUploading(otaPct)}</div>
                  <div class="progress-track">
                    <div class="progress-fill" style={`width:${otaPct}%`} />
                  </div>
                </div>
              )}
              <button
                type="button"
                class="btn-danger full"
                disabled={!otaFile || otaPct !== null}
                onClick={() => void handleOtaFlash()}
              >
                {otaPct !== null ? t.otaUploading(otaPct) : t.otaStartBtn}
              </button>
            </div>
          </section>

          <section class="card">
            <div class="card-head">
              <h2>{t.resetCfmTitle}</h2>
            </div>
            <button type="button" class="btn-danger full" onClick={onReset}>
              <IconRotateCcw size={14} />
              <span>{t.resetBtn}</span>
            </button>
          </section>
        </div>
      )}

      {/* Floating Inverted Unsaved Changes Bar */}
      {dirtyCount > 0 && (
        <div class="floating-save-bar" role="status">
          <span class="mono" style="font-weight:700;">
            {t.unsavedHint(dirtyCount)}
          </span>
          <div class="card-actions">
            <button
              type="button"
              class="btn-inv-outline"
              disabled={saving}
              onClick={() => setForm(baseline)}
            >
              {t.discardBtn}
            </button>
            <button
              type="button"
              class="btn-inv-solid"
              disabled={saving}
              onClick={() => void handleSaveNow()}
            >
              {saving ? t.savingBtn : t.saveBtn}
            </button>
          </div>
        </div>
      )}
    </div>
  );
}

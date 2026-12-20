import { useEffect, useMemo, useRef, useState } from 'preact/hooks';
import { scanWifi, uploadOtaFirmware } from '../api';
import type { Messages } from '../i18n';
import { formatBytes } from '../i18n';
import type { ConfigForm, DeviceStatus, ThemeMode, WifiNetwork } from '../types';
import { IconCpu, IconLock, IconWifi } from './Icons';

interface SettingsTabProps {
  t: Messages;
  status: DeviceStatus | null;
  theme: ThemeMode;
  onThemeChange: (mode: ThemeMode) => void;
  onLanguageChange: (lang: 0 | 1) => Promise<void>;
  onSave: (cfg: ConfigForm) => Promise<boolean>;
  onReset: () => Promise<void>;
  onNotify: (msg: string) => void;
}

function statusToForm(s: DeviceStatus | null): ConfigForm {
  return {
    lang: s?.lang ?? 0,
    portrait: s?.portrait ?? 0,
    fontSize: s?.fontSize ?? 16,
    fullClean: s?.fullClean ?? 10,
    autoSleep: s?.autoSleep ?? 10,
    right2s: s?.right2s ?? 0,
    layout: s?.layout ?? 0,
    statusBar: s?.statusBar ?? 1,
    kinsoku: s?.kinsoku ?? 1,
    wordWrap: s?.wordWrap ?? 1,
    bootPage: s?.bootPage ?? 0,
    utcOffsetMinutes: s?.utcOffsetMinutes ?? 480,
    rtcChip: s?.rtcChip ?? 0,
    rightKeyPin: s?.rightKeyPin ?? 0,
    batCalMv: s?.batCalMv ?? 0,
    ssid: s?.ssid ?? '',
    pass: '',
    ntpServer: s?.ntpServer ?? '',
  };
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
}: SettingsTabProps) {
  const [form, setForm] = useState<ConfigForm>(() => statusToForm(status));
  const [saving, setSaving] = useState(false);
  const [scanning, setScanning] = useState(false);
  const [networks, setNetworks] = useState<WifiNetwork[]>([]);
  const [otaFile, setOtaFile] = useState<File | null>(null);
  const [otaPct, setOtaPct] = useState<number | null>(null);
  const otaRef = useRef<HTMLInputElement>(null);

  useEffect(() => {
    setForm(statusToForm(status));
  }, [status]);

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

  function setNum<K extends keyof ConfigForm>(key: K, raw: string) {
    setForm((prev) => ({ ...prev, [key]: Number(raw) }));
  }

  async function handleSubmit(e: Event) {
    e.preventDefault();
    if (saving) return;
    setSaving(true);
    try {
      const ok = await onSave(form);
      if (ok) setForm((prev) => ({ ...prev, pass: '' }));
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
    } catch {
      onNotify(t.scanFail);
    } finally {
      setScanning(false);
    }
  }

  async function handleOtaFlash() {
    if (!otaFile || otaPct !== null) return;
    if (!window.confirm(t.otaCfm(otaFile.name, formatBytes(otaFile.size)))) return;
    setOtaPct(0);
    try {
      const res = await uploadOtaFirmware(otaFile, (pct) => setOtaPct(pct));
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

  return (
    <div class="stack">
      <form class="stack" onSubmit={handleSubmit}>
        <section class="card">
          <div class="card-head">
            <h2>{t.secReading}</h2>
          </div>

          <div class="field">
            <label for="cfgLang">{t.lblLang}</label>
            <select
              id="cfgLang"
              value={form.lang}
              onChange={(e) => {
                const v = (Number(e.currentTarget.value) === 1 ? 1 : 0) as 0 | 1;
                setForm((prev) => ({ ...prev, lang: v }));
                void onLanguageChange(v);
              }}
            >
              <option value={0}>简体中文</option>
              <option value={1}>English</option>
            </select>
          </div>

          <div class="grid2">
            <div class="field">
              <label for="cfgPortrait">{t.lblPortrait}</label>
              <select
                id="cfgPortrait"
                value={form.portrait}
                onChange={(e) => setNum('portrait', e.currentTarget.value)}
              >
                <option value={0}>{t.optLand}</option>
                <option value={1}>{t.optPort}</option>
              </select>
            </div>
            <div class="field">
              <label for="cfgFontSize">{t.lblFontSize}</label>
              <select
                id="cfgFontSize"
                value={form.fontSize}
                onChange={(e) => setNum('fontSize', e.currentTarget.value)}
              >
                {[14, 16, 18, 20, 24].map((sz) => (
                  <option key={sz} value={sz}>
                    {sz} px
                  </option>
                ))}
              </select>
            </div>
          </div>

          <div class="field">
            <label for="cfgLayout">{t.lblLayout}</label>
            <select
              id="cfgLayout"
              value={form.layout}
              onChange={(e) => setNum('layout', e.currentTarget.value)}
            >
              <option value={0}>{t.optLayout0}</option>
              <option value={1}>{t.optLayout1}</option>
              <option value={2}>{t.optLayout2}</option>
              <option value={3}>{t.optLayout3}</option>
            </select>
          </div>

          <div class="field">
            <label for="cfgStatusBar">{t.lblStatusBar}</label>
            <select
              id="cfgStatusBar"
              value={form.statusBar}
              onChange={(e) => setNum('statusBar', e.currentTarget.value)}
            >
              <option value={1}>{t.optBarShow}</option>
              <option value={0}>{t.optBarHide}</option>
            </select>
          </div>

          <div class="grid2">
            <div class="field">
              <label for="cfgKinsoku">{t.lblKinsoku}</label>
              <select
                id="cfgKinsoku"
                value={form.kinsoku}
                onChange={(e) => setNum('kinsoku', e.currentTarget.value)}
              >
                <option value={1}>{t.optOn}</option>
                <option value={0}>{t.optOff}</option>
              </select>
            </div>
            <div class="field">
              <label for="cfgWordWrap">{t.lblWordWrap}</label>
              <select
                id="cfgWordWrap"
                value={form.wordWrap}
                onChange={(e) => setNum('wordWrap', e.currentTarget.value)}
              >
                <option value={1}>{t.optWrapKeep}</option>
                <option value={0}>{t.optWrapSplit}</option>
              </select>
            </div>
          </div>
        </section>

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
                value={form.fullClean}
                onInput={(e) => setNum('fullClean', e.currentTarget.value)}
              />
            </div>
            <div class="field">
              <label for="cfgSleep">{t.lblSleep}</label>
              <input
                id="cfgSleep"
                type="number"
                min={0}
                max={120}
                value={form.autoSleep}
                onInput={(e) => setNum('autoSleep', e.currentTarget.value)}
              />
            </div>
          </div>

          <div class="grid2">
            <div class="field">
              <label for="cfgRight2s">{t.lblRight2s}</label>
              <select
                id="cfgRight2s"
                value={form.right2s}
                onChange={(e) => setNum('right2s', e.currentTarget.value)}
              >
                <option value={0}>{t.optR2sSleep}</option>
                <option value={1}>{t.optR2sSync}</option>
                <option value={2}>{t.optR2sClean}</option>
              </select>
            </div>
            <div class="field">
              <label for="cfgBootPage">{t.lblBootPage}</label>
              <select
                id="cfgBootPage"
                value={form.bootPage}
                onChange={(e) => setNum('bootPage', e.currentTarget.value)}
              >
                <option value={0}>{t.optBootModes}</option>
                <option value={1}>{t.optBootReader}</option>
              </select>
            </div>
          </div>

          <div class="field">
            <label for="cfgZone">{t.lblZone}</label>
            <select
              id="cfgZone"
              value={form.utcOffsetMinutes}
              onChange={(e) => setNum('utcOffsetMinutes', e.currentTarget.value)}
            >
              {zones.map((z) => (
                <option key={z.value} value={z.value}>
                  {z.label}
                </option>
              ))}
            </select>
          </div>

          <div class="grid2">
            <div class="field">
              <label for="cfgRtcChip">{t.lblRtcChip}</label>
              <select
                id="cfgRtcChip"
                value={form.rtcChip}
                onChange={(e) => setNum('rtcChip', e.currentTarget.value)}
              >
                <option value={0}>{t.optRtcBl}</option>
                <option value={1}>RX8025T</option>
              </select>
            </div>
            <div class="field">
              <label for="cfgRightPin">{t.lblRightPin}</label>
              <select
                id="cfgRightPin"
                value={form.rightKeyPin}
                onChange={(e) => setNum('rightKeyPin', e.currentTarget.value)}
              >
                <option value={0}>{t.optPinAuto}</option>
                <option value={3}>GPIO3 (V2.41+)</option>
                <option value={5}>GPIO5 (V2.3x)</option>
              </select>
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
              value={form.batCalMv}
              onInput={(e) => setNum('batCalMv', e.currentTarget.value)}
            />
          </div>
        </section>

        <section class="card">
          <div class="card-head">
            <h2>{t.secNetwork}</h2>
            <button
              type="button"
              class="btn-sm btn-outline"
              disabled={scanning}
              onClick={() => void handleScanWifi()}
            >
              <IconWifi size={14} />
              <span>{scanning ? t.scanningWifi : t.scanWifiBtn}</span>
            </button>
          </div>

          {networks.length > 0 && (
            <div class="wifi-list">
              {networks.map((n) => (
                <button
                  type="button"
                  key={n.ssid}
                  class={`wifi-item${form.ssid === n.ssid ? ' active' : ''}`}
                  onClick={() => setForm((prev) => ({ ...prev, ssid: n.ssid }))}
                >
                  <span class="truncate">{n.ssid}</span>
                  <span class="wifi-meta mono muted small">
                    {n.enc && <IconLock size={12} />}
                    {n.rssi} dBm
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
              placeholder="SSID"
              value={form.ssid}
              onInput={(e) => setForm({ ...form, ssid: e.currentTarget.value })}
            />
          </div>

          <div class="field">
            <label for="cfgPass">{t.lblPass}</label>
            <input
              id="cfgPass"
              type="password"
              maxLength={32}
              placeholder={t.phPass}
              value={form.pass}
              onInput={(e) => setForm({ ...form, pass: e.currentTarget.value })}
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

          <div class="stack-sm">
            <button type="submit" class="btn-primary full" disabled={saving}>
              {saving ? t.savingBtn : t.saveBtn}
            </button>
            <button type="button" class="btn-outline full" onClick={onReset}>
              {t.resetBtn}
            </button>
          </div>
        </section>
      </form>

      <section class="card">
        <div class="card-head">
          <div class="card-title">
            <IconCpu size={16} />
            <h2>{t.secOta}</h2>
          </div>
        </div>
        <p class="muted desc">{t.otaDesc}</p>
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
              <div class="small">{t.otaUploading(otaPct)}</div>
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
          <h2>{t.secWebUi}</h2>
        </div>
        <div class="field">
          <label>{t.lblTheme}</label>
          <div class="seg-row">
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
    </div>
  );
}

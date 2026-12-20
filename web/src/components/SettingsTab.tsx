import { useEffect, useMemo, useRef, useState } from 'preact/hooks';
import { scanWifi, uploadOtaFirmware } from '../api';
import type { Messages } from '../i18n';
import { SUPPORTED_LOCALES, formatBytes, getLocaleInfo, resolveLocale } from '../i18n';
import type { ConfirmOptions, ConfigForm, DeviceStatus, Lang, ThemeMode, WifiNetwork } from '../types';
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

const FORM_KEYS: Array<keyof ConfigForm> = [
  'locale',
  'portrait',
  'fontSize',
  'fullClean',
  'autoSleep',
  'right2s',
  'layout',
  'statusBar',
  'kinsoku',
  'wordWrap',
  'bootPage',
  'utcOffsetMinutes',
  'rtcChip',
  'rightKeyPin',
  'batCalMv',
  'ssid',
  'pass',
  'ntpServer',
];

function statusToForm(s: DeviceStatus | null): ConfigForm {
  const locale = resolveLocale(s?.locale ?? s?.lang);
  return {
    locale,
    lang: getLocaleInfo(locale).legacyId,
    portrait: s?.portrait ?? 0,
    fontSize: s?.fontSize ?? 12,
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

function clampInt(raw: unknown, min: number, max: number, fallback: number): number {
  const n = typeof raw === 'number' ? raw : Number(raw);
  if (!Number.isFinite(n)) return fallback;
  const i = Math.round(n);
  return i < min || i > max ? fallback : i;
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
    let n = 0;
    for (const k of FORM_KEYS) {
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

  function setNum<K extends keyof ConfigForm>(key: K, raw: string) {
    setForm((prev) => ({ ...prev, [key]: Number(raw) }));
  }

  async function handleSaveNow() {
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
    const payload = {
      schema: 'inkslip-config-v1',
      exportedAt: new Date().toISOString(),
      firmwareVersion: status?.version || '',
      config: {
        locale: form.locale,
        lang: getLocaleInfo(form.locale).legacyId,
        portrait: form.portrait,
        fontSize: form.fontSize,
        fullClean: form.fullClean,
        autoSleep: form.autoSleep,
        right2s: form.right2s,
        layout: form.layout,
        statusBar: form.statusBar,
        kinsoku: form.kinsoku,
        wordWrap: form.wordWrap,
        bootPage: form.bootPage,
        utcOffsetMinutes: form.utcOffsetMinutes,
        rtcChip: form.rtcChip,
        rightKeyPin: form.rightKeyPin,
        batCalMv: form.batCalMv,
        ssid: form.ssid,
        ntpServer: form.ntpServer,
      },
    };
    const blob = new Blob([JSON.stringify(payload, null, 2)], { type: 'application/json' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = `inkslip-config-${new Date().toISOString().slice(0, 10)}.json`;
    document.body.appendChild(a);
    a.click();
    a.remove();
    window.setTimeout(() => URL.revokeObjectURL(url), 1000);
    onNotify(t.backupExportOk);
  }

  async function handleImportJson(file: File | null) {
    if (!file) return;
    try {
      const text = await file.text();
      const parsed = JSON.parse(text) as { config?: Record<string, unknown> } & Record<string, unknown>;
      const src = parsed.config && typeof parsed.config === 'object' ? parsed.config : parsed;
      if (!src || typeof src !== 'object') throw new Error('bad schema');

      const rightPinRaw = clampInt(src.rightKeyPin, 0, 5, form.rightKeyPin);
      const rightKeyPin = rightPinRaw === 0 || rightPinRaw === 3 || rightPinRaw === 5 ? rightPinRaw : 0;
      const tzRaw = clampInt(src.utcOffsetMinutes, -720, 840, form.utcOffsetMinutes);
      const utcOffsetMinutes = tzRaw % 15 === 0 ? tzRaw : form.utcOffsetMinutes;

      const nextLocale = resolveLocale(
        typeof src.locale === 'string'
          ? src.locale
          : typeof src.lang === 'number' || typeof src.lang === 'string'
            ? Number(src.lang)
            : form.locale,
      );
      const next: ConfigForm = {
        locale: nextLocale,
        lang: getLocaleInfo(nextLocale).legacyId,
        portrait: clampInt(src.portrait, 0, 1, form.portrait),
        fontSize: clampInt(src.fontSize, 12, 24, form.fontSize),
        fullClean: clampInt(src.fullClean, 1, 50, form.fullClean),
        autoSleep: clampInt(src.autoSleep, 0, 120, form.autoSleep),
        right2s: clampInt(src.right2s, 0, 2, form.right2s),
        layout: clampInt(src.layout, 0, 3, form.layout),
        statusBar: clampInt(src.statusBar, 0, 1, form.statusBar),
        kinsoku: clampInt(src.kinsoku, 0, 1, form.kinsoku),
        wordWrap: clampInt(src.wordWrap, 0, 1, form.wordWrap),
        bootPage: clampInt(src.bootPage, 0, 1, form.bootPage),
        utcOffsetMinutes,
        rtcChip: clampInt(src.rtcChip, 0, 1, form.rtcChip),
        rightKeyPin,
        batCalMv: clampInt(src.batCalMv, -200, 200, form.batCalMv),
        ssid: typeof src.ssid === 'string' ? src.ssid.slice(0, 32) : form.ssid,
        pass: '',
        ntpServer: typeof src.ntpServer === 'string' ? src.ntpServer.trim().slice(0, 32) : form.ntpServer,
      };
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
              onChange={(raw) => {
                const loc = resolveLocale(raw);
                setForm((prev) => ({ ...prev, locale: loc, lang: getLocaleInfo(loc).legacyId }));
                void onLanguageChange(loc);
              }}
            />
          </div>

          <div class="grid2">
            <div class="field">
              <label for="cfgPortrait">{t.lblPortrait}</label>
              <InkSelect
                id="cfgPortrait"
                value={form.portrait}
                options={[
                  { value: 0, label: t.optLand },
                  { value: 1, label: t.optPort },
                ]}
                onChange={(v) => setForm((prev) => ({ ...prev, portrait: v }))}
              />
            </div>
            <div class="field">
              <label for="cfgFontSize">{t.lblFontSize}</label>
              <InkSelect
                id="cfgFontSize"
                value={form.fontSize}
                options={[12, 14, 16, 18, 20, 24].map((sz) => ({ value: sz, label: `${sz} px` }))}
                onChange={(v) => setForm((prev) => ({ ...prev, fontSize: v }))}
              />
            </div>
          </div>

          <div class="field">
            <label for="cfgLayout">{t.lblLayout}</label>
            <InkSelect
              id="cfgLayout"
              value={form.layout}
              options={[
                { value: 0, label: t.optLayout0 },
                { value: 1, label: t.optLayout1 },
                { value: 2, label: t.optLayout2 },
                { value: 3, label: t.optLayout3 },
              ]}
              onChange={(v) => setForm((prev) => ({ ...prev, layout: v }))}
            />
          </div>

          <div class="field">
            <label for="cfgStatusBar">{t.lblStatusBar}</label>
            <InkSelect
              id="cfgStatusBar"
              value={form.statusBar}
              options={[
                { value: 1, label: t.optBarShow },
                { value: 0, label: t.optBarHide },
              ]}
              onChange={(v) => setForm((prev) => ({ ...prev, statusBar: v }))}
            />
          </div>

          <div class="grid2">
            <div class="field">
              <label for="cfgKinsoku">{t.lblKinsoku}</label>
              <InkSelect
                id="cfgKinsoku"
                value={form.kinsoku}
                options={[
                  { value: 1, label: t.optOn },
                  { value: 0, label: t.optOff },
                ]}
                onChange={(v) => setForm((prev) => ({ ...prev, kinsoku: v }))}
              />
            </div>
            <div class="field">
              <label for="cfgWordWrap">{t.lblWordWrap}</label>
              <InkSelect
                id="cfgWordWrap"
                value={form.wordWrap}
                options={[
                  { value: 1, label: t.optWrapKeep },
                  { value: 0, label: t.optWrapSplit },
                ]}
                onChange={(v) => setForm((prev) => ({ ...prev, wordWrap: v }))}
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
              <InkSelect
                id="cfgRight2s"
                value={form.right2s}
                options={[
                  { value: 0, label: t.optR2sSleep },
                  { value: 1, label: t.optR2sSync },
                  { value: 2, label: t.optR2sClean },
                ]}
                onChange={(v) => setForm((prev) => ({ ...prev, right2s: v }))}
              />
            </div>
            <div class="field">
              <label for="cfgBootPage">{t.lblBootPage}</label>
              <InkSelect
                id="cfgBootPage"
                value={form.bootPage}
                options={[
                  { value: 0, label: t.optBootModes },
                  { value: 1, label: t.optBootReader },
                ]}
                onChange={(v) => setForm((prev) => ({ ...prev, bootPage: v }))}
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
                  { value: 0, label: t.optRtcBl },
                  { value: 1, label: 'RX8025T' },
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
                  { value: 0, label: t.optPinAuto },
                  { value: 3, label: 'GPIO3 (V2.41+)' },
                  { value: 5, label: 'GPIO5 (V2.3x)' },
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
              value={form.batCalMv}
              onInput={(e) => setNum('batCalMv', e.currentTarget.value)}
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
                  class={`wifi-item${form.ssid === n.ssid ? ' active' : ''}`}
                  onClick={() => setForm((prev) => ({ ...prev, ssid: n.ssid }))}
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

import { useEffect, useState } from 'preact/hooks';
import { getConfig, patchConfig, resetConfig, scanWifi } from '../api';
import { Clock3, Eye, EyeOff, RotateCcw, Save, Wifi } from '../components/Icons';
import { IconButton, StatusPill } from '../components/Ui';
import {
  PUBLIC_CONFIG_DEFAULTS,
  READER_FONT_SIZES,
  type ConfigPatch,
  type PublicConfig,
  type WifiNetwork,
} from '../generated/schema';
import { SUPPORTED_LOCALES, type ExtraMessages, type Messages } from '../i18n';
import type { ConfirmState, ToastTone } from '../types';
import { formatUtcOffset } from '../utils/format';

interface SettingsPanelProps {
  t: Messages;
  extra: ExtraMessages;
  onConfigLoaded: (cfg: PublicConfig) => void;
  onDirtyChange: (dirty: boolean) => void;
  onToast: (text: string, tone?: ToastTone) => void;
  onConfirm: (dialog: ConfirmState) => void;
}

type SettingsTab = 'reading' | 'display' | 'hardware' | 'network';

export function SettingsPanel({
  t,
  extra,
  onConfigLoaded,
  onDirtyChange,
  onToast,
  onConfirm,
}: SettingsPanelProps) {
  const [tab, setTab] = useState<SettingsTab>('reading');
  const [saved, setSaved] = useState<PublicConfig>(PUBLIC_CONFIG_DEFAULTS);
  const [draft, setDraft] = useState<PublicConfig>(PUBLIC_CONFIG_DEFAULTS);
  const [wifiPass, setWifiPass] = useState('');
  const [showPass, setShowPass] = useState(false);
  const [networks, setNetworks] = useState<WifiNetwork[]>([]);
  const [scanning, setScanning] = useState(false);
  const [saving, setSaving] = useState(false);

  async function load() {
    try {
      const cfg = await getConfig();
      setSaved(cfg);
      setDraft(cfg);
      setWifiPass('');
      onConfigLoaded(cfg);
    } catch {
      onToast(t.common.actionFail, 'err');
    }
  }

  useEffect(() => {
    void load();
    return () => onDirtyChange(false);
  }, []);

  function setField<K extends keyof PublicConfig>(key: K, value: PublicConfig[K]) {
    setDraft((prev) => ({ ...prev, [key]: value }));
  }

  function buildPatch(): ConfigPatch {
    const patch: Record<string, unknown> = {};
    for (const key of Object.keys(draft) as (keyof PublicConfig)[]) {
      if (draft[key] !== saved[key]) {
        patch[key] = draft[key];
      }
    }
    if (wifiPass.length > 0) {
      patch.wifiPass = wifiPass;
    }
    return patch as ConfigPatch;
  }

  const patch = buildPatch();
  const dirtyCount = Object.keys(patch).length;

  useEffect(() => {
    onDirtyChange(dirtyCount > 0);
  }, [dirtyCount, onDirtyChange]);

  async function handleSave() {
    if (dirtyCount === 0) return;
    setSaving(true);
    try {
      await patchConfig(patch);
      setSaved(draft);
      setWifiPass('');
      onConfigLoaded(draft);
      onToast(t.settings.saved, 'ok');
    } catch {
      onToast(t.settings.saveFail, 'err');
    } finally {
      setSaving(false);
    }
  }

  function handleReset() {
    onConfirm({
      title: t.settings.resetCfmTitle,
      message: t.settings.resetCfmMsg,
      danger: true,
      onConfirm: async () => {
        try {
          await resetConfig();
          onToast(t.settings.resetOk, 'ok');
          await load();
        } catch {
          onToast(t.settings.resetFail, 'err');
        }
      },
    });
  }

  async function handleScanWifi() {
    setScanning(true);
    try {
      const res = await scanWifi();
      setNetworks(res.networks);
      if (res.networks.length === 0) onToast(t.settings.scanEmpty, 'info');
    } catch {
      onToast(t.settings.scanFail, 'err');
    } finally {
      setScanning(false);
    }
  }

  function applyBrowserTimezone() {
    const offset = -new Date().getTimezoneOffset();
    const clamped = Math.max(-720, Math.min(840, Math.round(offset / 15) * 15));
    setField('utcOffsetMinutes', clamped);
  }

  return (
    <div className="card">
      <div className="toolbar">
        <div className="sub-tabs">
          <button
            type="button"
            className={`path-tab${tab === 'reading' ? ' active' : ''}`}
            onClick={() => setTab('reading')}
          >
            {t.settings.tabReading}
          </button>
          <button
            type="button"
            className={`path-tab${tab === 'display' ? ' active' : ''}`}
            onClick={() => setTab('display')}
          >
            {t.settings.secDisplay}
          </button>
          <button
            type="button"
            className={`path-tab${tab === 'hardware' ? ' active' : ''}`}
            onClick={() => setTab('hardware')}
          >
            {t.settings.tabHardware}
          </button>
          <button
            type="button"
            className={`path-tab${tab === 'network' ? ' active' : ''}`}
            onClick={() => setTab('network')}
          >
            {t.settings.tabNetwork}
          </button>
        </div>
        {dirtyCount > 0 && (
          <StatusPill tone="amber">{t.settings.unsavedHint(dirtyCount)}</StatusPill>
        )}
      </div>

      {tab === 'reading' && (
        <div className="form-grid">
          <div className="settings-group-title">{extra.secTypography}</div>
          <div className="field">
            <label>{t.settings.lblFontSize}</label>
            <select
              className="select"
              value={draft.fontPixelSize}
              onChange={(e) => setField('fontPixelSize', Number(e.currentTarget.value))}
            >
              {READER_FONT_SIZES.map((sz) => (
                <option key={sz} value={sz}>
                  {t.settings.fontSizeOption(sz)}
                </option>
              ))}
            </select>
          </div>
          <div className="field">
            <label>{t.settings.lblLayout}</label>
            <select
              className="select"
              value={draft.layout}
              onChange={(e) => setField('layout', e.currentTarget.value as PublicConfig['layout'])}
            >
              <option value="standard">{t.settings.optLayoutStd}</option>
              <option value="compact">{t.settings.optLayoutCmp}</option>
              <option value="comfort">{t.settings.optLayoutCmf}</option>
              <option value="large">{t.settings.optLayoutLrg}</option>
            </select>
          </div>
          <div className="field">
            <label>{t.settings.lblOrientation}</label>
            <select
              className="select"
              value={draft.orientation}
              onChange={(e) =>
                setField('orientation', e.currentTarget.value as PublicConfig['orientation'])
              }
            >
              <option value="landscape">{t.settings.optLand}</option>
              <option value="portrait">{t.settings.optPort}</option>
            </select>
          </div>
          <div className="field">
            <label>{t.settings.lblLang}</label>
            <select
              className="select"
              value={draft.locale}
              onChange={(e) => setField('locale', e.currentTarget.value as PublicConfig['locale'])}
            >
              {SUPPORTED_LOCALES.map((item) => (
                <option key={item.code} value={item.code}>
                  {item.nativeName}
                </option>
              ))}
            </select>
          </div>
          <label className="check-field">
            <span>{t.settings.lblKinsoku}</span>
            <input
              type="checkbox"
              checked={draft.enableKinsoku}
              onChange={(e) => setField('enableKinsoku', e.currentTarget.checked)}
            />
          </label>
          <label className="check-field">
            <span>{t.settings.lblWordWrap}</span>
            <input
              type="checkbox"
              checked={draft.wrapAsciiWords}
              onChange={(e) => setField('wrapAsciiWords', e.currentTarget.checked)}
            />
          </label>

          <div className="settings-group-title">{extra.secReadingBehavior}</div>
          <div className="field">
            <label>{t.settings.lblAutoTurn}</label>
            <select
              className="select"
              value={draft.autoTurnSeconds}
              onChange={(e) => setField('autoTurnSeconds', Number(e.currentTarget.value))}
            >
              <option value={0}>{t.common.off}</option>
              {[10, 15, 20, 25, 30, 45, 60, 90, 120].map((v) => (
                <option key={v} value={v}>
                  {t.settings.autoTurnOption(v)}
                </option>
              ))}
            </select>
          </div>
          <div className="field">
            <label>{t.settings.lblStartupScreen}</label>
            <select
              className="select"
              value={draft.startupScreen}
              onChange={(e) =>
                setField('startupScreen', e.currentTarget.value as PublicConfig['startupScreen'])
              }
            >
              <option value="launcher">{t.settings.optStartupLauncher}</option>
              <option value="reader">{t.settings.optStartupReader}</option>
              <option value="last">{t.settings.optStartupLast}</option>
            </select>
          </div>
        </div>
      )}

      {tab === 'display' && (
        <div className="form-grid">
          <div className="settings-group-title">{extra.secRefresh}</div>
          <div className="field">
            <label>{t.settings.lblFullClean}</label>
            <input
              className="input"
              type="number"
              min={1}
              max={100}
              value={draft.fullCleanEveryPages}
              onInput={(e) => setField('fullCleanEveryPages', Number(e.currentTarget.value))}
            />
          </div>
          <div className="field">
            <label>{t.settings.lblBatteryDisplay}</label>
            <select
              className="select"
              value={draft.batteryDisplay}
              onChange={(e) =>
                setField('batteryDisplay', e.currentTarget.value as PublicConfig['batteryDisplay'])
              }
            >
              <option value="icon_percent">{t.settings.optBatIconPercent}</option>
              <option value="icon">{t.settings.optBatIcon}</option>
              <option value="percent">{t.settings.optBatPercent}</option>
              <option value="voltage">{t.settings.optBatVoltage}</option>
            </select>
          </div>
          <div className="field">
            <label>{t.settings.lblStandbyMode}</label>
            <select
              className="select"
              value={draft.standbyMode}
              onChange={(e) =>
                setField('standbyMode', e.currentTarget.value as PublicConfig['standbyMode'])
              }
            >
              <option value="progress_card">{t.settings.optStandbyCard}</option>
              <option value="freeze_page">{t.settings.optStandbyFreeze}</option>
              <option value="memo_slip">{t.settings.optStandbyMemo}</option>
              <option value="wallpaper">{t.settings.optStandbyWall}</option>
            </select>
          </div>
          <div className="field">
            <label>{t.settings.lblClockClean}</label>
            <input
              className="input"
              type="number"
              min={1}
              max={120}
              value={draft.clockCleanMinutes}
              onInput={(e) => setField('clockCleanMinutes', Number(e.currentTarget.value))}
            />
          </div>
          <label className="check-field">
            <span>{t.settings.lblInvertDisplay}</span>
            <input
              type="checkbox"
              checked={draft.invertDisplay}
              onChange={(e) => setField('invertDisplay', e.currentTarget.checked)}
            />
          </label>
          <label className="check-field">
            <span>{t.settings.lblClock12Hour}</span>
            <input
              type="checkbox"
              checked={draft.clock12Hour}
              onChange={(e) => setField('clock12Hour', e.currentTarget.checked)}
            />
          </label>
          <label className="check-field">
            <span>{t.settings.lblClockMinimal}</span>
            <input
              type="checkbox"
              checked={draft.clockMinimal}
              onChange={(e) => setField('clockMinimal', e.currentTarget.checked)}
            />
          </label>

          <div className="settings-group-title">{extra.secSystemBar}</div>
          <label className="check-field full">
            <span>{t.settings.lblSystemBar}</span>
            <input
              type="checkbox"
              checked={draft.showSystemBar}
              onChange={(e) => setField('showSystemBar', e.currentTarget.checked)}
            />
          </label>
          <label className="check-field">
            <span>{t.settings.lblBarClock}</span>
            <input
              type="checkbox"
              checked={draft.showBarClock}
              onChange={(e) => setField('showBarClock', e.currentTarget.checked)}
            />
          </label>
          <label className="check-field">
            <span>{t.settings.lblBarStorage}</span>
            <input
              type="checkbox"
              checked={draft.showBarStorage}
              onChange={(e) => setField('showBarStorage', e.currentTarget.checked)}
            />
          </label>
          <label className="check-field">
            <span>{t.settings.lblBarNetwork}</span>
            <input
              type="checkbox"
              checked={draft.showBarNetwork}
              onChange={(e) => setField('showBarNetwork', e.currentTarget.checked)}
            />
          </label>
          <label className="check-field">
            <span>{t.settings.lblBarBattery}</span>
            <input
              type="checkbox"
              checked={draft.showBarBattery}
              onChange={(e) => setField('showBarBattery', e.currentTarget.checked)}
            />
          </label>
        </div>
      )}

      {tab === 'hardware' && (
        <div className="form-grid">
          <div className="settings-group-title">{extra.secPowerHardware}</div>
          <div className="field">
            <label>{t.settings.lblAutoSleep}</label>
            <input
              className="input"
              type="number"
              min={0}
              max={120}
              value={draft.autoSleepMinutes}
              onInput={(e) => setField('autoSleepMinutes', Number(e.currentTarget.value))}
            />
          </div>
          <div className="field">
            <label>{t.settings.lblQuickHold}</label>
            <select
              className="select"
              value={draft.quickHoldAction}
              onChange={(e) =>
                setField('quickHoldAction', e.currentTarget.value as PublicConfig['quickHoldAction'])
              }
            >
              <option value="sleep">{t.settings.optQuickSleep}</option>
              <option value="transfer">{t.settings.optQuickTransfer}</option>
              <option value="full_clean">{t.settings.optQuickClean}</option>
            </select>
          </div>
          <div className="field">
            <label>{t.settings.lblRtcChip}</label>
            <select
              className="select"
              value={draft.rtcChip}
              onChange={(e) => setField('rtcChip', e.currentTarget.value as PublicConfig['rtcChip'])}
            >
              <option value="bl8025t">{t.settings.optRtcBl}</option>
              <option value="rx8025t">{t.settings.optRtcRx}</option>
            </select>
          </div>
          <div className="field">
            <label>{t.settings.lblRightKeyPin}</label>
            <select
              className="select"
              value={draft.rightKeyPin}
              onChange={(e) =>
                setField('rightKeyPin', e.currentTarget.value as PublicConfig['rightKeyPin'])
              }
            >
              <option value="auto">{t.settings.optPinAuto}</option>
              <option value="gpio3">GPIO3</option>
              <option value="gpio5">GPIO5</option>
            </select>
          </div>
          <div className="field">
            <label>{t.settings.lblBatCal}</label>
            <input
              className="input"
              type="number"
              min={-500}
              max={500}
              value={draft.batteryCalMv}
              onInput={(e) => setField('batteryCalMv', Number(e.currentTarget.value))}
            />
          </div>
          <label className="check-field">
            <span>{t.settings.lblLowPowerIdle}</span>
            <input
              type="checkbox"
              checked={draft.lowPowerIdle}
              onChange={(e) => setField('lowPowerIdle', e.currentTarget.checked)}
            />
          </label>

          <div className="settings-group-title">{extra.secTimeRegion}</div>
          <div className="field">
            <label>
              <span>{t.settings.lblZone}</span>
              <span className="tz-badge">{formatUtcOffset(draft.utcOffsetMinutes)}</span>
            </label>
            <div className="input-action-wrap">
              <input
                className="input"
                type="number"
                min={-720}
                max={840}
                step={15}
                value={draft.utcOffsetMinutes}
                onInput={(e) => setField('utcOffsetMinutes', Number(e.currentTarget.value))}
              />
              <button
                type="button"
                className="button secondary"
                title={extra.useBrowserTz}
                onClick={applyBrowserTimezone}
              >
                <Clock3 size={14} />
                {extra.useBrowserTz}
              </button>
            </div>
          </div>
          <div className="field">
            <label>{t.settings.lblTimeRegion}</label>
            <select
              className="select"
              value={draft.timeRegion}
              onChange={(e) =>
                setField('timeRegion', e.currentTarget.value as PublicConfig['timeRegion'])
              }
            >
              <option value="fixed">{t.settings.optRegionFixed}</option>
              <option value="Asia/Shanghai">{t.settings.regionShanghai}</option>
              <option value="Europe/Berlin">{t.settings.regionBerlin}</option>
            </select>
          </div>
        </div>
      )}

      {tab === 'network' && (
        <>
          <div className="hint-bar">{t.settings.networkHint}</div>
          <div className="form-grid">
            <div className="settings-group-title">{extra.secWifi}</div>
            <div className="field">
              <label>{t.settings.lblSsid}</label>
              <input
                className="input"
                maxLength={32}
                value={draft.wifiSsid}
                placeholder={t.settings.phSsid}
                onInput={(e) => setField('wifiSsid', e.currentTarget.value)}
              />
            </div>
            <div className="field">
              <label>{t.settings.lblPass}</label>
              <div className="input-action-wrap">
                <input
                  className="input"
                  type={showPass ? 'text' : 'password'}
                  maxLength={64}
                  value={wifiPass}
                  placeholder={t.settings.phPass}
                  onInput={(e) => setWifiPass(e.currentTarget.value)}
                />
                <IconButton
                  label={showPass ? extra.hidePassword : extra.showPassword}
                  onClick={() => setShowPass((v) => !v)}
                >
                  {showPass ? <EyeOff size={15} /> : <Eye size={15} />}
                </IconButton>
              </div>
            </div>
            <div className="field full">
              <div className="section-bar">
                <button
                  type="button"
                  className="button secondary"
                  disabled={scanning}
                  onClick={() => void handleScanWifi()}
                >
                  <Wifi size={14} />
                  {scanning ? t.settings.scanningWifi : t.settings.scanWifiBtn}
                </button>
              </div>
              {networks.length > 0 && (
                <div className="card" style={{ marginTop: '8px' }}>
                  {networks.map((net) => (
                    <div className="file-row" key={`${net.ssid}-${net.channel}`}>
                      <button
                        type="button"
                        className="file-name"
                        onClick={() => {
                          if (!net.ssid) return;
                          setField('wifiSsid', net.ssid);
                          onToast(t.settings.wifiSelected(net.ssid), 'info');
                        }}
                      >
                        <Wifi size={14} />
                        <span className="file-name-body">
                          <span className="file-name-text">
                            {net.ssid || t.settings.hiddenSsid}
                          </span>
                          <small className="file-meta">
                            {net.rssi} dBm / {t.settings.channel(net.channel)}
                          </small>
                        </span>
                      </button>
                      <span className="file-size">{net.rssi} dBm</span>
                      <span className="file-size">{t.settings.channel(net.channel)}</span>
                    </div>
                  ))}
                </div>
              )}
            </div>

            <div className="settings-group-title">{extra.secTimeSync}</div>
            <div className="field">
              <label>{t.settings.lblNtp}</label>
              <input
                className="input"
                maxLength={47}
                value={draft.ntpServer}
                placeholder={t.settings.phNtp}
                onInput={(e) => setField('ntpServer', e.currentTarget.value)}
              />
            </div>
            <label className="check-field">
              <span>{t.settings.lblAutoSntp}</span>
              <input
                type="checkbox"
                checked={draft.autoSyncTime}
                onChange={(e) => setField('autoSyncTime', e.currentTarget.checked)}
              />
            </label>
          </div>
        </>
      )}

      <div className="card-foot">
        <button
          type="button"
          className="button danger"
          style={{ marginRight: 'auto' }}
          onClick={handleReset}
          disabled={saving}
        >
          <RotateCcw size={14} />
          {t.settings.resetBtn}
        </button>
        {dirtyCount > 0 && (
          <button
            type="button"
            className="button secondary"
            disabled={saving}
            onClick={() => {
              setDraft(saved);
              setWifiPass('');
            }}
          >
            {t.settings.discardBtn}
          </button>
        )}
        <button
          type="button"
          className="button primary"
          disabled={dirtyCount === 0 || saving}
          onClick={() => void handleSave()}
        >
          <Save size={14} />
          {saving ? t.settings.savingBtn : t.settings.saveBtn}
        </button>
      </div>
    </div>
  );
}

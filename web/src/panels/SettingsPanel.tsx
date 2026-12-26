import { useEffect, useState } from 'preact/hooks';
import {
  forgetWifi,
  getConfig,
  listWifiNetworks,
  patchConfig,
  resetConfig,
  scanWifi,
  setActiveWifi,
} from '../api';
import { RotateCcw, Save, ICON_SIZE } from '../components/Icons';
import { Button } from '../components/ui/Button';
import { Card, CardFoot } from '../components/ui/Card';
import { Badge } from '../components/ui/Feedback';
import { Tabs, type TabItem } from '../components/ui/Tabs';
import {
  CONFIG_FIELD_SPECS,
  PUBLIC_CONFIG_DEFAULTS,
  type ConfigPatch,
  type PublicConfig,
  type WifiNetwork,
  type WifiSavedNetwork,
} from '../generated/schema';
import type { Messages } from '../i18n';
import type { ConfirmState, ToastTone } from '../types';
import { utf8ByteLength } from '../utils/format';
import { apiErrorText } from '../utils/errors';
import { DisplayTab } from './settings/DisplayTab';
import { HardwareTab } from './settings/HardwareTab';
import { NetworkTab } from './settings/NetworkTab';
import { PowerTab } from './settings/PowerTab';
import { ReadingTab } from './settings/ReadingTab';
import { SystemTab } from './settings/SystemTab';
import { TimeTab } from './settings/TimeTab';
import type { FieldErrors, SettingsTabKey } from './settings/types';

interface SettingsPanelProps {
  t: Messages;
  onConfigLoaded: (cfg: PublicConfig) => void;
  onDirtyChange: (dirty: boolean) => void;
  onToast: (text: string, tone?: ToastTone) => void;
  onConfirm: (dialog: ConfirmState) => void;
}

function validateConfig(draft: PublicConfig, wifiPassword: string, t: Messages): FieldErrors {
  const errors: FieldErrors = {};
  for (const spec of CONFIG_FIELD_SPECS) {
    if (spec.access === 'write_only' && spec.id === 'wifiPassword' && spec.maxLength !== undefined) {
      if (utf8ByteLength(wifiPassword) > spec.maxLength) {
        errors.wifiPassword = t.settings.invalidText(spec.maxLength);
      }
      continue;
    }
    if (spec.access !== 'public') continue;
    const key = spec.id as keyof PublicConfig;
    const value = draft[key];
    if (spec.type === 'u8' || spec.type === 'u16' || spec.type === 'i16' || spec.type === 'u32') {
      const num = Number(value);
      const min = spec.min ?? 0;
      const max = spec.max ?? Number.MAX_SAFE_INTEGER;
      if (!Number.isInteger(num) || num < min || num > max) {
        errors[key] = t.settings.invalidNumber(min, max);
      }
    } else if (spec.type === 'text' && typeof value === 'string' && spec.maxLength !== undefined) {
      if (utf8ByteLength(value) > spec.maxLength) {
        errors[key] = t.settings.invalidText(spec.maxLength);
      }
    }
  }
  return errors;
}

function splitConfigPatch(patch: Record<string, unknown>, maxBytes = 480): ConfigPatch[] {
  const chunks: ConfigPatch[] = [];
  let current: Record<string, unknown> = {};
  for (const [k, v] of Object.entries(patch)) {
    const candidate = { ...current, [k]: v };
    if (Object.keys(current).length > 0 && utf8ByteLength(JSON.stringify(candidate)) > maxBytes) {
      chunks.push(current as ConfigPatch);
      current = { [k]: v };
    } else {
      current = candidate;
    }
  }
  if (Object.keys(current).length > 0) chunks.push(current as ConfigPatch);
  return chunks;
}

export function SettingsPanel({
  t,
  onConfigLoaded,
  onDirtyChange,
  onToast,
  onConfirm,
}: SettingsPanelProps) {
  const [tab, setTab] = useState<SettingsTabKey>('reading');
  const [saved, setSaved] = useState<PublicConfig>(PUBLIC_CONFIG_DEFAULTS);
  const [draft, setDraft] = useState<PublicConfig>(PUBLIC_CONFIG_DEFAULTS);
  const [wifiPassword, setWifiPassword] = useState('');
  const [showPassword, setShowPassword] = useState(false);
  const [networks, setNetworks] = useState<WifiNetwork[]>([]);
  const [savedNetworks, setSavedNetworks] = useState<WifiSavedNetwork[]>([]);
  const [maxSavedNetworks, setMaxSavedNetworks] = useState(4);
  const [scanning, setScanning] = useState(false);
  const [saving, setSaving] = useState(false);
  const [resetting, setResetting] = useState(false);
  const [wifiBusySsid, setWifiBusySsid] = useState<string | null>(null);

  async function loadSavedWifi() {
    try {
      const res = await listWifiNetworks();
      setSavedNetworks(res.networks);
      setMaxSavedNetworks(res.maxNetworks);
    } catch {
      setSavedNetworks([]);
    }
  }

  async function load() {
    try {
      const cfg = await getConfig();
      setSaved(cfg);
      setDraft(cfg);
      setWifiPassword('');
      onConfigLoaded(cfg);
      await loadSavedWifi();
    } catch (err) {
      onToast(apiErrorText(t, err, t.common.actionFail), 'err');
    }
  }

  useEffect(() => {
    void load();
    return () => onDirtyChange(false);
  }, []);

  function setField<K extends keyof PublicConfig>(key: K, value: PublicConfig[K]) {
    setDraft((prev) => ({ ...prev, [key]: value }));
  }

  const errors = validateConfig(draft, wifiPassword, t);
  const errorCount = Object.keys(errors).length;

  const patch: Record<string, unknown> = {};
  for (const key of Object.keys(draft) as (keyof PublicConfig)[]) {
    if (draft[key] !== saved[key]) patch[key] = draft[key];
  }
  if (wifiPassword.length > 0) patch.wifiPassword = wifiPassword;
  const dirtyCount = Object.keys(patch).length;
  const canSave = dirtyCount > 0 && errorCount === 0 && !saving;

  useEffect(() => {
    onDirtyChange(dirtyCount > 0);
  }, [dirtyCount, onDirtyChange]);

  async function handleSave() {
    if (!canSave) return;
    setSaving(true);
    try {
      for (const chunk of splitConfigPatch(patch)) {
        await patchConfig(chunk);
      }
      setSaved(draft);
      setWifiPassword('');
      onConfigLoaded(draft);
      await loadSavedWifi();
      onToast(t.settings.saved, 'ok');
    } catch (err) {
      onToast(apiErrorText(t, err, t.settings.saveFail), 'err');
    } finally {
      setSaving(false);
    }
  }

  function handleReset() {
    onConfirm({
      title: t.settings.resetCfmTitle,
      message: t.settings.resetCfmMsg,
      danger: true,
      busyLabel: t.settings.resettingBtn,
      onConfirm: async () => {
        setResetting(true);
        try {
          await resetConfig();
          onToast(t.settings.resetOk, 'ok');
          await load();
        } catch (err) {
          onToast(apiErrorText(t, err, t.settings.resetFail), 'err');
        } finally {
          setResetting(false);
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
    } catch (err) {
      onToast(apiErrorText(t, err, t.settings.scanFail), 'err');
    } finally {
      setScanning(false);
    }
  }

  function pickNetwork(ssid: string) {
    setField('wifiSsid', ssid);
    onToast(t.settings.wifiSelected(ssid), 'info');
  }

  async function handleSelectNetwork(ssid: string) {
    setWifiBusySsid(ssid);
    try {
      await setActiveWifi(ssid);
      const cfg = await getConfig();
      setSaved((prev) => ({ ...prev, wifiSsid: cfg.wifiSsid }));
      setDraft((prev) => ({ ...prev, wifiSsid: cfg.wifiSsid }));
      onConfigLoaded(cfg);
      await loadSavedWifi();
      onToast(t.settings.savedWifiUsed, 'ok');
    } catch (err) {
      onToast(apiErrorText(t, err, t.settings.savedWifiSelectFail), 'err');
    } finally {
      setWifiBusySsid(null);
    }
  }

  function handleForgetNetwork(ssid: string) {
    onConfirm({
      title: t.settings.cfmForgetWifiTitle,
      message: t.settings.cfmForgetWifiMsg(ssid),
      danger: true,
      busyLabel: t.settings.wifiBusy,
      onConfirm: async () => {
        setWifiBusySsid(ssid);
        try {
          await forgetWifi(ssid);
          const cfg = await getConfig();
          setSaved((prev) => ({ ...prev, wifiSsid: cfg.wifiSsid }));
          setDraft((prev) => ({ ...prev, wifiSsid: cfg.wifiSsid }));
          onConfigLoaded(cfg);
          await loadSavedWifi();
          onToast(t.settings.savedWifiForgot, 'ok');
        } catch (err) {
          onToast(apiErrorText(t, err, t.settings.savedWifiForgetFail), 'err');
        } finally {
          setWifiBusySsid(null);
        }
      },
    });
  }

  const tabItems: TabItem<SettingsTabKey>[] = [
    { id: 'reading', label: t.settings.tabReading },
    { id: 'display', label: t.settings.tabDisplay },
    { id: 'time', label: t.settings.tabTime },
    { id: 'network', label: t.settings.tabNetwork },
    { id: 'power', label: t.settings.tabPower },
    { id: 'hardware', label: t.settings.tabHardware },
    { id: 'system', label: t.settings.tabSystem },
  ];

  const formProps = { t, draft, setField, errors };

  return (
    <Card class="settings-card">
      <div class="card-toolbar">
        <Tabs items={tabItems} value={tab} onChange={setTab} label={t.settings.title} />
        {errorCount > 0 ? (
          <Badge tone="danger">{t.settings.fixErrors(errorCount)}</Badge>
        ) : (
          dirtyCount > 0 && <Badge tone="amber">{t.settings.unsavedHint(dirtyCount)}</Badge>
        )}
      </div>

      {tab === 'reading' && <ReadingTab {...formProps} />}
      {tab === 'display' && <DisplayTab {...formProps} />}
      {tab === 'time' && <TimeTab {...formProps} />}
      {tab === 'network' && (
        <NetworkTab
          {...formProps}
          wifiPassword={wifiPassword}
          onWifiPasswordChange={setWifiPassword}
          showPassword={showPassword}
          onToggleShowPassword={() => setShowPassword((v) => !v)}
          networks={networks}
          scanning={scanning}
          onScan={() => void handleScanWifi()}
          onPickNetwork={pickNetwork}
          savedNetworks={savedNetworks}
          maxSavedNetworks={maxSavedNetworks}
          wifiBusySsid={wifiBusySsid}
          onSelectNetwork={(ssid) => void handleSelectNetwork(ssid)}
          onForgetNetwork={handleForgetNetwork}
        />
      )}
      {tab === 'power' && <PowerTab {...formProps} />}
      {tab === 'hardware' && <HardwareTab {...formProps} />}
      {tab === 'system' && <SystemTab {...formProps} />}

      <CardFoot>
        <Button
          variant="secondary"
          class="push"
          disabled={saving || resetting || wifiBusySsid !== null}
          title={t.settings.resetCfmMsg}
          onClick={handleReset}
        >
          <RotateCcw size={ICON_SIZE.sm} />
          {resetting ? t.settings.resettingBtn : t.settings.resetBtn}
        </Button>
        {dirtyCount > 0 && (
          <Button
            disabled={saving}
            onClick={() => {
              setDraft(saved);
              setWifiPassword('');
            }}
          >
            {t.settings.discardBtn}
          </Button>
        )}
        <Button
          variant="primary"
          disabled={!canSave}
          title={errorCount > 0 ? t.settings.fixErrors(errorCount) : undefined}
          onClick={() => void handleSave()}
        >
          <Save size={ICON_SIZE.sm} />
          {saving ? t.settings.savingBtn : t.settings.saveBtn}
        </Button>
      </CardFoot>
    </Card>
  );
}

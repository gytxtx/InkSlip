import { useEffect, useState } from 'preact/hooks';
import { getConfig, patchConfig, resetConfig, scanWifi } from '../api';
import { RotateCcw, Save } from '../components/Icons';
import { Button } from '../components/ui/Button';
import { Card, CardFoot } from '../components/ui/Card';
import { Badge } from '../components/ui/Feedback';
import { Tabs, type TabItem } from '../components/ui/Tabs';
import {
  PUBLIC_CONFIG_DEFAULTS,
  type ConfigPatch,
  type PublicConfig,
  type WifiNetwork,
} from '../generated/schema';
import type { ExtraMessages, Messages } from '../i18n';
import type { ConfirmState, ToastTone } from '../types';
import { DisplayTab } from './settings/DisplayTab';
import { HardwareTab } from './settings/HardwareTab';
import { NetworkTab } from './settings/NetworkTab';
import { ReadingTab } from './settings/ReadingTab';
import type { SettingsTabKey } from './settings/types';

interface SettingsPanelProps {
  t: Messages;
  extra: ExtraMessages;
  onConfigLoaded: (cfg: PublicConfig) => void;
  onDirtyChange: (dirty: boolean) => void;
  onToast: (text: string, tone?: ToastTone) => void;
  onConfirm: (dialog: ConfirmState) => void;
}

export function SettingsPanel({
  t,
  extra,
  onConfigLoaded,
  onDirtyChange,
  onToast,
  onConfirm,
}: SettingsPanelProps) {
  const [tab, setTab] = useState<SettingsTabKey>('reading');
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

  const patch: Record<string, unknown> = {};
  for (const key of Object.keys(draft) as (keyof PublicConfig)[]) {
    if (draft[key] !== saved[key]) patch[key] = draft[key];
  }
  if (wifiPass.length > 0) patch.wifiPass = wifiPass;
  const dirtyCount = Object.keys(patch).length;

  useEffect(() => {
    onDirtyChange(dirtyCount > 0);
  }, [dirtyCount, onDirtyChange]);

  async function handleSave() {
    if (dirtyCount === 0) return;
    setSaving(true);
    try {
      await patchConfig(patch as ConfigPatch);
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

  function pickNetwork(ssid: string) {
    setField('wifiSsid', ssid);
    onToast(t.settings.wifiSelected(ssid), 'info');
  }

  const tabItems: TabItem<SettingsTabKey>[] = [
    { id: 'reading', label: t.settings.tabReading },
    { id: 'display', label: t.settings.secDisplay },
    { id: 'hardware', label: t.settings.tabHardware },
    { id: 'network', label: t.settings.tabNetwork },
  ];

  const formProps = { t, extra, draft, setField };

  return (
    <Card>
      <div class="card-toolbar">
        <Tabs items={tabItems} value={tab} onChange={setTab} label={t.settings.title} />
        {dirtyCount > 0 && (
          <Badge tone="amber">{t.settings.unsavedHint(dirtyCount)}</Badge>
        )}
      </div>

      {tab === 'reading' && <ReadingTab {...formProps} />}
      {tab === 'display' && <DisplayTab {...formProps} />}
      {tab === 'hardware' && <HardwareTab {...formProps} />}
      {tab === 'network' && (
        <NetworkTab
          {...formProps}
          wifiPass={wifiPass}
          onWifiPassChange={setWifiPass}
          showPass={showPass}
          onToggleShowPass={() => setShowPass((v) => !v)}
          networks={networks}
          scanning={scanning}
          onScan={() => void handleScanWifi()}
          onPickNetwork={pickNetwork}
        />
      )}

      <CardFoot>
        <Button variant="danger" class="push" disabled={saving} onClick={handleReset}>
          <RotateCcw size={14} />
          {t.settings.resetBtn}
        </Button>
        {dirtyCount > 0 && (
          <Button
            disabled={saving}
            onClick={() => {
              setDraft(saved);
              setWifiPass('');
            }}
          >
            {t.settings.discardBtn}
          </Button>
        )}
        <Button
          variant="primary"
          disabled={dirtyCount === 0 || saving}
          onClick={() => void handleSave()}
        >
          <Save size={14} />
          {saving ? t.settings.savingBtn : t.settings.saveBtn}
        </Button>
      </CardFoot>
    </Card>
  );
}

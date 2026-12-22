import { Eye, EyeOff, Wifi } from '../../components/Icons';
import { Button, IconButton } from '../../components/ui/Button';
import { FieldGroup, TextField, ToggleField } from '../../components/ui/Form';
import type { NetworkTabProps } from './types';

export function NetworkTab({
  t,
  draft,
  setField,
  wifiPass,
  onWifiPassChange,
  showPass,
  onToggleShowPass,
  networks,
  scanning,
  onScan,
  onPickNetwork,
}: NetworkTabProps) {
  return (
    <>
      <p class="note">{t.settings.networkHint}</p>
      <div class="form-grid">
        <FieldGroup title={t.settings.secWifi} />

        <TextField
          label={t.settings.lblSsid}
          value={draft.wifiSsid}
          maxLength={32}
          placeholder={t.settings.phSsid}
          onInput={(value) => setField('wifiSsid', value)}
        />
        <div class="field">
          <label class="field-label" for="settings-wifi-pass">
            <span>{t.settings.lblPass}</span>
          </label>
          <div class="input-row">
            <input
              id="settings-wifi-pass"
              class="input"
              type={showPass ? 'text' : 'password'}
              maxLength={64}
              value={wifiPass}
              placeholder={t.settings.phPass}
              autoComplete="new-password"
              onInput={(event) => onWifiPassChange(event.currentTarget.value)}
            />
            <IconButton
              label={showPass ? t.settings.hidePassword : t.settings.showPassword}
              onClick={onToggleShowPass}
            >
              {showPass ? <EyeOff size={15} /> : <Eye size={15} />}
            </IconButton>
          </div>
        </div>

        <div class="field field--full">
          <div class="files-row">
            <Button disabled={scanning} onClick={onScan}>
              <Wifi size={14} />
              {scanning ? t.settings.scanningWifi : t.settings.scanWifiBtn}
            </Button>
          </div>
          {networks.length > 0 && (
            <div class="card">
              <div class="rows">
                {networks.map((net) => (
                  <div class="row" key={`${net.ssid}-${net.channel}`}>
                    <button
                      type="button"
                      class="row-name"
                      disabled={!net.ssid}
                      onClick={() => onPickNetwork(net.ssid)}
                    >
                      <Wifi size={14} class="row-icon" />
                      <span class="row-body">
                        <span class="row-title">
                          {net.ssid || t.settings.hiddenSsid}
                        </span>
                        <span class="row-meta">
                          {net.rssi} dBm / {t.settings.channel(net.channel)}
                        </span>
                      </span>
                    </button>
                    <span class="row-size">{net.rssi} dBm</span>
                    <span class="row-size">{t.settings.channel(net.channel)}</span>
                  </div>
                ))}
              </div>
            </div>
          )}
        </div>

        <FieldGroup title={t.settings.secTimeSync} />

        <TextField
          label={t.settings.lblNtp}
          value={draft.ntpServer}
          maxLength={47}
          placeholder={t.settings.phNtp}
          onInput={(value) => setField('ntpServer', value)}
        />
        <ToggleField
          label={t.settings.lblAutoSntp}
          checked={draft.autoSyncTime}
          onChange={(checked) => setField('autoSyncTime', checked)}
        />
      </div>
    </>
  );
}

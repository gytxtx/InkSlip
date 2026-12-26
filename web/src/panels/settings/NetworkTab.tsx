import { Eye, EyeOff, Lock, Wifi, ICON_SIZE } from '../../components/Icons';
import { Badge } from '../../components/ui/Feedback';
import { Button, IconButton } from '../../components/ui/Button';
import { FieldGroup, TextField, ToggleField } from '../../components/ui/Form';
import type { NetworkTabProps } from './types';

export function NetworkTab({
  t,
  draft,
  setField,
  errors,
  wifiPassword,
  onWifiPasswordChange,
  showPassword,
  onToggleShowPassword,
  networks,
  scanning,
  onScan,
  onPickNetwork,
  savedNetworks,
  maxSavedNetworks,
  wifiBusySsid,
  onSelectNetwork,
  onForgetNetwork,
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
          hint={t.settings.hintSsid}
          error={errors.wifiSsid}
          onInput={(value) => setField('wifiSsid', value)}
        />
        <div class="field">
          <label class="field-label" for="settings-wifi-pass">
            <span>{t.settings.lblPass}</span>
          </label>
          <div class="input-row">
            <input
              id="settings-wifi-pass"
              class={`input${errors.wifiPassword ? ' input--error' : ''}`}
              type={showPassword ? 'text' : 'password'}
              maxLength={64}
              value={wifiPassword}
              placeholder={t.settings.phPass}
              autoComplete="new-password"
              onInput={(event) => onWifiPasswordChange(event.currentTarget.value)}
            />
            <IconButton
              label={showPassword ? t.settings.hidePassword : t.settings.showPassword}
              onClick={onToggleShowPassword}
            >
              {showPassword ? <EyeOff size={ICON_SIZE.md} /> : <Eye size={ICON_SIZE.md} />}
            </IconButton>
          </div>
          {errors.wifiPassword ? (
            <span class="field-error" role="alert">
              {errors.wifiPassword}
            </span>
          ) : (
            <span class="field-hint">{t.settings.hintPass}</span>
          )}
        </div>
        <ToggleField
          full
          label={t.settings.lblWifiAutoConnect}
          description={t.settings.hintWifiAutoConnect}
          checked={draft.wifiAutoConnectEnabled}
          onChange={(checked) => setField('wifiAutoConnectEnabled', checked)}
        />

        <div class="field field--full">
          <div class="files-row">
            <Button disabled={scanning} onClick={onScan}>
              <Wifi size={ICON_SIZE.sm} />
              {scanning ? t.settings.scanningWifi : t.settings.scanWifiBtn}
            </Button>
          </div>
          {networks.length > 0 && (
            <div class="card wifi-card">
              <div class="rows">
                {networks.map((net) => (
                  <button
                    type="button"
                    class="wifi-row"
                    key={`${net.ssid}-${net.channel}`}
                    disabled={!net.ssid}
                    onClick={() => onPickNetwork(net.ssid)}
                  >
                    <Wifi size={ICON_SIZE.md} class="row-icon" />
                    <span class="row-body">
                      <span class="row-title">{net.ssid || t.settings.hiddenSsid}</span>
                      <span class="row-meta">
                        {net.rssi} dBm / {t.settings.channel(net.channel)}
                      </span>
                    </span>
                    {net.encrypted && (
                      <span class="row-badges">
                        <span class="wifi-lock" title={t.settings.encryptedNetwork}>
                          <Lock size={ICON_SIZE.xs} />
                          <span class="sr-only">{t.settings.encryptedNetwork}</span>
                        </span>
                      </span>
                    )}
                  </button>
                ))}
              </div>
            </div>
          )}
        </div>

        <FieldGroup
          title={t.settings.secSavedWifi}
          description={t.settings.hintSavedWifi(maxSavedNetworks)}
        />
        <div class="field field--full">
          {savedNetworks.length === 0 ? (
            <span class="field-hint">{t.settings.savedWifiEmpty}</span>
          ) : (
            <div class="card wifi-card">
              <div class="rows">
                {savedNetworks.map((net) => (
                  <div class="wifi-row" key={net.ssid}>
                    <Wifi size={ICON_SIZE.md} class="row-icon" />
                    <span class="row-body">
                      <span class="row-title">{net.ssid}</span>
                      {net.active && <Badge tone="teal">{t.settings.savedWifiActive}</Badge>}
                    </span>
                    <span class="wifi-actions">
                      <Button
                        size="sm"
                        disabled={net.active || wifiBusySsid !== null}
                        onClick={() => onSelectNetwork(net.ssid)}
                      >
                        {wifiBusySsid === net.ssid ? t.settings.wifiBusy : t.settings.savedWifiUse}
                      </Button>
                      <Button
                        size="sm"
                        variant="danger"
                        disabled={wifiBusySsid !== null}
                        onClick={() => onForgetNetwork(net.ssid)}
                      >
                        {t.settings.savedWifiForget}
                      </Button>
                    </span>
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
          hint={t.settings.hintNtp}
          error={errors.ntpServer}
          onInput={(value) => setField('ntpServer', value)}
        />
        <ToggleField
          label={t.settings.lblAutoSntp}
          description={t.settings.hintAutoSntp}
          checked={draft.autoTimeSyncEnabled}
          onChange={(checked) => setField('autoTimeSyncEnabled', checked)}
        />
      </div>
    </>
  );
}

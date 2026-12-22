import { Clock3 } from '../../components/Icons';
import { Button } from '../../components/ui/Button';
import { FieldGroup, SelectField, TextField, ToggleField } from '../../components/ui/Form';
import type { PublicConfig } from '../../generated/schema';
import { formatUtcOffset } from '../../utils/format';
import type { SettingsFormProps } from './types';

export function HardwareTab({ t, draft, setField }: SettingsFormProps) {
  function applyBrowserTimezone() {
    const offset = -new Date().getTimezoneOffset();
    const clamped = Math.max(-720, Math.min(840, Math.round(offset / 15) * 15));
    setField('utcOffsetMinutes', clamped);
  }

  return (
    <div class="form-grid">
      <FieldGroup title={t.settings.secPowerHardware} />

      <TextField
        label={t.settings.lblAutoSleep}
        type="number"
        min={0}
        max={120}
        value={draft.autoSleepMinutes}
        onInput={(value) => setField('autoSleepMinutes', Number(value))}
      />
      <SelectField
        label={t.settings.lblQuickHold}
        value={draft.quickHoldAction}
        options={[
          { value: 'sleep', label: t.settings.optQuickSleep },
          { value: 'transfer', label: t.settings.optQuickTransfer },
          { value: 'full_clean', label: t.settings.optQuickClean },
        ]}
        onChange={(value) =>
          setField('quickHoldAction', value as PublicConfig['quickHoldAction'])
        }
      />
      <SelectField
        label={t.settings.lblRtcChip}
        value={draft.rtcChip}
        options={[
          { value: 'bl8025t', label: t.settings.optRtcBl },
          { value: 'rx8025t', label: t.settings.optRtcRx },
        ]}
        onChange={(value) => setField('rtcChip', value as PublicConfig['rtcChip'])}
      />
      <SelectField
        label={t.settings.lblRightKeyPin}
        value={draft.rightKeyPin}
        options={[
          { value: 'auto', label: t.settings.optPinAuto },
          { value: 'gpio3', label: 'GPIO3' },
          { value: 'gpio5', label: 'GPIO5' },
        ]}
        onChange={(value) => setField('rightKeyPin', value as PublicConfig['rightKeyPin'])}
      />
      <TextField
        label={t.settings.lblBatCal}
        type="number"
        min={-500}
        max={500}
        value={draft.batteryCalMv}
        onInput={(value) => setField('batteryCalMv', Number(value))}
      />
      <ToggleField
        label={t.settings.lblLowPowerIdle}
        checked={draft.lowPowerIdle}
        onChange={(checked) => setField('lowPowerIdle', checked)}
      />
      <ToggleField
        label={t.settings.lblSdEnabled}
        checked={draft.sdEnabled}
        onChange={(checked) => setField('sdEnabled', checked)}
      />
      <SelectField
        label={t.settings.lblSdMaxFreq}
        value={draft.sdMaxFreq}
        options={[
          { value: '4mhz', label: t.settings.optSd4MHz },
          { value: '1mhz', label: t.settings.optSd1MHz },
          { value: '400khz', label: t.settings.optSd400kHz },
        ]}
        onChange={(value) => setField('sdMaxFreq', value as PublicConfig['sdMaxFreq'])}
      />
      <SelectField
        label={t.settings.lblFileManagerMode}
        value={draft.fileManagerMode}
        options={[
          { value: 'directory', label: t.settings.optFmDirectory },
          { value: 'simple', label: t.settings.optFmSimple },
        ]}
        onChange={(value) =>
          setField('fileManagerMode', value as PublicConfig['fileManagerMode'])
        }
      />

      <FieldGroup title={t.settings.secTimeRegion} />

      <div class="field">
        <label class="field-label" for="settings-tz-offset">
          <span>{t.settings.lblZone}</span>
          <span class="tz-badge">{formatUtcOffset(draft.utcOffsetMinutes)}</span>
        </label>
        <div class="input-row">
          <input
            id="settings-tz-offset"
            class="input"
            type="number"
            min={-720}
            max={840}
            step={15}
            value={draft.utcOffsetMinutes}
            onInput={(event) => setField('utcOffsetMinutes', Number(event.currentTarget.value))}
          />
          <Button title={t.settings.useBrowserTz} onClick={applyBrowserTimezone}>
            <Clock3 size={14} />
            {t.settings.useBrowserTz}
          </Button>
        </div>
      </div>
      <SelectField
        label={t.settings.lblTimeRegion}
        value={draft.timeRegion}
        options={[
          { value: 'fixed', label: t.settings.optRegionFixed },
          { value: 'Asia/Shanghai', label: t.settings.regionShanghai },
          { value: 'Europe/Berlin', label: t.settings.regionBerlin },
        ]}
        onChange={(value) => setField('timeRegion', value as PublicConfig['timeRegion'])}
      />
    </div>
  );
}

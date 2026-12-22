import { FieldGroup, SelectField, TextField, ToggleField } from '../../components/ui/Form';
import type { PublicConfig } from '../../generated/schema';
import type { SettingsFormProps } from './types';

export function HardwareTab({ t, draft, setField, errors }: SettingsFormProps) {
  return (
    <div class="form-grid">
      <FieldGroup title={t.settings.secHardware} />

      <SelectField
        label={t.settings.lblQuickHold}
        value={draft.quickHoldAction}
        hint={t.settings.hintQuickHold}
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
        label={t.settings.lblRightKeyPin}
        value={draft.rightKeyPin}
        hint={t.settings.hintRightKeyPin}
        options={[
          { value: 'auto', label: t.settings.optPinAuto },
          { value: 'gpio3', label: 'GPIO3' },
          { value: 'gpio5', label: 'GPIO5' },
        ]}
        onChange={(value) => setField('rightKeyPin', value as PublicConfig['rightKeyPin'])}
      />
      <SelectField
        label={t.settings.lblRtcChip}
        value={draft.rtcChip}
        hint={t.settings.hintRtcChip}
        options={[
          { value: 'bl8025t', label: t.settings.optRtcBl },
          { value: 'rx8025t', label: t.settings.optRtcRx },
        ]}
        onChange={(value) => setField('rtcChip', value as PublicConfig['rtcChip'])}
      />
      <TextField
        label={t.settings.lblBatCal}
        type="number"
        min={-500}
        max={500}
        suffix={t.settings.unitMv}
        value={draft.batteryCalibrationMv}
        hint={t.settings.hintBatCal}
        error={errors.batteryCalibrationMv}
        onInput={(value) => setField('batteryCalibrationMv', Number(value))}
      />

      <FieldGroup title={t.settings.secStorage} />

      <ToggleField
        full
        label={t.settings.lblSdEnabled}
        description={t.settings.hintSdEnabled}
        checked={draft.sdEnabled}
        onChange={(checked) => setField('sdEnabled', checked)}
      />
      <SelectField
        label={t.settings.lblSdMaxFreq}
        value={draft.sdMaxFrequency}
        hint={t.settings.hintSdMaxFreq}
        options={[
          { value: '4mhz', label: t.settings.optSd4MHz },
          { value: '1mhz', label: t.settings.optSd1MHz },
          { value: '400khz', label: t.settings.optSd400kHz },
        ]}
        onChange={(value) =>
          setField('sdMaxFrequency', value as PublicConfig['sdMaxFrequency'])
        }
      />
    </div>
  );
}

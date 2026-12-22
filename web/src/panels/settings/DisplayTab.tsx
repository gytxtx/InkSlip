import { FieldGroup, SelectField, TextField, ToggleField } from '../../components/ui/Form';
import type { PublicConfig } from '../../generated/schema';
import type { SettingsFormProps } from './types';

export function DisplayTab({ t, draft, setField, errors }: SettingsFormProps) {
  return (
    <div class="form-grid">
      <FieldGroup title={t.settings.secRefresh} />

      <TextField
        label={t.settings.lblFullClean}
        type="number"
        min={1}
        max={100}
        suffix={t.settings.unitPages}
        value={draft.fullCleanIntervalPages}
        hint={t.settings.hintFullClean}
        error={errors.fullCleanIntervalPages}
        onInput={(value) => setField('fullCleanIntervalPages', Number(value))}
      />
      <SelectField
        label={t.settings.lblBatteryDisplay}
        value={draft.batteryDisplay}
        hint={t.settings.hintBatteryDisplay}
        options={[
          { value: 'icon_percent', label: t.settings.optBatIconPercent },
          { value: 'icon', label: t.settings.optBatIcon },
          { value: 'percent', label: t.settings.optBatPercent },
          { value: 'voltage', label: t.settings.optBatVoltage },
        ]}
        onChange={(value) =>
          setField('batteryDisplay', value as PublicConfig['batteryDisplay'])
        }
      />
      <ToggleField
        full
        label={t.settings.lblInvertDisplay}
        description={t.settings.hintInvertDisplay}
        checked={draft.invertDisplayEnabled}
        onChange={(checked) => setField('invertDisplayEnabled', checked)}
      />

      <FieldGroup title={t.settings.secSystemBar} description={t.settings.hintSystemBarItems} />

      <ToggleField
        label={t.settings.lblBarClock}
        checked={draft.systemBarClockEnabled}
        onChange={(checked) => setField('systemBarClockEnabled', checked)}
      />
      <ToggleField
        label={t.settings.lblBarStorage}
        checked={draft.systemBarSdEnabled}
        onChange={(checked) => setField('systemBarSdEnabled', checked)}
      />
      <ToggleField
        label={t.settings.lblBarNetwork}
        checked={draft.systemBarNetworkEnabled}
        onChange={(checked) => setField('systemBarNetworkEnabled', checked)}
      />
      <ToggleField
        label={t.settings.lblBarBattery}
        checked={draft.systemBarBatteryEnabled}
        onChange={(checked) => setField('systemBarBatteryEnabled', checked)}
      />
    </div>
  );
}

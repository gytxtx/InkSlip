import { FieldGroup, SelectField, TextField, ToggleField } from '../../components/ui/Form';
import type { PublicConfig } from '../../generated/schema';
import type { SettingsFormProps } from './types';

export function DisplayTab({ t, draft, setField }: SettingsFormProps) {
  return (
    <div class="form-grid">
      <FieldGroup title={t.settings.secRefresh} />

      <TextField
        label={t.settings.lblFullClean}
        type="number"
        min={1}
        max={100}
        value={draft.fullCleanEveryPages}
        onInput={(value) => setField('fullCleanEveryPages', Number(value))}
      />
      <SelectField
        label={t.settings.lblBatteryDisplay}
        value={draft.batteryDisplay}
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
      <SelectField
        label={t.settings.lblStandbyMode}
        value={draft.standbyMode}
        options={[
          { value: 'progress_card', label: t.settings.optStandbyCard },
          { value: 'freeze_page', label: t.settings.optStandbyFreeze },
          { value: 'memo_slip', label: t.settings.optStandbyMemo },
          { value: 'wallpaper', label: t.settings.optStandbyWall },
        ]}
        onChange={(value) => setField('standbyMode', value as PublicConfig['standbyMode'])}
      />
      <TextField
        label={t.settings.lblClockClean}
        type="number"
        min={1}
        max={120}
        value={draft.clockCleanMinutes}
        onInput={(value) => setField('clockCleanMinutes', Number(value))}
      />
      <ToggleField
        label={t.settings.lblInvertDisplay}
        checked={draft.invertDisplay}
        onChange={(checked) => setField('invertDisplay', checked)}
      />
      <ToggleField
        label={t.settings.lblClock12Hour}
        checked={draft.clock12Hour}
        onChange={(checked) => setField('clock12Hour', checked)}
      />
      <ToggleField
        label={t.settings.lblClockMinimal}
        checked={draft.clockMinimal}
        onChange={(checked) => setField('clockMinimal', checked)}
      />

      <FieldGroup title={t.settings.secSystemBar} />

      <ToggleField
        full
        label={t.settings.lblSystemBar}
        checked={draft.showSystemBar}
        onChange={(checked) => setField('showSystemBar', checked)}
      />
      <ToggleField
        label={t.settings.lblBarClock}
        checked={draft.showBarClock}
        onChange={(checked) => setField('showBarClock', checked)}
      />
      <ToggleField
        label={t.settings.lblBarStorage}
        checked={draft.showBarStorage}
        onChange={(checked) => setField('showBarStorage', checked)}
      />
      <ToggleField
        label={t.settings.lblBarNetwork}
        checked={draft.showBarNetwork}
        onChange={(checked) => setField('showBarNetwork', checked)}
      />
      <ToggleField
        label={t.settings.lblBarBattery}
        checked={draft.showBarBattery}
        onChange={(checked) => setField('showBarBattery', checked)}
      />
    </div>
  );
}

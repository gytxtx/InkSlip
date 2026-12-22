import { FieldGroup, SelectField, TextField, ToggleField } from '../../components/ui/Form';
import type { PublicConfig } from '../../generated/schema';
import type { SettingsFormProps } from './types';

export function PowerTab({ t, draft, setField, errors }: SettingsFormProps) {
  return (
    <div class="form-grid">
      <FieldGroup title={t.settings.secPower} />

      <SelectField
        full
        label={t.settings.lblStandbyMode}
        value={draft.standbyMode}
        hint={t.settings.hintStandbyMode}
        options={[
          { value: 'progress_card', label: t.settings.optStandbyCard },
          { value: 'freeze_page', label: t.settings.optStandbyFreeze },
          { value: 'memo_slip', label: t.settings.optStandbyMemo },
          { value: 'wallpaper', label: t.settings.optStandbyWall },
        ]}
        onChange={(value) => setField('standbyMode', value as PublicConfig['standbyMode'])}
      />
      <TextField
        label={t.settings.lblAutoSleep}
        type="number"
        min={0}
        max={120}
        suffix={t.settings.unitMinutes}
        value={draft.autoSleepMinutes}
        hint={t.settings.hintAutoSleep}
        error={errors.autoSleepMinutes}
        onInput={(value) => setField('autoSleepMinutes', Number(value))}
      />
      <ToggleField
        label={t.settings.lblLowPowerIdle}
        description={t.settings.hintLowPowerIdle}
        checked={draft.lowPowerIdleEnabled}
        onChange={(checked) => setField('lowPowerIdleEnabled', checked)}
      />
    </div>
  );
}

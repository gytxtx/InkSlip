import { Clock3, ICON_SIZE } from '../../components/Icons';
import { Button } from '../../components/ui/Button';
import { FieldGroup, SelectField, TextField, ToggleField } from '../../components/ui/Form';
import type { PublicConfig } from '../../generated/schema';
import { formatUtcOffset } from '../../utils/format';
import type { SettingsFormProps } from './types';

export function TimeTab({ t, draft, setField, errors }: SettingsFormProps) {
  function applyBrowserTimezone() {
    const offset = -new Date().getTimezoneOffset();
    const clamped = Math.max(-720, Math.min(840, Math.round(offset / 15) * 15));
    setField('utcOffsetMinutes', clamped);
  }

  return (
    <div class="form-grid">
      <FieldGroup title={t.settings.secTimeRegion} />

      <SelectField
        label={t.settings.lblTimeRegion}
        value={draft.timeRegion}
        hint={t.settings.hintTimeRegion}
        options={[
          { value: 'fixed', label: t.settings.optRegionFixed },
          { value: 'shanghai', label: t.settings.regionShanghai },
          { value: 'berlin', label: t.settings.regionBerlin },
        ]}
        onChange={(value) => setField('timeRegion', value as PublicConfig['timeRegion'])}
      />
      <div class="field">
        <label class="field-label" for="settings-tz-offset">
          <span>{t.settings.lblZone}</span>
          <span class="tz-badge">{formatUtcOffset(draft.utcOffsetMinutes)}</span>
        </label>
        <div class="input-row tz-row">
          <input
            id="settings-tz-offset"
            class={`input${errors.utcOffsetMinutes ? ' input--invalid' : ''}`}
            type="number"
            min={-720}
            max={840}
            step={15}
            value={draft.utcOffsetMinutes}
            aria-invalid={errors.utcOffsetMinutes ? 'true' : undefined}
            onInput={(event) => setField('utcOffsetMinutes', Number(event.currentTarget.value))}
          />
          <span class="input-suffix input-suffix--standalone">{t.settings.unitMinutes}</span>
          <Button title={t.settings.useBrowserTz} onClick={applyBrowserTimezone}>
            <Clock3 size={ICON_SIZE.sm} />
            {t.settings.useBrowserTz}
          </Button>
        </div>
        {errors.utcOffsetMinutes ? (
          <span class="field-error" role="alert">
            {errors.utcOffsetMinutes}
          </span>
        ) : (
          <span class="field-hint">{t.settings.hintZone}</span>
        )}
      </div>

      <FieldGroup title={t.settings.secClock} />

      <ToggleField
        label={t.settings.lblClock12Hour}
        description={t.settings.hintClock12Hour}
        checked={draft.clock12HourEnabled}
        onChange={(checked) => setField('clock12HourEnabled', checked)}
      />
      <ToggleField
        label={t.settings.lblClockMinimal}
        description={t.settings.hintClockMinimal}
        checked={draft.clockMinimalEnabled}
        onChange={(checked) => setField('clockMinimalEnabled', checked)}
      />
      <TextField
        label={t.settings.lblClockClean}
        type="number"
        min={1}
        max={120}
        suffix={t.settings.unitMinutes}
        value={draft.clockFullCleanMinutes}
        hint={t.settings.hintClockClean}
        error={errors.clockFullCleanMinutes}
        onInput={(value) => setField('clockFullCleanMinutes', Number(value))}
      />
    </div>
  );
}

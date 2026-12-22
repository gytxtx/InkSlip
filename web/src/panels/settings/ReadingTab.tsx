import { useEffect, useState } from 'preact/hooks';
import { listFonts } from '../../api';
import { FieldGroup, SelectField, ToggleField } from '../../components/ui/Form';
import {
  CONFIG_FIELD_SPECS,
  READER_FONT_SIZES,
  type FontEntry,
  type PublicConfig,
} from '../../generated/schema';
import type { SelectOption } from '../../components/ui/Form';
import type { SettingsFormProps } from './types';

function buildFontOptions(defaultLabel: string, entries: FontEntry[], current: string): SelectOption[] {
  const options: SelectOption[] = [
    { value: '', label: defaultLabel },
    ...entries.filter((entry) => entry.valid).map((entry) => ({
      value: entry.path,
      label: entry.path.replace(/^\/fonts\//, ''),
    })),
  ];
  if (current && !options.some((option) => option.value === current)) {
    options.push({ value: current, label: current.replace(/^\/fonts\//, '') });
  }
  return options;
}

const AUTO_TURN_VALUES =
  CONFIG_FIELD_SPECS.find((spec) => spec.id === 'autoTurnIntervalSeconds')?.allowedValues ??
  [0, 10, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85, 90, 95, 100, 105, 110, 115, 120];

export function ReadingTab({ t, draft, setField }: SettingsFormProps) {
  const [fonts, setFonts] = useState<FontEntry[]>([]);

  useEffect(() => {
    let cancelled = false;
    void listFonts()
      .then((res) => {
        if (!cancelled) setFonts(res.entries);
      })
      .catch(() => {
        // Keep the default-only selector when the device list is unavailable.
      });
    return () => {
      cancelled = true;
    };
  }, []);

  return (
    <div class="form-grid">
      <FieldGroup title={t.settings.secTypography} />

      <SelectField
        label={t.settings.lblFontSize}
        value={draft.readingFontSizePx}
        hint={t.settings.hintFontSize}
        options={READER_FONT_SIZES.map((size) => ({
          value: size,
          label: t.settings.fontSizeOption(size),
        }))}
        onChange={(value) => setField('readingFontSizePx', Number(value))}
      />
      <SelectField
        label={t.settings.lblLayout}
        value={draft.readingLayout}
        hint={t.settings.hintLayout}
        options={[
          { value: 'standard', label: t.settings.optLayoutStd },
          { value: 'compact', label: t.settings.optLayoutCmp },
          { value: 'comfort', label: t.settings.optLayoutCmf },
          { value: 'large', label: t.settings.optLayoutLrg },
        ]}
        onChange={(value) => setField('readingLayout', value as PublicConfig['readingLayout'])}
      />
      <SelectField
        label={t.settings.lblReadingFont}
        value={draft.readingFontPath}
        hint={t.settings.hintReadingFont}
        options={buildFontOptions(t.settings.optReadingFontDefault, fonts, draft.readingFontPath)}
        onChange={(value) => setField('readingFontPath', value)}
      />
      <SelectField
        label={t.settings.lblUiFont}
        value={draft.uiFontPath}
        hint={t.settings.hintUiFont}
        options={buildFontOptions(t.settings.optUiFontDefault, fonts, draft.uiFontPath)}
        onChange={(value) => setField('uiFontPath', value)}
      />
      <SelectField
        label={t.settings.lblOrientation}
        value={draft.readingOrientation}
        hint={t.settings.hintOrientation}
        options={[
          { value: 'landscape', label: t.settings.optLand },
          { value: 'portrait', label: t.settings.optPort },
        ]}
        onChange={(value) =>
          setField('readingOrientation', value as PublicConfig['readingOrientation'])
        }
      />
      <ToggleField
        label={t.settings.lblSystemBar}
        description={t.settings.hintSystemBar}
        checked={draft.readerStatusBarEnabled}
        onChange={(checked) => setField('readerStatusBarEnabled', checked)}
      />

      <FieldGroup title={t.settings.secReadingBehavior} />

      <ToggleField
        label={t.settings.lblKinsoku}
        description={t.settings.hintKinsoku}
        checked={draft.kinsokuEnabled}
        onChange={(checked) => setField('kinsokuEnabled', checked)}
      />
      <ToggleField
        label={t.settings.lblWordWrap}
        description={t.settings.hintWordWrap}
        checked={draft.asciiWordWrapEnabled}
        onChange={(checked) => setField('asciiWordWrapEnabled', checked)}
      />
      <SelectField
        full
        label={t.settings.lblAutoTurn}
        value={draft.autoTurnIntervalSeconds}
        hint={t.settings.hintAutoTurn}
        options={AUTO_TURN_VALUES.map((seconds) => ({
          value: seconds,
          label: seconds === 0 ? t.common.off : t.settings.autoTurnOption(seconds),
        }))}
        onChange={(value) => setField('autoTurnIntervalSeconds', Number(value))}
      />
    </div>
  );
}

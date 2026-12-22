import { useEffect, useState } from 'preact/hooks';
import { listFonts } from '../../api';
import { FieldGroup, SelectField, ToggleField } from '../../components/ui/Form';
import {
  READER_FONT_SIZES,
  type FontEntry,
  type PublicConfig,
} from '../../generated/schema';
import { SUPPORTED_LOCALES } from '../../i18n';
import type { SelectOption } from '../../components/ui/Form';
import type { SettingsFormProps } from './types';

function buildFontOptions(defaultLabel: string, entries: FontEntry[], current: string): SelectOption[] {
  const options: SelectOption[] = [
    { value: '', label: defaultLabel },
    ...entries.filter((entry) => entry.valid).map((entry) => ({
      value: entry.path,
      label: entry.path,
    })),
  ];
  if (current && !options.some((option) => option.value === current)) {
    options.push({ value: current, label: current });
  }
  return options;
}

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
        value={draft.fontPixelSize}
        options={READER_FONT_SIZES.map((size) => ({
          value: size,
          label: t.settings.fontSizeOption(size),
        }))}
        onChange={(value) => setField('fontPixelSize', Number(value))}
      />
      <SelectField
        label={t.settings.lblReadingFont}
        value={draft.activeFontPath}
        options={buildFontOptions(t.settings.optReadingFontDefault, fonts, draft.activeFontPath)}
        onChange={(value) => setField('activeFontPath', value)}
      />
      <SelectField
        label={t.settings.lblUiFont}
        value={draft.activeUiFontPath}
        options={buildFontOptions(t.settings.optUiFontDefault, fonts, draft.activeUiFontPath)}
        onChange={(value) => setField('activeUiFontPath', value)}
      />
      <SelectField
        label={t.settings.lblLayout}
        value={draft.layout}
        options={[
          { value: 'standard', label: t.settings.optLayoutStd },
          { value: 'compact', label: t.settings.optLayoutCmp },
          { value: 'comfort', label: t.settings.optLayoutCmf },
          { value: 'large', label: t.settings.optLayoutLrg },
        ]}
        onChange={(value) => setField('layout', value as PublicConfig['layout'])}
      />
      <SelectField
        label={t.settings.lblOrientation}
        value={draft.orientation}
        options={[
          { value: 'landscape', label: t.settings.optLand },
          { value: 'portrait', label: t.settings.optPort },
        ]}
        onChange={(value) => setField('orientation', value as PublicConfig['orientation'])}
      />
      <SelectField
        label={t.settings.lblLang}
        value={draft.locale}
        options={SUPPORTED_LOCALES.map((item) => ({
          value: item.code,
          label: item.nativeName,
        }))}
        onChange={(value) => setField('locale', value as PublicConfig['locale'])}
      />
      <ToggleField
        label={t.settings.lblKinsoku}
        checked={draft.enableKinsoku}
        onChange={(checked) => setField('enableKinsoku', checked)}
      />
      <ToggleField
        label={t.settings.lblWordWrap}
        checked={draft.wrapAsciiWords}
        onChange={(checked) => setField('wrapAsciiWords', checked)}
      />

      <FieldGroup title={t.settings.secReadingBehavior} />

      <SelectField
        label={t.settings.lblAutoTurn}
        value={draft.autoTurnSeconds}
        options={[
          { value: 0, label: t.common.off },
          ...[10, 15, 20, 25, 30, 45, 60, 90, 120].map((seconds) => ({
            value: seconds,
            label: t.settings.autoTurnOption(seconds),
          })),
        ]}
        onChange={(value) => setField('autoTurnSeconds', Number(value))}
      />
      <SelectField
        label={t.settings.lblStartupScreen}
        value={draft.startupScreen}
        options={[
          { value: 'launcher', label: t.settings.optStartupLauncher },
          { value: 'reader', label: t.settings.optStartupReader },
          { value: 'last', label: t.settings.optStartupLast },
        ]}
        onChange={(value) =>
          setField('startupScreen', value as PublicConfig['startupScreen'])
        }
      />
    </div>
  );
}

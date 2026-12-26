import { FieldGroup, SelectField, ToggleField } from '../../components/ui/Form';
import type { PublicConfig } from '../../generated/schema';
import { SUPPORTED_LOCALES } from '../../i18n';
import type { SettingsFormProps } from './types';

export function SystemTab({ t, draft, setField }: SettingsFormProps) {
  return (
    <div class="form-grid">
      <FieldGroup title={t.settings.secSystem} />

      <SelectField
        label={t.settings.lblLang}
        value={draft.locale}
        options={SUPPORTED_LOCALES.map((item) => ({
          value: item.code,
          label: item.nativeName,
        }))}
        onChange={(value) => setField('locale', value as PublicConfig['locale'])}
      />
      <SelectField
        label={t.settings.lblStartupScreen}
        value={draft.startupScreen}
        hint={t.settings.hintStartupScreen}
        options={[
          { value: 'launcher', label: t.settings.optStartupLauncher },
          { value: 'reader', label: t.settings.optStartupReader },
          { value: 'last', label: t.settings.optStartupLast },
        ]}
        onChange={(value) =>
          setField('startupScreen', value as PublicConfig['startupScreen'])
        }
      />
      <SelectField
        full
        label={t.settings.lblFileManagerMode}
        value={draft.fileManagerMode}
        hint={t.settings.hintFileManagerMode}
        options={[
          { value: 'directory', label: t.settings.optFmDirectory },
          { value: 'simple', label: t.settings.optFmSimple },
        ]}
        onChange={(value) =>
          setField('fileManagerMode', value as PublicConfig['fileManagerMode'])
        }
      />
      <ToggleField
        full
        label={t.settings.lblShowSystemFiles}
        description={t.settings.hintShowSystemFiles}
        checked={draft.showSystemFilesEnabled}
        onChange={(checked) => setField('showSystemFilesEnabled', checked)}
      />
    </div>
  );
}

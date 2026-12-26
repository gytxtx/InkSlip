import type { PublicConfig, WifiNetwork, WifiSavedNetwork } from '../../generated/schema';
import type { Messages } from '../../i18n';

export type SettingsTabKey =
  | 'reading'
  | 'display'
  | 'time'
  | 'network'
  | 'power'
  | 'hardware'
  | 'system';

export type SetField = <K extends keyof PublicConfig>(key: K, value: PublicConfig[K]) => void;

export type FieldErrors = Partial<Record<keyof PublicConfig | 'wifiPassword', string>>;

export interface SettingsFormProps {
  t: Messages;
  draft: PublicConfig;
  setField: SetField;
  errors: FieldErrors;
}

export interface NetworkTabProps extends SettingsFormProps {
  wifiPassword: string;
  onWifiPasswordChange: (value: string) => void;
  showPassword: boolean;
  onToggleShowPassword: () => void;
  networks: WifiNetwork[];
  scanning: boolean;
  onScan: () => void;
  onPickNetwork: (ssid: string) => void;
  savedNetworks: WifiSavedNetwork[];
  maxSavedNetworks: number;
  wifiBusySsid: string | null;
  onSelectNetwork: (ssid: string) => void;
  onForgetNetwork: (ssid: string) => void;
}

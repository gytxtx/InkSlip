import type { PublicConfig, WifiNetwork } from '../../generated/schema';
import type { ExtraMessages, Messages } from '../../i18n';

export type SettingsTabKey = 'reading' | 'display' | 'hardware' | 'network';

export type SetField = <K extends keyof PublicConfig>(key: K, value: PublicConfig[K]) => void;

export interface SettingsFormProps {
  t: Messages;
  extra: ExtraMessages;
  draft: PublicConfig;
  setField: SetField;
}

export interface NetworkTabProps extends SettingsFormProps {
  wifiPass: string;
  onWifiPassChange: (value: string) => void;
  showPass: boolean;
  onToggleShowPass: () => void;
  networks: WifiNetwork[];
  scanning: boolean;
  onScan: () => void;
  onPickNetwork: (ssid: string) => void;
}

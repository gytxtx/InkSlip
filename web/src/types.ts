export type NavTab = 'files' | 'fonts' | 'standby' | 'device' | 'settings';

export type ThemeMode = 'light' | 'dark';

export type ToastTone = 'ok' | 'err' | 'info';

export interface ToastMessage {
  id: number;
  text: string;
  tone: ToastTone;
}

export interface ConfirmState {
  title: string;
  message: string;
  danger?: boolean;
  busyLabel?: string;
  onConfirm: () => Promise<void> | void;
}

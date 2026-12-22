import { useCallback, useEffect, useRef, useState } from 'preact/hooks';
import type { ConfirmState, ToastMessage, ToastTone } from '../types';

let toastSeq = 0;

/**
 * Owns the transient toast and the single confirmation dialog. A new toast or
 * confirmation replaces any previous one, so stale dialogs cannot linger.
 */
export function useNotifications() {
  const [toast, setToast] = useState<ToastMessage | null>(null);
  const [confirm, setConfirm] = useState<ConfirmState | null>(null);
  const [confirmBusy, setConfirmBusy] = useState(false);
  const timerRef = useRef<number | undefined>(undefined);

  const clearTimer = useCallback(() => {
    if (timerRef.current !== undefined) {
      window.clearTimeout(timerRef.current);
      timerRef.current = undefined;
    }
  }, []);

  useEffect(() => clearTimer, [clearTimer]);

  const notify = useCallback(
    (text: string, tone: ToastTone = 'info') => {
      clearTimer();
      const id = ++toastSeq;
      setToast({ id, text, tone });
      timerRef.current = window.setTimeout(() => {
        setToast((current) => (current?.id === id ? null : current));
        timerRef.current = undefined;
      }, 3200);
    },
    [clearTimer],
  );

  const dismissToast = useCallback(() => {
    clearTimer();
    setToast(null);
  }, [clearTimer]);

  const ask = useCallback((dialog: ConfirmState) => setConfirm(dialog), []);
  const clearConfirm = useCallback(() => setConfirm(null), []);

  const runConfirm = useCallback(async () => {
    if (!confirm) return;
    const dialog = confirm;
    setConfirmBusy(true);
    try {
      await dialog.onConfirm();
    } finally {
      setConfirmBusy(false);
      setConfirm(null);
    }
  }, [confirm]);

  return {
    toast,
    notify,
    dismissToast,
    confirm,
    ask,
    clearConfirm,
    confirmBusy,
    runConfirm,
  };
}

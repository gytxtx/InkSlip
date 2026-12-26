import { useEffect, useRef } from 'preact/hooks';
import type { ComponentChildren } from 'preact';
import { AlertTriangle, Check, Info, X, ICON_SIZE } from '../Icons';
import type { ConfirmState, ToastMessage } from '../../types';
import { Button, IconButton } from './Button';

interface DialogProps {
  title: string;
  closeLabel: string;
  onClose: () => void;
  busy?: boolean;
  wide?: boolean;
  children: ComponentChildren;
  footer?: ComponentChildren;
}

export function Dialog({
  title,
  closeLabel,
  onClose,
  busy = false,
  wide = false,
  children,
  footer,
}: DialogProps) {
  const dialogRef = useRef<HTMLDivElement>(null);
  const stateRef = useRef({ onClose, busy });
  stateRef.current = { onClose, busy };

  useEffect(() => {
    const previousOverflow = document.body.style.overflow;
    const previousFocus = document.activeElement instanceof HTMLElement ? document.activeElement : null;
    document.body.style.overflow = 'hidden';

    const queryFocusable = () =>
      dialogRef.current?.querySelectorAll<HTMLElement>(
        'input:not([disabled]), textarea:not([disabled]), select:not([disabled]), button:not([disabled]), [href]',
      );

    queryFocusable()?.[0]?.focus();

    const onKeyDown = (event: KeyboardEvent) => {
      const { onClose: close, busy: isBusy } = stateRef.current;
      if (event.key === 'Escape' && !isBusy) {
        close();
        return;
      }
      if (event.key !== 'Tab') return;
      const focusable = queryFocusable();
      if (!focusable || focusable.length === 0) return;
      const first = focusable[0];
      const last = focusable[focusable.length - 1];
      if (event.shiftKey && document.activeElement === first) {
        event.preventDefault();
        last.focus();
      } else if (!event.shiftKey && document.activeElement === last) {
        event.preventDefault();
        first.focus();
      }
    };

    window.addEventListener('keydown', onKeyDown);
    return () => {
      document.body.style.overflow = previousOverflow;
      window.removeEventListener('keydown', onKeyDown);
      previousFocus?.focus();
    };
  }, []);

  return (
    <div
      class="dialog-backdrop"
      role="presentation"
      onClick={(event) => {
        if (event.target === event.currentTarget && !busy) onClose();
      }}
    >
      <div
        ref={dialogRef}
        class={`dialog${wide ? ' dialog--wide' : ''}`}
        role="dialog"
        aria-modal="true"
        aria-label={title}
      >
        <header class="dialog-head">
          <h2>{title}</h2>
          <IconButton label={closeLabel} onClick={onClose} disabled={busy}>
            <X size={ICON_SIZE.md} />
          </IconButton>
        </header>
        <div class="dialog-body">{children}</div>
        {footer && <footer class="dialog-foot">{footer}</footer>}
      </div>
    </div>
  );
}

export function ConfirmDialog({
  dialog,
  cancelLabel,
  confirmLabel,
  busy,
  busyLabel,
  onCancel,
  onConfirm,
}: {
  dialog: ConfirmState;
  cancelLabel: string;
  confirmLabel: string;
  busy: boolean;
  busyLabel?: string;
  onCancel: () => void;
  onConfirm: () => void;
}) {
  return (
    <Dialog
      title={dialog.title}
      closeLabel={cancelLabel}
      busy={busy}
      onClose={onCancel}
      footer={
        <>
          <Button onClick={onCancel} disabled={busy}>
            {cancelLabel}
          </Button>
          <Button
            variant={dialog.danger ? 'danger' : 'primary'}
            onClick={onConfirm}
            disabled={busy}
          >
            {busy ? (dialog.busyLabel ?? busyLabel ?? confirmLabel) : confirmLabel}
          </Button>
        </>
      }
    >
      {dialog.message}
    </Dialog>
  );
}

export function Toast({
  toast,
  closeLabel,
  onClose,
}: {
  toast: ToastMessage;
  closeLabel: string;
  onClose: () => void;
}) {
  const Icon = toast.tone === 'err' ? AlertTriangle : toast.tone === 'ok' ? Check : Info;
  return (
    <div
      class={`toast toast--${toast.tone}`}
      role={toast.tone === 'err' ? 'alert' : 'status'}
      aria-live="polite"
    >
      <Icon size={ICON_SIZE.md} />
      <span>{toast.text}</span>
      <button type="button" aria-label={closeLabel} onClick={onClose}>
        <X size={ICON_SIZE.sm} />
      </button>
    </div>
  );
}

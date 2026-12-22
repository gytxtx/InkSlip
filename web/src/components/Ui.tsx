import { useEffect, useRef } from 'preact/hooks';
import type { ComponentChildren } from 'preact';
import { AlertTriangle, Check, X } from './Icons';
import type { ConfirmState, ToastMessage } from '../types';

export function StatusPill({
  children,
  tone = 'green',
}: {
  children: ComponentChildren;
  tone?: 'green' | 'blue' | 'amber' | 'danger' | 'gray';
}) {
  return (
    <span className={`status-pill ${tone}`}>
      <span className="status-dot" />
      {children}
    </span>
  );
}

export function ProgressBar({ value }: { value: number }) {
  const clamped = Math.max(0, Math.min(100, value));
  return (
    <div className="progress">
      <span style={{ width: `${clamped}%` }} />
    </div>
  );
}

export function IconButton({
  label,
  children,
  onClick,
  disabled,
  danger,
}: {
  label: string;
  children: ComponentChildren;
  onClick?: () => void;
  disabled?: boolean;
  danger?: boolean;
}) {
  return (
    <button
      type="button"
      className={`icon-button${danger ? ' danger' : ''}`}
      title={label}
      aria-label={label}
      disabled={disabled}
      onClick={onClick}
    >
      {children}
    </button>
  );
}

export function Modal({
  title,
  closeLabel,
  busy = false,
  onClose,
  children,
}: {
  title: string;
  closeLabel: string;
  busy?: boolean;
  onClose: () => void;
  children: ComponentChildren;
}) {
  const modalRef = useRef<HTMLDivElement>(null);

  useEffect(() => {
    const focusable = modalRef.current?.querySelectorAll<HTMLElement>(
      'input:not([disabled]), textarea:not([disabled]), select:not([disabled]), button:not([disabled]), [href]',
    );
    focusable?.[0]?.focus();
    const onKeyDown = (event: KeyboardEvent) => {
      if (event.key === 'Escape' && !busy) onClose();
      if (event.key === 'Tab' && focusable && focusable.length > 0) {
        const first = focusable[0];
        const last = focusable[focusable.length - 1];
        if (event.shiftKey && document.activeElement === first) {
          event.preventDefault();
          last.focus();
        } else if (!event.shiftKey && document.activeElement === last) {
          event.preventDefault();
          first.focus();
        }
      }
    };
    window.addEventListener('keydown', onKeyDown);
    return () => window.removeEventListener('keydown', onKeyDown);
  }, [busy, onClose]);

  return (
    <div
      className="modal-backdrop"
      role="presentation"
      onClick={(ev) => {
        if (ev.target === ev.currentTarget && !busy) onClose();
      }}
    >
      <div ref={modalRef} className="modal-box" role="dialog" aria-modal="true" aria-label={title}>
        <div className="card-head">
          <h3>{title}</h3>
          <IconButton label={closeLabel} onClick={onClose} disabled={busy}>
            <X size={16} />
          </IconButton>
        </div>
        {children}
      </div>
    </div>
  );
}

export function ConfirmDialog({
  dialog,
  cancelLabel,
  confirmLabel,
  busy,
  onCancel,
  onConfirm,
}: {
  dialog: ConfirmState;
  cancelLabel: string;
  confirmLabel: string;
  busy: boolean;
  onCancel: () => void;
  onConfirm: () => void;
}) {
  return (
    <Modal title={dialog.title} closeLabel={cancelLabel} busy={busy} onClose={onCancel}>
      <div className="modal-body">{dialog.message}</div>
      <div className="card-foot">
        <button type="button" className="button secondary" onClick={onCancel} disabled={busy}>
          {cancelLabel}
        </button>
        <button
          type="button"
          className={`button ${dialog.danger ? 'danger' : 'primary'}`}
          onClick={onConfirm}
          disabled={busy}
        >
          {confirmLabel}
        </button>
      </div>
    </Modal>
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
  return (
    <div className={`toast ${toast.tone}`} role={toast.tone === 'err' ? 'alert' : 'status'} aria-live="polite">
      {toast.tone === 'err' ? <AlertTriangle size={15} /> : <Check size={15} />}
      <span>{toast.text}</span>
      <button type="button" aria-label={closeLabel} onClick={onClose}>
        <X size={14} />
      </button>
    </div>
  );
}

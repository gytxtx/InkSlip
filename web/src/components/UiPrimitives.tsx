import type { ComponentChildren, JSX, RefObject } from 'preact';
import { useEffect, useRef, useState } from 'preact/hooks';
import { formatBytes } from '../i18n';
import type { ConfirmOptions } from '../types';
import { IconCheck, IconChevronDown, IconDownload, IconMore, IconSearch, IconX } from './Icons';

function useDismissible(
  open: boolean,
  ref: RefObject<HTMLElement>,
  onClose: () => void,
) {
  useEffect(() => {
    if (!open) return;
    const onOutside = (e: MouseEvent) => {
      if (ref.current && !ref.current.contains(e.target as Node)) onClose();
    };
    const onKey = (e: KeyboardEvent) => {
      if (e.key === 'Escape') onClose();
    };
    document.addEventListener('mousedown', onOutside);
    document.addEventListener('keydown', onKey);
    return () => {
      document.removeEventListener('mousedown', onOutside);
      document.removeEventListener('keydown', onKey);
    };
  }, [open, ref, onClose]);
}

interface ModalProps {
  open: boolean;
  title: string;
  onClose: () => void;
  wide?: boolean;
  danger?: boolean;
  ariaClose?: string;
  children: ComponentChildren;
}

export function Modal({ open, title, onClose, wide, danger, ariaClose, children }: ModalProps) {
  useEffect(() => {
    if (!open) return;
    const onKey = (e: KeyboardEvent) => {
      if (e.key === 'Escape') onClose();
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [open, onClose]);

  if (!open) return null;

  return (
    <div class="modal-backdrop" role="dialog" aria-modal="true" onClick={onClose}>
      <div
        class={`modal-card${wide ? ' modal-wide' : ''}${danger ? ' modal-danger' : ''}`}
        onClick={(e) => e.stopPropagation()}
      >
        <div class="card-head">
          <h2 class="truncate">{title}</h2>
          <button
            type="button"
            class="btn-icon btn-outline"
            aria-label={ariaClose}
            onClick={onClose}
          >
            <IconX size={14} />
          </button>
        </div>
        {children}
      </div>
    </div>
  );
}

interface TextPreviewModalProps {
  open: boolean;
  title: string;
  text: string;
  truncated: boolean;
  totalSize: number;
  truncatedLabel: (sizeText: string) => string;
  downloadLabel: string;
  confirmLabel: string;
  onDownload: () => void;
  onClose: () => void;
}

export function TextPreviewModal({
  open,
  title,
  text,
  truncated,
  totalSize,
  truncatedLabel,
  downloadLabel,
  confirmLabel,
  onDownload,
  onClose,
}: TextPreviewModalProps) {
  return (
    <Modal open={open} title={title} wide onClose={onClose}>
      {truncated && <div class="muted small desc">{truncatedLabel(formatBytes(totalSize))}</div>}
      <pre class="preview-box mono">{text}</pre>
      <div class="action-row">
        <button type="button" class="btn-outline" onClick={onDownload}>
          <IconDownload size={14} />
          <span>{downloadLabel}</span>
        </button>
        <button type="button" class="btn-primary" onClick={onClose}>
          {confirmLabel}
        </button>
      </div>
    </Modal>
  );
}

interface ConfirmDialogProps {
  options: ConfirmOptions | null;
  defaultCancel: string;
  defaultConfirm: string;
  onResolve: (ok: boolean) => void;
}

export function ConfirmDialog({
  options,
  defaultCancel,
  defaultConfirm,
  onResolve,
}: ConfirmDialogProps) {
  return (
    <Modal
      open={Boolean(options)}
      title={options?.title || ''}
      danger={options?.danger}
      onClose={() => onResolve(false)}
    >
      <p class="desc">{options?.message}</p>
      <div class="action-row">
        <button type="button" class="btn-outline" onClick={() => onResolve(false)}>
          {options?.cancelLabel || defaultCancel}
        </button>
        <button
          type="button"
          class={options?.danger ? 'btn-danger-solid' : 'btn-primary'}
          onClick={() => onResolve(true)}
          autoFocus
        >
          {options?.confirmLabel || defaultConfirm}
        </button>
      </div>
    </Modal>
  );
}

export interface MenuAction {
  label: string;
  icon?: JSX.Element;
  danger?: boolean;
  disabled?: boolean;
  onClick: () => void;
}

interface OverflowMenuProps {
  label: string;
  items: MenuAction[];
  disabled?: boolean;
}

export function OverflowMenu({ label, items, disabled }: OverflowMenuProps) {
  const [open, setOpen] = useState(false);
  const [openUp, setOpenUp] = useState(false);
  const wrapRef = useRef<HTMLDivElement>(null);

  useDismissible(open, wrapRef, () => setOpen(false));

  if (!items.length) return null;

  return (
    <div class="menu-wrap" ref={wrapRef}>
      <button
        type="button"
        class={`btn-icon btn-outline${open ? ' btn-active' : ''}`}
        disabled={disabled}
        aria-label={label}
        aria-expanded={open}
        title={label}
        onClick={(e) => {
          e.stopPropagation();
          if (!open && wrapRef.current) {
            const rect = wrapRef.current.getBoundingClientRect();
            const spaceBelow = window.innerHeight - rect.bottom;
            setOpenUp(spaceBelow < 180 && rect.top > spaceBelow);
          }
          setOpen((v) => !v);
        }}
      >
        <IconMore size={14} />
      </button>
      {open && (
        <div
          class={`menu-popover${openUp ? ' open-up' : ''}`}
          role="menu"
          onClick={(e) => e.stopPropagation()}
        >
          {items.map((item, idx) => (
            <button
              key={idx}
              type="button"
              role="menuitem"
              class={`menu-item${item.danger ? ' danger' : ''}`}
              disabled={item.disabled}
              onClick={() => {
                setOpen(false);
                item.onClick();
              }}
            >
              {item.icon}
              <span>{item.label}</span>
            </button>
          ))}
        </div>
      )}
    </div>
  );
}

interface PinInput6Props {
  value: string;
  disabled?: boolean;
  onChange: (digits: string) => void;
}

export function PinInput6({ value, disabled, onChange }: PinInput6Props) {
  const refs = useRef<Array<HTMLInputElement | null>>([]);
  const digits = value.replace(/\D+/g, '').slice(0, 6);

  function setAt(idx: number, inputEl: HTMLInputElement) {
    const raw = inputEl.value;
    const clean = raw.replace(/\D+/g, '');
    const prevChar = digits[idx] || '';

    if (!clean) {
      if (raw === '' && prevChar) {
        onChange(digits.slice(0, idx) + digits.slice(idx + 1));
      } else {
        inputEl.value = prevChar;
      }
      return;
    }

    // Overwriting a filled cell without selection produces 2 digits (old + new).
    if (clean.length === 2 && prevChar) {
      const nextChar = clean[0] === prevChar ? clean[1] : clean[0];
      const next = digits.slice(0, idx) + nextChar + digits.slice(idx + 1);
      onChange(next.slice(0, 6));
      inputEl.value = nextChar;
      if (idx < 5) refs.current[idx + 1]?.focus();
      return;
    }

    if (clean.length > 1) {
      const start = Math.min(idx, digits.length);
      const merged = (
        clean.length >= 6 ? clean : digits.slice(0, start) + clean + digits.slice(start + clean.length)
      ).slice(0, 6);
      onChange(merged);
      refs.current[Math.min(5, merged.length)]?.focus();
      return;
    }

    const pos = Math.min(idx, digits.length);
    const next = (digits.slice(0, pos) + clean[0] + digits.slice(pos + (pos < digits.length ? 1 : 0))).slice(0, 6);
    onChange(next);
    inputEl.value = next[idx] || '';
    if (pos < 5) refs.current[pos + 1]?.focus();
  }

  return (
    <div
      class="pin-grid"
      onPaste={(e) => {
        const clean = (e.clipboardData?.getData('text') || '').replace(/\D+/g, '').slice(0, 6);
        if (clean) {
          e.preventDefault();
          onChange(clean);
          refs.current[Math.min(5, clean.length)]?.focus();
        }
      }}
    >
      {Array.from({ length: 6 }, (_, i) => (
        <input
          key={i}
          ref={(el) => {
            refs.current[i] = el;
          }}
          type="text"
          inputMode="numeric"
          autoComplete={i === 0 ? 'one-time-code' : 'off'}
          maxLength={6}
          disabled={disabled}
          aria-label={`PIN digit ${i + 1}`}
          class={`pin-cell mono${digits[i] ? ' filled' : ''}`}
          value={digits[i] || ''}
          autoFocus={i === 0}
          onFocus={(e) => (e.currentTarget as HTMLInputElement).select()}
          onInput={(e) => setAt(i, e.currentTarget as HTMLInputElement)}
          onKeyDown={(e) => {
            if (e.key === 'Backspace') {
              e.preventDefault();
              if (digits[i]) {
                onChange(digits.slice(0, i) + digits.slice(i + 1));
              } else if (i > 0) {
                onChange(digits.slice(0, i - 1) + digits.slice(i));
                refs.current[i - 1]?.focus();
              }
            } else if (e.key === 'ArrowLeft' && i > 0) {
              refs.current[i - 1]?.focus();
            } else if (e.key === 'ArrowRight' && i < 5) {
              refs.current[i + 1]?.focus();
            }
          }}
        />
      ))}
    </div>
  );
}

export interface SelectOption<T extends string | number> {
  value: T;
  label: string;
}

interface InkSelectProps<T extends string | number> {
  id?: string;
  value: T;
  options: Array<SelectOption<T>>;
  onChange: (value: T) => void;
  disabled?: boolean;
  compact?: boolean;
  className?: string;
  ariaLabel?: string;
}

export function InkSelect<T extends string | number>({
  id,
  value,
  options,
  onChange,
  disabled,
  compact,
  className,
  ariaLabel,
}: InkSelectProps<T>) {
  const [open, setOpen] = useState(false);
  const [openUp, setOpenUp] = useState(false);
  const wrapRef = useRef<HTMLDivElement>(null);
  const listRef = useRef<HTMLDivElement>(null);

  const selected = options.find((o) => o.value === value) || options[0];

  useDismissible(open, wrapRef, () => setOpen(false));

  useEffect(() => {
    if (!open) return;
    const activeEl = listRef.current?.querySelector('.ink-select-opt.active');
    if (activeEl && 'scrollIntoView' in activeEl) {
      (activeEl as HTMLElement).scrollIntoView({ block: 'nearest' });
    }
  }, [open]);

  function toggleOpen() {
    if (disabled) return;
    if (!open && wrapRef.current) {
      const rect = wrapRef.current.getBoundingClientRect();
      const spaceBelow = window.innerHeight - rect.bottom;
      setOpenUp(spaceBelow < 230 && rect.top > spaceBelow);
    }
    setOpen((v) => !v);
  }

  function handleKeyDown(e: KeyboardEvent) {
    if (disabled || !options.length) return;
    const curIdx = Math.max(0, options.findIndex((o) => o.value === value));
    if (e.key === 'ArrowDown') {
      e.preventDefault();
      const next = options[Math.min(options.length - 1, curIdx + 1)];
      if (next && next.value !== value) onChange(next.value);
    } else if (e.key === 'ArrowUp') {
      e.preventDefault();
      const prev = options[Math.max(0, curIdx - 1)];
      if (prev && prev.value !== value) onChange(prev.value);
    } else if (e.key === 'Enter' || e.key === ' ') {
      e.preventDefault();
      toggleOpen();
    }
  }

  return (
    <div
      ref={wrapRef}
      class={`ink-select${compact ? ' compact' : ''}${open ? ' is-open' : ''}${className ? ` ${className}` : ''}`}
    >
      <button
        id={id}
        type="button"
        class="ink-select-trigger"
        disabled={disabled}
        aria-haspopup="listbox"
        aria-expanded={open}
        aria-label={ariaLabel}
        onClick={toggleOpen}
        onKeyDown={handleKeyDown}
      >
        <span class="truncate">{selected?.label ?? ''}</span>
        <span class="ink-select-chevron" aria-hidden="true">
          <IconChevronDown size={14} />
        </span>
      </button>
      {open && (
        <div
          ref={listRef}
          class={`ink-select-list${openUp ? ' open-up' : ''}`}
          role="listbox"
        >
          {options.map((opt) => {
            const isSel = opt.value === value;
            return (
              <button
                key={String(opt.value)}
                type="button"
                role="option"
                aria-selected={isSel}
                class={`ink-select-opt${isSel ? ' active' : ''}`}
                onClick={() => {
                  onChange(opt.value);
                  setOpen(false);
                }}
              >
                <span class="truncate">{opt.label}</span>
                {isSel && <IconCheck size={13} />}
              </button>
            );
          })}
        </div>
      )}
    </div>
  );
}

interface InkCheckboxProps {
  checked: boolean;
  label: string;
  disabled?: boolean;
  onChange: (checked: boolean) => void;
}

export function InkCheckbox({ checked, label, disabled, onChange }: InkCheckboxProps) {
  return (
    <label class={`check-row small muted${disabled ? ' is-disabled' : ''}`}>
      <input
        type="checkbox"
        class="sr-only"
        checked={checked}
        disabled={disabled}
        onChange={(e) => onChange(e.currentTarget.checked)}
      />
      <span class={`ink-check-box${checked ? ' checked' : ''}`} aria-hidden="true">
        {checked && <IconCheck size={12} strokeWidth={2.5} />}
      </span>
      <span>{label}</span>
    </label>
  );
}

interface InkSearchInputProps {
  value: string;
  placeholder: string;
  clearLabel?: string;
  onInput: (value: string) => void;
}

export function InkSearchInput({ value, placeholder, clearLabel, onInput }: InkSearchInputProps) {
  return (
    <div class="search-wrap">
      <span class="search-icon" aria-hidden="true">
        <IconSearch size={14} />
      </span>
      <input
        type="search"
        value={value}
        placeholder={placeholder}
        onInput={(e) => onInput(e.currentTarget.value)}
      />
      {value && (
        <button
          type="button"
          class="search-clear-btn"
          aria-label={clearLabel || 'Clear'}
          onClick={() => onInput('')}
        >
          <IconX size={13} />
        </button>
      )}
    </div>
  );
}

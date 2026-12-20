import { useEffect, useRef, useState } from 'preact/hooks';
import type { JSX } from 'preact';
import type { ConfirmOptions } from '../types';
import { IconCheck, IconChevronDown, IconMore, IconSearch, IconX } from './Icons';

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
  useEffect(() => {
    if (!options) return;
    const onKey = (e: KeyboardEvent) => {
      if (e.key === 'Escape') onResolve(false);
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [options, onResolve]);

  if (!options) return null;

  return (
    <div class="modal-backdrop" role="dialog" aria-modal="true" onClick={() => onResolve(false)}>
      <div
        class={`modal-card${options.danger ? ' modal-danger' : ''}`}
        onClick={(e) => e.stopPropagation()}
      >
        <div class="card-head">
          <h2>{options.title}</h2>
          <button type="button" class="btn-icon btn-outline" onClick={() => onResolve(false)}>
            <IconX size={14} />
          </button>
        </div>
        <p class="desc">{options.message}</p>
        <div class="action-row">
          <button type="button" class="btn-outline" onClick={() => onResolve(false)}>
            {options.cancelLabel || defaultCancel}
          </button>
          <button
            type="button"
            class={options.danger ? 'btn-danger-solid' : 'btn-primary'}
            onClick={() => onResolve(true)}
            autoFocus
          >
            {options.confirmLabel || defaultConfirm}
          </button>
        </div>
      </div>
    </div>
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
  const wrapRef = useRef<HTMLDivElement>(null);

  useEffect(() => {
    if (!open) return;
    const handleOutside = (e: MouseEvent) => {
      if (wrapRef.current && !wrapRef.current.contains(e.target as Node)) {
        setOpen(false);
      }
    };
    const handleEsc = (e: KeyboardEvent) => {
      if (e.key === 'Escape') setOpen(false);
    };
    document.addEventListener('mousedown', handleOutside);
    document.addEventListener('keydown', handleEsc);
    return () => {
      document.removeEventListener('mousedown', handleOutside);
      document.removeEventListener('keydown', handleEsc);
    };
  }, [open]);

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
          setOpen((v) => !v);
        }}
      >
        <IconMore size={14} />
      </button>
      {open && (
        <div class="menu-popover" role="menu" onClick={(e) => e.stopPropagation()}>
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

  function setAt(idx: number, raw: string) {
    const clean = raw.replace(/\D+/g, '');
    if (!clean) {
      const arr = digits.padEnd(6, ' ').split('');
      arr[idx] = ' ';
      onChange(arr.join('').replace(/\s+/g, ''));
      return;
    }
    if (clean.length > 1) {
      const merged = (digits.slice(0, idx) + clean).slice(0, 6);
      onChange(merged);
      const nextIdx = Math.min(5, merged.length);
      refs.current[nextIdx]?.focus();
      return;
    }
    const chars = Array.from({ length: 6 }, (_, i) => digits[i] || '');
    chars[idx] = clean[0];
    const nextVal = chars.join('').slice(0, 6);
    onChange(nextVal);
    if (idx < 5) refs.current[idx + 1]?.focus();
  }

  return (
    <div class="pin-grid" onPaste={(e) => {
      const pasted = e.clipboardData?.getData('text') || '';
      const clean = pasted.replace(/\D+/g, '').slice(0, 6);
      if (clean) {
        e.preventDefault();
        onChange(clean);
        refs.current[Math.min(5, clean.length)]?.focus();
      }
    }}>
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
          onInput={(e) => setAt(i, (e.currentTarget as HTMLInputElement).value)}
          onKeyDown={(e) => {
            if (e.key === 'Backspace' && !digits[i] && i > 0) {
              e.preventDefault();
              const next = digits.slice(0, i - 1) + digits.slice(i);
              onChange(next);
              refs.current[i - 1]?.focus();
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

  useEffect(() => {
    if (!open) return;
    const onOutside = (e: MouseEvent) => {
      if (wrapRef.current && !wrapRef.current.contains(e.target as Node)) {
        setOpen(false);
      }
    };
    const onKey = (e: KeyboardEvent) => {
      if (e.key === 'Escape') setOpen(false);
    };
    document.addEventListener('mousedown', onOutside);
    document.addEventListener('keydown', onKey);
    // Scroll active option into view inside listbox
    const activeEl = listRef.current?.querySelector('.ink-select-opt.active');
    if (activeEl && 'scrollIntoView' in activeEl) {
      (activeEl as HTMLElement).scrollIntoView({ block: 'nearest' });
    }
    return () => {
      document.removeEventListener('mousedown', onOutside);
      document.removeEventListener('keydown', onKey);
    };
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

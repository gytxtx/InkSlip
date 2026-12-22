import { useId } from 'preact/hooks';
import type { ComponentChildren } from 'preact';

interface FieldFrameProps {
  id: string;
  label: string;
  full?: boolean;
  hint?: string;
  error?: string;
  counter?: string;
  over?: boolean;
  children: ComponentChildren;
}

function FieldFrame({ id, label, full, hint, error, counter, over, children }: FieldFrameProps) {
  return (
    <div class={`field${full ? ' field--full' : ''}`}>
      <label class="field-label" for={id}>
        <span>{label}</span>
        {counter && <span class={`counter${over ? ' counter--over' : ''}`}>{counter}</span>}
      </label>
      {children}
      {error ? (
        <span class="field-error" role="alert">
          {error}
        </span>
      ) : (
        hint && <span class="field-hint">{hint}</span>
      )}
    </div>
  );
}

interface BaseFieldProps {
  label: string;
  full?: boolean;
  hint?: string;
  error?: string;
  counter?: string;
  over?: boolean;
  disabled?: boolean;
}

interface TextFieldProps extends BaseFieldProps {
  value: string | number;
  onInput: (value: string) => void;
  type?: 'text' | 'password' | 'number';
  placeholder?: string;
  min?: number;
  max?: number;
  step?: number | string;
  maxLength?: number;
  autoFocus?: boolean;
  inputMode?: 'text' | 'numeric' | 'decimal';
  autoComplete?: string;
  suffix?: string;
}

export function TextField({
  label,
  value,
  onInput,
  type = 'text',
  placeholder,
  min,
  max,
  step,
  maxLength,
  autoFocus,
  inputMode,
  autoComplete,
  suffix,
  full,
  hint,
  error,
  counter,
  over,
  disabled,
}: TextFieldProps) {
  const id = useId();
  const input = (
    <input
      id={id}
      class={`input${error ? ' input--invalid' : ''}`}
      type={type}
      value={value}
      placeholder={placeholder}
      min={min}
      max={max}
      step={step}
      maxLength={maxLength}
      autoFocus={autoFocus}
      inputMode={inputMode}
      autoComplete={autoComplete}
      disabled={disabled}
      aria-invalid={error ? 'true' : undefined}
      onInput={(event) => onInput(event.currentTarget.value)}
    />
  );
  return (
    <FieldFrame
      id={id}
      label={label}
      full={full}
      hint={hint}
      error={error}
      counter={counter}
      over={over}
    >
      {suffix ? (
        <div class="input-affix">
          {input}
          <span class="input-suffix">{suffix}</span>
        </div>
      ) : (
        input
      )}
    </FieldFrame>
  );
}

interface TextAreaFieldProps extends BaseFieldProps {
  value: string;
  onInput: (value: string) => void;
  placeholder?: string;
  rows?: number;
}

export function TextAreaField({
  label,
  value,
  onInput,
  placeholder,
  rows,
  full,
  hint,
  error,
  counter,
  over,
  disabled,
}: TextAreaFieldProps) {
  const id = useId();
  return (
    <FieldFrame
      id={id}
      label={label}
      full={full}
      hint={hint}
      error={error}
      counter={counter}
      over={over}
    >
      <textarea
        id={id}
        class="textarea"
        rows={rows}
        value={value}
        placeholder={placeholder}
        disabled={disabled}
        onInput={(event) => onInput(event.currentTarget.value)}
      />
    </FieldFrame>
  );
}

export interface SelectOption {
  value: string | number;
  label: string;
}

interface SelectFieldProps extends BaseFieldProps {
  value: string | number;
  options: SelectOption[];
  onChange: (value: string) => void;
}

export function SelectField({
  label,
  value,
  options,
  onChange,
  full,
  hint,
  error,
  disabled,
}: SelectFieldProps) {
  const id = useId();
  return (
    <FieldFrame id={id} label={label} full={full} hint={hint} error={error}>
      <select
        id={id}
        class={`select${error ? ' input--invalid' : ''}`}
        value={value}
        disabled={disabled}
        aria-invalid={error ? 'true' : undefined}
        onChange={(event) => onChange(event.currentTarget.value)}
      >
        {options.map((option) => (
          <option key={option.value} value={option.value}>
            {option.label}
          </option>
        ))}
      </select>
    </FieldFrame>
  );
}

interface ToggleFieldProps {
  label: string;
  description?: string;
  checked: boolean;
  onChange: (checked: boolean) => void;
  full?: boolean;
  disabled?: boolean;
}

export function ToggleField({
  label,
  description,
  checked,
  onChange,
  full,
  disabled,
}: ToggleFieldProps) {
  return (
    <label class={`toggle${full ? ' field--full' : ''}`}>
      <span class="toggle-text">
        <span>{label}</span>
        {description && <span class="toggle-desc">{description}</span>}
      </span>
      <input
        type="checkbox"
        checked={checked}
        disabled={disabled}
        onChange={(event) => onChange(event.currentTarget.checked)}
      />
    </label>
  );
}

interface SliderFieldProps extends BaseFieldProps {
  value: number;
  min: number;
  max: number;
  step?: number;
  display?: string;
  onChange: (value: number) => void;
}

export function SliderField({
  label,
  value,
  min,
  max,
  step = 1,
  display,
  onChange,
  full,
}: SliderFieldProps) {
  const id = useId();
  return (
    <div class={`field${full ? ' field--full' : ''}`}>
      <label class="field-label" for={id}>
        <span>{label}</span>
        <span class="counter">{display ?? value}</span>
      </label>
      <input
        id={id}
        class="range"
        type="range"
        min={min}
        max={max}
        step={step}
        value={value}
        onInput={(event) => onChange(Number(event.currentTarget.value))}
      />
    </div>
  );
}

export function FieldGroup({ title, description }: { title: string; description?: string }) {
  return (
    <div class="field-group">
      <span class="field-group-title">{title}</span>
      {description && <span class="field-group-desc">{description}</span>}
    </div>
  );
}

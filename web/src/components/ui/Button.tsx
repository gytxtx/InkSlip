import type { ComponentChildren } from 'preact';

export type ButtonVariant = 'primary' | 'secondary' | 'ghost' | 'danger';

interface ButtonProps {
  variant?: ButtonVariant;
  size?: 'md' | 'sm';
  type?: 'button' | 'submit';
  disabled?: boolean;
  title?: string;
  form?: string;
  class?: string;
  onClick?: () => void;
  children: ComponentChildren;
}

export function Button({
  variant = 'secondary',
  size = 'md',
  type = 'button',
  disabled,
  title,
  form,
  class: extra,
  onClick,
  children,
}: ButtonProps) {
  const classes = ['btn', `btn--${variant}`, size === 'sm' ? 'btn--sm' : '', extra]
    .filter(Boolean)
    .join(' ');
  return (
    <button
      type={type}
      class={classes}
      disabled={disabled}
      title={title}
      form={form}
      onClick={onClick}
    >
      {children}
    </button>
  );
}

interface FileButtonProps {
  label: string;
  accept?: string;
  multiple?: boolean;
  variant?: ButtonVariant;
  size?: 'md' | 'sm';
  disabled?: boolean;
  class?: string;
  onFiles: (files: File[]) => void;
  children?: ComponentChildren;
}

export function FileButton({
  label,
  accept,
  multiple = false,
  variant = 'secondary',
  size = 'md',
  disabled,
  class: extra,
  onFiles,
  children,
}: FileButtonProps) {
  const classes = [
    'btn',
    `btn--${variant}`,
    size === 'sm' ? 'btn--sm' : '',
    disabled ? 'is-disabled' : '',
    extra,
  ]
    .filter(Boolean)
    .join(' ');

  return (
    <label class={classes} aria-disabled={disabled ? 'true' : undefined}>
      {children}
      <span>{label}</span>
      <input
        type="file"
        hidden
        accept={accept}
        multiple={multiple}
        disabled={disabled}
        onChange={(event) => {
          const input = event.currentTarget;
          const files = Array.from(input.files ?? []);
          input.value = '';
          if (files.length > 0) onFiles(files);
        }}
      />
    </label>
  );
}

interface IconButtonProps {
  label: string;
  onClick?: () => void;
  disabled?: boolean;
  danger?: boolean;
  class?: string;
  children: ComponentChildren;
}

export function IconButton({
  label,
  onClick,
  disabled,
  danger,
  class: extra,
  children,
}: IconButtonProps) {
  return (
    <button
      type="button"
      class={['icon-btn', danger ? 'icon-btn--danger' : '', extra].filter(Boolean).join(' ')}
      title={label}
      aria-label={label}
      disabled={disabled}
      onClick={onClick}
    >
      {children}
    </button>
  );
}

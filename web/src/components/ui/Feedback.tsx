import type { ComponentChildren } from 'preact';

export type BadgeTone = 'teal' | 'amber' | 'danger' | 'gray' | 'blue';

export function Badge({
  tone = 'teal',
  icon,
  children,
}: {
  tone?: BadgeTone;
  icon?: ComponentChildren;
  children: ComponentChildren;
}) {
  return (
    <span class={`badge badge--${tone}`}>
      {icon}
      {children}
    </span>
  );
}

export function ProgressBar({ value, label }: { value: number; label?: string }) {
  const clamped = Math.max(0, Math.min(100, value));
  return (
    <div>
      {label && (
        <div class="progress-meta">
          <span>{label}</span>
          <strong>{Math.round(clamped)}%</strong>
        </div>
      )}
      <div
        class="progress"
        role="progressbar"
        aria-valuemin={0}
        aria-valuemax={100}
        aria-valuenow={Math.round(clamped)}
      >
        <span style={{ width: `${clamped}%` }} />
      </div>
    </div>
  );
}

export function EmptyState({
  icon,
  title,
  hint,
}: {
  icon?: ComponentChildren;
  title: string;
  hint?: string;
}) {
  return (
    <div class="empty">
      {icon}
      <span>{title}</span>
      {hint && <span class="muted">{hint}</span>}
    </div>
  );
}

export function Banner({
  icon,
  children,
  action,
}: {
  icon?: ComponentChildren;
  children: ComponentChildren;
  action?: ComponentChildren;
}) {
  return (
    <div class="banner" role="status">
      {icon}
      <span>{children}</span>
      {action}
    </div>
  );
}

export interface StatItem {
  label: string;
  value: ComponentChildren;
}

export function StatGrid({ items }: { items: StatItem[] }) {
  return (
    <div class="stat-grid">
      {items.map((item) => (
        <div class="stat" key={item.label}>
          <span class="stat-label">{item.label}</span>
          <strong class="stat-value">{item.value}</strong>
        </div>
      ))}
    </div>
  );
}

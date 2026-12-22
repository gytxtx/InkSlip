import type { ComponentChildren } from 'preact';

export function Card({ class: extra, children }: { class?: string; children: ComponentChildren }) {
  return <section class={['card', extra].filter(Boolean).join(' ')}>{children}</section>;
}

export function CardHead({
  title,
  description,
  icon,
  actions,
}: {
  title: string;
  description?: string;
  icon?: ComponentChildren;
  actions?: ComponentChildren;
}) {
  return (
    <header class="card-head">
      <div class="card-heading">
        <h2 class="card-title">
          {icon}
          {title}
        </h2>
        {description && <p class="card-desc">{description}</p>}
      </div>
      {actions && <div class="card-actions">{actions}</div>}
    </header>
  );
}

export function CardFoot({ children }: { children: ComponentChildren }) {
  return <footer class="card-foot">{children}</footer>;
}

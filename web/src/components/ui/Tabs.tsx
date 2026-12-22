import type { ComponentChildren, JSX } from 'preact';

export interface TabItem<T extends string> {
  id: T;
  label: string;
  icon?: ComponentChildren;
  disabled?: boolean;
  title?: string;
}

interface TabsProps<T extends string> {
  items: TabItem<T>[];
  value: T;
  onChange: (id: T) => void;
  label: string;
}

function moveTabFocus<T extends string>(
  event: JSX.TargetedKeyboardEvent<HTMLButtonElement>,
  items: TabItem<T>[],
  value: T,
  onChange: (id: T) => void,
) {
  const enabled = items.filter((item) => !item.disabled);
  if (enabled.length === 0) return;
  const current = enabled.findIndex((item) => item.id === value);
  let nextIndex = current;
  switch (event.key) {
    case 'ArrowRight':
    case 'ArrowDown':
      nextIndex = (current + 1) % enabled.length;
      break;
    case 'ArrowLeft':
    case 'ArrowUp':
      nextIndex = (current - 1 + enabled.length) % enabled.length;
      break;
    case 'Home':
      nextIndex = 0;
      break;
    case 'End':
      nextIndex = enabled.length - 1;
      break;
    default:
      return;
  }
  event.preventDefault();
  const next = enabled[nextIndex];
  onChange(next.id);
  const parent = event.currentTarget.parentElement;
  const buttons = parent
    ? (Array.from(parent.querySelectorAll('button')) as HTMLButtonElement[])
    : [];
  buttons.find((button) => button.dataset.tabId === next.id)?.focus();
}

export function Tabs<T extends string>({ items, value, onChange, label }: TabsProps<T>) {
  return (
    <div class="tabs" role="tablist" aria-label={label}>
      {items.map((item) => (
        <button
          key={item.id}
          type="button"
          role="tab"
          class="tab"
          data-tab-id={item.id}
          aria-selected={value === item.id}
          tabIndex={value === item.id ? 0 : -1}
          disabled={item.disabled}
          title={item.title}
          onClick={() => onChange(item.id)}
          onKeyDown={(event) => moveTabFocus(event, items, value, onChange)}
        >
          {item.icon}
          {item.label}
        </button>
      ))}
    </div>
  );
}

export function Segmented<T extends string>({ items, value, onChange, label }: TabsProps<T>) {
  return (
    <div class="tabs" role="group" aria-label={label}>
      {items.map((item) => (
        <button
          key={item.id}
          type="button"
          class="tab"
          data-tab-id={item.id}
          aria-pressed={value === item.id}
          disabled={item.disabled}
          title={item.title}
          onClick={() => onChange(item.id)}
          onKeyDown={(event) => moveTabFocus(event, items, value, onChange)}
        >
          {item.icon}
          {item.label}
        </button>
      ))}
    </div>
  );
}

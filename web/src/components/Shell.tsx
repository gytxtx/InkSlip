import type { ComponentChildren } from 'preact';
import { SUPPORTED_LOCALES, type LocaleCode, type Messages } from '../i18n';
import type { NavTab, ThemeMode } from '../types';
import {
  Cpu,
  Folder,
  Globe,
  Image,
  Lock,
  Moon,
  Settings2,
  SlidersHorizontal,
  Sun,
  Type,
  ICON_SIZE,
} from './Icons';
import { IconButton } from './ui/Button';

export interface NavItem {
  id: NavTab;
  label: string;
  icon: ComponentChildren;
}

export function buildNavItems(t: Messages): NavItem[] {
  return [
    { id: 'files', label: t.nav.files, icon: <Folder size={ICON_SIZE.md} /> },
    { id: 'fonts', label: t.nav.fonts, icon: <Type size={ICON_SIZE.md} /> },
    { id: 'standby', label: t.nav.standby, icon: <Image size={ICON_SIZE.md} /> },
    { id: 'device', label: t.nav.device, icon: <Cpu size={ICON_SIZE.md} /> },
    { id: 'settings', label: t.nav.settings, icon: <Settings2 size={ICON_SIZE.md} /> },
  ];
}

interface SidebarProps {
  t: Messages;
  locale: LocaleCode;
  theme: ThemeMode;
  activeTab: NavTab;
  board?: string;
  onSelect: (tab: NavTab) => void;
  onToggleTheme: () => void;
  onToggleLocale: () => void;
  onLock: () => void;
}

function nextLocaleLabel(locale: LocaleCode): string {
  return (SUPPORTED_LOCALES.find((item) => item.code !== locale) ?? SUPPORTED_LOCALES[0]).nativeName;
}

function nextThemeLabel(theme: ThemeMode, t: Messages): string {
  return theme === 'dark' ? t.common.switchToLight : t.common.switchToDark;
}

export function Sidebar({
  t,
  locale,
  theme,
  activeTab,
  board,
  onSelect,
  onToggleTheme,
  onToggleLocale,
  onLock,
}: SidebarProps) {
  const items = buildNavItems(t);
  return (
    <aside class="sidebar" aria-label={t.aria.sidebar}>
      <div class="brand">
        <strong class="brand-name">{t.common.appTitle}</strong>
        <span class="brand-meta">{board || t.common.appSubtitle}</span>
      </div>

      <nav class="side-nav" aria-label={t.aria.primaryNav}>
        {items.map((item) => (
          <button
            key={item.id}
            type="button"
            class="nav-item"
            aria-current={activeTab === item.id ? 'page' : undefined}
            onClick={() => onSelect(item.id)}
          >
            {item.icon}
            <span>{item.label}</span>
          </button>
        ))}
      </nav>

      <div class="side-foot">
        <button type="button" class="nav-item" onClick={onToggleTheme}>
          {theme === 'dark' ? <Sun size={ICON_SIZE.md} /> : <Moon size={ICON_SIZE.md} />}
          <span>{nextThemeLabel(theme, t)}</span>
        </button>
        <button type="button" class="nav-item" onClick={onToggleLocale}>
          <Globe size={ICON_SIZE.md} />
          <span>{nextLocaleLabel(locale)}</span>
        </button>
        <button type="button" class="nav-item" onClick={onLock}>
          <Lock size={ICON_SIZE.md} />
          <span>{t.auth.lockSession}</span>
        </button>
      </div>
    </aside>
  );
}

interface MobileHeaderProps {
  t: Messages;
  locale: LocaleCode;
  theme: ThemeMode;
  board?: string;
  onOpenQuick: () => void;
  onToggleTheme: () => void;
  onToggleLocale: () => void;
  onLock: () => void;
}

export function MobileHeader({
  t,
  locale,
  theme,
  board,
  onOpenQuick,
  onToggleTheme,
  onToggleLocale,
  onLock,
}: MobileHeaderProps) {
  return (
    <header class="mobile-header">
      <div class="mobile-brand">
        <strong class="brand-name">{t.common.appTitle}</strong>
        <span class="brand-meta">{board || t.common.appSubtitle}</span>
      </div>
      <div class="mobile-actions">
        <IconButton label={t.overview.quickActions} onClick={onOpenQuick}>
          <SlidersHorizontal size={ICON_SIZE.md} />
        </IconButton>
        <IconButton label={nextThemeLabel(theme, t)} onClick={onToggleTheme}>
          {theme === 'dark' ? <Sun size={ICON_SIZE.md} /> : <Moon size={ICON_SIZE.md} />}
        </IconButton>
        <IconButton label={nextLocaleLabel(locale)} onClick={onToggleLocale}>
          <Globe size={ICON_SIZE.md} />
        </IconButton>
        <IconButton label={t.auth.lockSession} onClick={onLock}>
          <Lock size={ICON_SIZE.md} />
        </IconButton>
      </div>
    </header>
  );
}

export function MobileTabs({
  t,
  activeTab,
  onSelect,
}: {
  t: Messages;
  activeTab: NavTab;
  onSelect: (tab: NavTab) => void;
}) {
  const items = buildNavItems(t);
  return (
    <nav class="mobile-tabs" aria-label={t.aria.mobileNav}>
      {items.map((item) => (
        <button
          key={item.id}
          type="button"
          aria-current={activeTab === item.id ? 'page' : undefined}
          onClick={() => onSelect(item.id)}
        >
          {item.icon}
          <span>{item.label}</span>
        </button>
      ))}
    </nav>
  );
}

export function PageHeader({
  title,
  description,
  busy,
  busyLabel,
  actions,
}: {
  title: string;
  description?: string;
  busy?: boolean;
  busyLabel?: string;
  actions?: ComponentChildren;
}) {
  return (
    <header class="page-header">
      <div class="page-heading">
        <h1>{title}</h1>
        {description && <p class="page-desc">{description}</p>}
      </div>
      {(busy || actions) && (
        <div class="page-actions">
          {busy && (
            <span class="page-busy" role="status">
              {busyLabel}
            </span>
          )}
          {actions}
        </div>
      )}
    </header>
  );
}

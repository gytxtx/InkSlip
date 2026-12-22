import type { ComponentChildren } from 'preact';
import { SUPPORTED_LOCALES, type ExtraMessages, type LocaleCode, type Messages } from '../i18n';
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
} from './Icons';
import { IconButton } from './Ui';

interface SidebarNavProps {
  t: Messages;
  extra: ExtraMessages;
  locale: LocaleCode;
  theme: ThemeMode;
  activeTab: NavTab;
  board?: string;
  onSelect: (tab: NavTab) => void;
  onToggleTheme: () => void;
  onToggleLocale: () => void;
  onLock: () => void;
}

interface MobileTopBarProps {
  t: Messages;
  extra: ExtraMessages;
  locale: LocaleCode;
  theme: ThemeMode;
  board?: string;
  online: boolean;
  onOpenQuick: () => void;
  onToggleTheme: () => void;
  onToggleLocale: () => void;
  onLock: () => void;
}

interface MobileTabBarProps {
  t: Messages;
  activeTab: NavTab;
  onSelect: (tab: NavTab) => void;
}

function buildNavItems(t: Messages): { id: NavTab; label: string; icon: ComponentChildren }[] {
  return [
    { id: 'files', label: t.nav.files, icon: <Folder size={17} /> },
    { id: 'fonts', label: t.library.tabFonts, icon: <Type size={17} /> },
    { id: 'standby', label: t.standby.cardTitle, icon: <Image size={17} /> },
    { id: 'device', label: t.overview.statusTitle, icon: <Cpu size={17} /> },
    { id: 'settings', label: t.nav.settings, icon: <Settings2 size={17} /> },
  ];
}

export function SidebarNav({
  t,
  extra,
  locale,
  theme,
  activeTab,
  board,
  onSelect,
  onToggleTheme,
  onToggleLocale,
  onLock,
}: SidebarNavProps) {
  const nextLocale = SUPPORTED_LOCALES.find((l) => l.code !== locale) ?? SUPPORTED_LOCALES[0];
  const nextThemeLabel = theme === 'dark' ? extra.themeLight : extra.themeDark;
  const items = buildNavItems(t);

  return (
    <aside className="sidebar" aria-label={t.aria.sidebar}>
      <div className="sidebar-brand">
        <div>
          <strong>{t.common.appTitle}</strong>
          <small>{board || t.overview.transferMode}</small>
        </div>
      </div>

      <nav className="workspace-nav" aria-label={t.aria.primaryNav}>
        {items.map((item) => (
          <button
            key={item.id}
            type="button"
            className={activeTab === item.id ? 'active' : ''}
            aria-current={activeTab === item.id ? 'page' : undefined}
            onClick={() => onSelect(item.id)}
          >
            {item.icon}
            <span>{item.label}</span>
          </button>
        ))}

        <div className="nav-rule" />

        <div className="sidebar-foot">
          <button type="button" onClick={onToggleTheme}>
            {theme === 'dark' ? <Sun size={15} /> : <Moon size={15} />}
            <span>{nextThemeLabel}</span>
          </button>
          <button type="button" onClick={onToggleLocale}>
            <Globe size={15} />
            <span>{nextLocale.nativeName}</span>
          </button>
          <button type="button" onClick={onLock}>
            <Lock size={15} />
            <span>{t.auth.lockSession}</span>
          </button>
        </div>
      </nav>
    </aside>
  );
}

export function MobileTopBar({
  t,
  extra,
  locale,
  theme,
  board,
  online,
  onOpenQuick,
  onToggleTheme,
  onToggleLocale,
  onLock,
}: MobileTopBarProps) {
  const nextLocale = SUPPORTED_LOCALES.find((l) => l.code !== locale) ?? SUPPORTED_LOCALES[0];
  const nextThemeLabel = theme === 'dark' ? extra.themeLight : extra.themeDark;

  return (
    <header className="mobile-topbar">
      <div className="mobile-brand">
        <span
          className={`mobile-status-dot${online ? '' : ' offline'}`}
          aria-label={online ? t.overview.online : t.overview.offline}
        />
        <div className="mobile-brand-text">
          <strong>{t.common.appTitle}</strong>
          <small>{board || t.overview.transferMode}</small>
        </div>
      </div>

      <div className="mobile-topbar-actions">
        <IconButton label={extra.quickActions} onClick={onOpenQuick}>
          <SlidersHorizontal size={17} />
        </IconButton>
        <IconButton label={nextThemeLabel} onClick={onToggleTheme}>
          {theme === 'dark' ? <Sun size={17} /> : <Moon size={17} />}
        </IconButton>
        <IconButton label={nextLocale.nativeName} onClick={onToggleLocale}>
          <Globe size={17} />
        </IconButton>
        <IconButton label={t.auth.lockSession} onClick={onLock}>
          <Lock size={17} />
        </IconButton>
      </div>
    </header>
  );
}

export function MobileTabBar({ t, activeTab, onSelect }: MobileTabBarProps) {
  const items = buildNavItems(t);

  return (
    <nav className="mobile-tabbar" aria-label={t.aria.primaryNav}>
      {items.map((item) => (
        <button
          key={item.id}
          type="button"
          className={activeTab === item.id ? 'active' : ''}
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

import { I18N, SUPPORTED_LOCALES, type LocaleCode, type Messages } from './generated/i18n';

const STORAGE_KEY = 'inkslip.locale';

export function detectInitialLocale(): LocaleCode {
  try {
    const saved = window.localStorage.getItem(STORAGE_KEY);
    if (saved === 'zh-CN' || saved === 'en') return saved;
  } catch {
    // Ignore storage access errors in restricted webviews.
  }
  const nav = typeof navigator !== 'undefined' ? navigator.language : 'zh-CN';
  return nav.toLowerCase().startsWith('zh') ? 'zh-CN' : 'en';
}

export function saveLocale(code: LocaleCode): void {
  try {
    window.localStorage.setItem(STORAGE_KEY, code);
  } catch {
    // Ignore storage access errors.
  }
}

export interface ExtraMessages {
  themeLight: string;
  themeDark: string;
  quickActions: string;
  groupRoutine: string;
  groupMaintenance: string;
  moreActions: string;
  sortAsc: string;
  sortDesc: string;
  useBrowserTz: string;
  showPassword: string;
  hidePassword: string;
  unsavedLeaveTitle: string;
  unsavedLeaveMsg: string;
  secTypography: string;
  secReadingBehavior: string;
  secRefresh: string;
  secSystemBar: string;
  secPowerHardware: string;
  secTimeRegion: string;
  secWifi: string;
  secTimeSync: string;
  navFonts: string;
  navStandby: string;
  navDevice: string;
  descFiles: string;
  descFonts: string;
  descStandby: string;
  descDevice: string;
  descSettings: string;
}

const EXTRA_MESSAGES: Record<LocaleCode, ExtraMessages> = {
  'zh-CN': {
    themeLight: '浅色模式',
    themeDark: '深色模式',
    quickActions: '快捷操作',
    groupRoutine: '常用操作',
    groupMaintenance: '维护与电源',
    moreActions: '更多操作',
    sortAsc: '升序',
    sortDesc: '降序',
    useBrowserTz: '使用浏览器时区',
    showPassword: '显示密码',
    hidePassword: '隐藏密码',
    unsavedLeaveTitle: '有未保存的设置',
    unsavedLeaveMsg: '当前页面还有未保存的修改，切换页面将丢弃这些更改。确认离开吗？',
    secTypography: '排版与语言',
    secReadingBehavior: '翻页与启动',
    secRefresh: '刷新与待机',
    secSystemBar: '状态栏显示项',
    secPowerHardware: '电源与硬件',
    secTimeRegion: '时区设置',
    secWifi: 'Wi-Fi 连接',
    secTimeSync: '时间同步',
    navFonts: '字库',
    navStandby: '待机',
    navDevice: '设备',
    descFiles: '浏览内置存储与 SD 卡中的书籍和字库，支持上传、排序与目录整理。',
    descFonts: '管理 /fonts/ 下的外置字库，切换正文使用的字库或恢复系统默认字库。',
    descStandby: '编辑待机时显示的电子纸条、1-bit 壁纸与室外天气缓存。',
    descDevice: '查看设备运行状态与实时屏幕，并在支持的平台上进行固件升级。',
    descSettings: '调整阅读排版、显示刷新、电源硬件与网络同步设置。',
  },
  en: {
    themeLight: 'Light mode',
    themeDark: 'Dark mode',
    quickActions: 'Quick Actions',
    groupRoutine: 'Routine',
    groupMaintenance: 'Maintenance & Power',
    moreActions: 'More actions',
    sortAsc: 'Ascending',
    sortDesc: 'Descending',
    useBrowserTz: 'Use browser timezone',
    showPassword: 'Show password',
    hidePassword: 'Hide password',
    unsavedLeaveTitle: 'Unsaved Settings',
    unsavedLeaveMsg: 'You have unsaved changes. Switching tabs will discard them. Leave anyway?',
    secTypography: 'Typography & Language',
    secReadingBehavior: 'Reading & Startup',
    secRefresh: 'Refresh & Standby',
    secSystemBar: 'System Bar Items',
    secPowerHardware: 'Power & Hardware',
    secTimeRegion: 'Timezone',
    secWifi: 'Wi-Fi Connection',
    secTimeSync: 'Time Sync',
    navFonts: 'Fonts',
    navStandby: 'Standby',
    navDevice: 'Device',
    descFiles: 'Browse books and fonts on internal storage and the SD card, upload files, sort, and organize folders.',
    descFonts: 'Manage external fonts in /fonts/, switch the reading font, or restore the system default.',
    descStandby: 'Edit the standby memo slip, 1-bit wallpaper, and cached outdoor weather.',
    descDevice: 'Inspect device status and the live screen, and upgrade firmware on supported boards.',
    descSettings: 'Tune reading typography, display refresh, power and hardware, and network sync.',
  },
};

export function getMessages(code: LocaleCode): Messages {
  return I18N[code];
}

export function getExtraMessages(code: LocaleCode): ExtraMessages {
  return EXTRA_MESSAGES[code];
}

export { SUPPORTED_LOCALES, type LocaleCode, type Messages };

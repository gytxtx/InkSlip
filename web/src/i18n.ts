import type { Lang } from './types';

export interface Messages {
  appTitle: string;
  appSubtitle: string;
  httpNotice: string;
  modeLan: string;
  modeAp: string;
  devStatus: string;
  syncTime: string;
  refresh: string;
  battery: string;
  sdCard: string;
  flashStorage: string;
  freeHeap: string;
  activeFont: string;
  indoorEnv: string;
  diagStat: string;
  uptime: string;
  screenTitle: string;
  screenSub: string;
  screenRefresh: string;
  screenExportPng: string;
  screenUnavailable: string;
  screenSavedPng: string;
  remoteTitle: string;
  actFullClean: string;
  actExitTransfer: string;
  actSleep: string;
  actReboot: string;
  actSent: string;
  actDisconnectNote: string;
  actFail: string;
  cfmExitTitle: string;
  cfmExitMsg: string;
  cfmSleepTitle: string;
  cfmSleepMsg: string;
  cfmRebootTitle: string;
  cfmRebootMsg: string;
  nowReading: string;
  noActiveBook: string;
  bookmarksCount: (n: number) => string;
  wxCard: string;
  wxNoData: string;
  wxEditBtn: string;
  wxQuickSyncBtn: string;
  wxModalTitle: string;
  lblCity: string;
  lblCond: string;
  lblTemp: string;
  lblRange: string;
  lblHumi: string;
  wxAutoBtn: string;
  wxFetching: string;
  wxAutoOk: string;
  wxAutoFail: string;
  wxForecastTitle: string;
  wxForecastHint: string;
  wxBtn: string;
  wxOk: string;
  wxFail: string;
  quickTransfer: string;
  transferDesc: string;
  dropHint: string;
  dropSub: string;
  autoUtf8Label: string;
  transcodedNote: (enc: string) => string;
  clearFiles: string;
  uploadBtn: string;
  uploadCount: (n: number) => string;
  // Library (Books + Fonts)
  libTitle: string;
  libTabBooks: string;
  libTabFonts: string;
  libSubAll: string;
  libSubTrash: string;
  libSearchBooks: string;
  libUploadTxt: string;
  libEmptyBooks: string;
  libEmptyTrash: string;
  libProgressFmt: (pct: number) => string;
  libManageBmk: string;
  libBmkTitle: string;
  libBmkEmpty: string;
  libBmkClearAll: string;
  libBmkDeleted: string;
  libBmkCleared: string;
  libResetProgress: string;
  libResetProgressCfm: (name: string) => string;
  libProgressResetOk: string;
  libActionFail: string;
  // File Manager
  fmTitle: string;
  fmStorageSd: string;
  fmStorageFlash: string;
  fmSpaceFmt: (used: string, total: string, pct: number) => string;
  fmUploadHere: string;
  fmNewFolder: string;
  fmUp: string;
  fmSearch: string;
  fmFilterAll: string;
  fmFilterBooks: string;
  fmFilterFonts: string;
  fmFilterTrash: string;
  fmSortName: string;
  fmSortSize: string;
  fmSortType: string;
  fmItemCount: (n: number) => string;
  fmEmptyDir: string;
  fmNoMatch: string;
  fmBadgeActive: string;
  fmBadgeDeleted: string;
  fmBadgeFont: string;
  fmBadgeDir: string;
  fmActMore: string;
  fmActPreview: string;
  fmActDownload: string;
  fmActRename: string;
  fmActRestore: string;
  fmActDelete: string;
  fmActPurge: string;
  fmActUseFont: string;
  fmMkdirTitle: string;
  fmMkdirPlaceholder: string;
  fmMkdirOk: string;
  fmMkdirFail: string;
  fmRenameTitle: string;
  fmRenameHint: string;
  fmRenameOk: string;
  fmRenameFail: string;
  fmPreviewTrunc: (total: string) => string;
  fmPreviewFail: string;
  fmDownloadFail: string;
  fmCfmSoftDelTitle: string;
  fmCfmSoftDel: (name: string) => string;
  fmCfmPurgeTitle: string;
  fmCfmPurge: (name: string) => string;
  fmCfmRmdirTitle: string;
  fmCfmRmdir: (name: string) => string;
  fmPurged: string;
  fmRestored: string;
  fmRestoreFail: string;
  fmDirNotEmpty: string;
  fmInUse: string;
  fmCancel: string;
  fmConfirm: string;
  fmDropOverlay: string;
  // Fonts
  fontMgr: string;
  fontDesc: string;
  fontUploadBtn: string;
  fontUploadOk: string;
  fontMeta: (px: number, glyphs: number) => string;
  fontBuiltinFull: string;
  fontBuiltinBasic: string;
  fontBadgeBuiltin: string;
  fontBuiltinDesc: string;
  // Settings
  settingsTitle: string;
  setTabReading: string;
  setTabHardware: string;
  setTabNetwork: string;
  setTabSystem: string;
  unsavedHint: (count: number) => string;
  discardBtn: string;
  secReading: string;
  lblLang: string;
  lblPortrait: string;
  optLand: string;
  optPort: string;
  lblFontSize: string;
  lblLayout: string;
  optLayout0: string;
  optLayout1: string;
  optLayout2: string;
  optLayout3: string;
  lblStatusBar: string;
  optBarShow: string;
  optBarHide: string;
  lblKinsoku: string;
  optOn: string;
  optOff: string;
  lblWordWrap: string;
  optWrapKeep: string;
  optWrapSplit: string;
  secDisplay: string;
  lblClean: string;
  lblSleep: string;
  lblRight2s: string;
  optR2sSleep: string;
  optR2sSync: string;
  optR2sClean: string;
  lblBootPage: string;
  optBootModes: string;
  optBootReader: string;
  lblZone: string;
  softOnly: string;
  lblRtcChip: string;
  optRtcBl: string;
  lblRightPin: string;
  optPinAuto: string;
  lblBatCal: string;
  secNetwork: string;
  lblSsid: string;
  lblPass: string;
  phPass: string;
  lblNtp: string;
  phNtp: string;
  scanWifiBtn: string;
  scanningWifi: string;
  scanEmpty: string;
  scanFail: string;
  secOta: string;
  otaDesc: string;
  otaPickBtn: string;
  otaStartBtn: string;
  otaUploading: (pct: number) => string;
  otaCfmTitle: string;
  otaCfm: (name: string, size: string) => string;
  otaOk: string;
  otaFail: (err: string) => string;
  secBackup: string;
  backupDesc: string;
  backupExportBtn: string;
  backupImportBtn: string;
  backupExportOk: string;
  backupImportOk: string;
  backupImportFail: string;
  secWebUi: string;
  lblTheme: string;
  themeSystem: string;
  themeLight: string;
  themeDark: string;
  saveBtn: string;
  savingBtn: string;
  resetBtn: string;
  resetCfmTitle: string;
  // Nav & common
  navOverview: string;
  navLibrary: string;
  navFiles: string;
  navSettings: string;
  sdMounted: string;
  sdNone: string;
  delBtn: string;
  fontActive: string;
  fontUse: string;
  noFonts: string;
  errConn: string;
  pickFile: string;
  uploading: string;
  uploadingIdx: (cur: number, total: number, pct: number) => string;
  uploadOk: string;
  uploadFail: string;
  conflict: string;
  deleted: string;
  delFail: string;
  fontSwitched: string;
  fontFail: string;
  saved: string;
  saveFail: string;
  cfmReset: string;
  resetOk: string;
  resetFail: string;
  timeSynced: string;
  timeFail: string;
  pinTitle: string;
  pinDesc: string;
  pinSubmit: string;
  pinVerifying: string;
  pinWrong: string;
  pinLocked: (sec: number) => string;
  pinInvalid: string;
  lockSession: string;
}

export const I18N: Record<Lang, Messages> = {
  zh: {
    appTitle: 'InkSlip',
    appSubtitle: '2.9" E-PAPER CONSOLE',
    httpNotice: 'HTTP | 仅限可信局域网或设备热点使用',
    modeLan: '局域网',
    modeAp: '设备热点',
    devStatus: '设备状态',
    syncTime: '同步时间',
    refresh: '刷新',
    battery: '电量',
    sdCard: 'SD 卡',
    flashStorage: '内置闪存',
    freeHeap: '可用堆内存',
    activeFont: '当前字库',
    indoorEnv: '室内温湿度',
    diagStat: '刷新 / 阅读',
    uptime: '运行时间',
    screenTitle: '墨水屏实时画面',
    screenSub: '296×128 | 1-BIT',
    screenRefresh: '刷新画面',
    screenExportPng: '导出 PNG',
    screenUnavailable: '暂未获取到屏幕帧缓冲',
    screenSavedPng: '已导出墨水屏截图 PNG',
    remoteTitle: '设备远程指令',
    actFullClean: '全刷清残影',
    actExitTransfer: '退出传书',
    actSleep: '安全休眠',
    actReboot: '重启设备',
    actSent: '指令已发送至设备',
    actDisconnectNote: '设备正在执行指令，Wi-Fi 即将关闭',
    actFail: '指令发送失败',
    cfmExitTitle: '退出传书模式',
    cfmExitMsg: '设备将关闭 Wi-Fi 热点/连接并返回主界面，本网页将断开连接。确定继续？',
    cfmSleepTitle: '进入安全休眠',
    cfmSleepMsg: '设备将保存当前进度与配置并立即深睡，按硬件左键可唤醒。确定休眠？',
    cfmRebootTitle: '重启阅读器',
    cfmRebootMsg: '设备将保存进度并立即重启，当前连接会断开。确定重启？',
    nowReading: '正在阅读',
    noActiveBook: '尚未打开本地书籍（示例文档）',
    bookmarksCount: (n) => `${n} 个书签`,
    wxCard: '室外天气缓存',
    wxNoData: '尚未同步室外天气',
    wxEditBtn: '编辑 / 3 日预报',
    wxQuickSyncBtn: '一键拉取同步',
    wxModalTitle: '编辑并同步室外天气',
    lblCity: '城市',
    lblCond: '天气',
    lblTemp: '温度 (°C)',
    lblRange: '最低 / 最高 (°C)',
    lblHumi: '湿度 (%，可选)',
    wxAutoBtn: '自动获取',
    wxFetching: '获取中...',
    wxAutoOk: '已拉取天气与 3 日预报',
    wxAutoFail: '拉取失败（需联网或检查城市名）',
    wxForecastTitle: '未来 3 日预报（可选）',
    wxForecastHint: '标签 / 天气 / 低温 / 高温',
    wxBtn: '同步天气到设备',
    wxOk: '天气已同步到设备',
    wxFail: '天气同步失败',
    quickTransfer: '快捷无线传书',
    transferDesc: 'TXT 写入 SD /books/（无卡存闪存根目录），.rfnt 写入 /fonts/。',
    dropHint: '点击选择或拖拽 .txt / .rfnt 文件',
    dropSub: '支持多选，顺序原子写入，绝不覆盖同名文件',
    autoUtf8Label: '自动将 GBK / UTF-16 文本转为 UTF-8',
    transcodedNote: (enc) => `已自动从 ${enc} 转码 UTF-8`,
    clearFiles: '清空',
    uploadBtn: '上传到阅读器',
    uploadCount: (n) => `开始上传（${n} 个文件）`,
    libTitle: '书库与字库',
    libTabBooks: '书籍书架',
    libTabFonts: '点阵字库',
    libSubAll: '全部书目',
    libSubTrash: '回收站',
    libSearchBooks: '搜索书名或路径',
    libUploadTxt: '上传 TXT',
    libEmptyBooks: '书库暂无 TXT 书籍，可点击上方按钮上传',
    libEmptyTrash: '回收站为空（软删除的 .txt.del 会保留在此）',
    libProgressFmt: (pct) => `进度 ${pct}%`,
    libManageBmk: '书签',
    libBmkTitle: '书签与进度管理',
    libBmkEmpty: '这本书还没有添加任何书签',
    libBmkClearAll: '清空全部书签',
    libBmkDeleted: '已删除该书签',
    libBmkCleared: '已清空本书书签',
    libResetProgress: '重置进度为 0%',
    libResetProgressCfm: (name) => `将「${name}」的阅读进度重置为开头（保留书签）？`,
    libProgressResetOk: '阅读进度已重置',
    libActionFail: '操作失败',
    fmTitle: '文件管理器',
    fmStorageSd: 'SD 卡',
    fmStorageFlash: '内置闪存',
    fmSpaceFmt: (used, total, pct) => `已用 ${used} / ${total} (${pct}%)`,
    fmUploadHere: '上传到此目录',
    fmNewFolder: '新建目录',
    fmUp: '上级目录',
    fmSearch: '筛选当前目录文件名',
    fmFilterAll: '全部',
    fmFilterBooks: 'TXT',
    fmFilterFonts: '字库',
    fmFilterTrash: '已删',
    fmSortName: '按名称',
    fmSortSize: '按大小',
    fmSortType: '按类型',
    fmItemCount: (n) => `${n} 项`,
    fmEmptyDir: '当前目录为空，可直接拖拽文件到此处上传',
    fmNoMatch: '当前筛选无匹配项',
    fmBadgeActive: '使用中',
    fmBadgeDeleted: '可恢复',
    fmBadgeFont: '字库',
    fmBadgeDir: '目录',
    fmActMore: '更多操作',
    fmActPreview: '预览',
    fmActDownload: '下载',
    fmActRename: '改名 / 移动',
    fmActRestore: '恢复',
    fmActDelete: '移至回收站',
    fmActPurge: '彻底删除',
    fmActUseFont: '启用字库',
    fmMkdirTitle: '新建文件夹',
    fmMkdirPlaceholder: '输入文件夹名称（不含 /）',
    fmMkdirOk: '文件夹已创建',
    fmMkdirFail: '创建失败（名称无效或已存在）',
    fmRenameTitle: '重命名 / 移动',
    fmRenameHint: '修改文件名或输入同存储内的目标完整路径（以 / 开头）',
    fmRenameOk: '路径已更新',
    fmRenameFail: '操作失败（目标冲突、路径无效或文件使用中）',
    fmPreviewTrunc: (total) => `仅显示前 4 KB（总计 ${total}）`,
    fmPreviewFail: '无法预览该文件',
    fmDownloadFail: '下载失败',
    fmCfmSoftDelTitle: '移至回收站',
    fmCfmSoftDel: (name) => `将「${name}」改为 .txt.del？（保留书签与进度，可随时恢复）`,
    fmCfmPurgeTitle: '彻底删除',
    fmCfmPurge: (name) => `彻底删除「${name}」？此操作不可恢复并立即释放空间。`,
    fmCfmRmdirTitle: '删除空目录',
    fmCfmRmdir: (name) => `确认删除空目录「${name}」？`,
    fmPurged: '已彻底删除',
    fmRestored: '已恢复文件',
    fmRestoreFail: '恢复失败（可能存在同名文件）',
    fmDirNotEmpty: '目录非空，请先清空目录内文件',
    fmInUse: '文件正在阅读或使用中，无法操作',
    fmCancel: '取消',
    fmConfirm: '确定',
    fmDropOverlay: '松开即可上传到当前目录',
    fontMgr: '点阵字库（内置 / /fonts/*.rfnt）',
    fontDesc: '固件内置 16px 完整中文字库开箱即用，也可上传或切换外部 .rfnt 1-bit 点阵字库。',
    fontUploadBtn: '上传 .rfnt 字库',
    fontUploadOk: '字库已上传到 /fonts/',
    fontMeta: (px, glyphs) => `${px}px | ${glyphs.toLocaleString()} 字形`,
    fontBuiltinFull: '内置完整字库',
    fontBuiltinBasic: '内置应急字库',
    fontBadgeBuiltin: '内置',
    fontBuiltinDesc: '固件 PROGMEM 内置（无需 SD 卡）',
    settingsTitle: '设备设置',
    setTabReading: '阅读排版',
    setTabHardware: '硬件电源',
    setTabNetwork: '网络校时',
    setTabSystem: '系统维护',
    unsavedHint: (count) => `有 ${count} 项未保存更改`,
    discardBtn: '撤销',
    secReading: '阅读与排版',
    lblLang: '界面语言 / Language',
    lblPortrait: '阅读方向',
    optLand: '横屏 (296×128)',
    optPort: '竖屏 (128×296)',
    lblFontSize: '正文字号',
    lblLayout: '排版预设',
    optLayout0: '标准（6 行，方案 C 默认）',
    optLayout1: '紧凑（7 行，窄边距）',
    optLayout2: '舒适（5 行，宽行距）',
    optLayout3: '大字（4 行）',
    lblStatusBar: '阅读底部状态栏',
    optBarShow: '显示（章节 / 进度 / 时间 / 电量）',
    optBarHide: '沉浸模式（隐藏底栏）',
    lblKinsoku: '中文标点避头尾',
    optOn: '开启',
    optOff: '关闭',
    lblWordWrap: '英文单词与数字换行',
    optWrapKeep: '保持单词完整',
    optWrapSplit: '允许任意位置折行',
    secDisplay: '显示、按键与电源',
    lblClean: '全刷间隔（页，默认 10）',
    lblSleep: '无操作自动休眠（分钟，0=永不）',
    lblRight2s: '右键长按 2 秒动作',
    optR2sSleep: '快速休眠',
    optR2sSync: '启动传书服务',
    optR2sClean: '强制全刷',
    lblBootPage: '开机默认进入',
    optBootModes: '模式选择页',
    optBootReader: '直接续读正文',
    lblZone: '显示时区（固定 UTC 偏移）',
    softOnly: '仅软件时钟已同步，RTC 写入未确认',
    lblRtcChip: '外置 RTC 芯片型号',
    optRtcBl: 'BL8025T（默认）',
    lblRightPin: '右键引脚识别',
    optPinAuto: '自动识别（推荐）',
    lblBatCal: '电池电压校准（mV，-200 ~ +200）',
    secNetwork: '网络与校时',
    lblSsid: '局域网 Wi-Fi 名称（留空则仅用热点）',
    lblPass: 'Wi-Fi 密码',
    phPass: '留空表示不修改',
    lblNtp: '自定义 NTP 服务器（留空用 ntp.aliyun.com）',
    phNtp: '例如 ntp.aliyun.com / time.apple.com',
    scanWifiBtn: '扫描附近 Wi-Fi',
    scanningWifi: '扫描中...',
    scanEmpty: '未扫描到可用 Wi-Fi',
    scanFail: '扫描失败',
    secOta: '无线固件升级 (OTA)',
    otaDesc: '上传本机编译的 ESP8266 .bin 固件包。升级期间请勿断电，完成后自动重启并保留配置与书库。',
    otaPickBtn: '选择 .bin 固件文件',
    otaStartBtn: '开始刷入固件',
    otaUploading: (pct) => `正在写入固件 ${pct}%...`,
    otaCfmTitle: '确认刷入固件',
    otaCfm: (name, size) => `确认刷入固件「${name}」（${size}）？写入完成后设备将自动重启。`,
    otaOk: '固件校验通过，设备正在重启，请稍后重新连接',
    otaFail: (err) => `固件升级失败：${err}`,
    secBackup: '配置备份与恢复',
    backupDesc: '导出当前阅读排版、硬件与网络参数为 JSON 备份（出于安全考虑不包含 Wi-Fi 密码）。',
    backupExportBtn: '导出配置 JSON',
    backupImportBtn: '导入配置 JSON',
    backupExportOk: '配置备份已导出',
    backupImportOk: '已载入备份并应用到设备',
    backupImportFail: '配置文件格式无效或应用失败',
    secWebUi: 'Web 界面外观',
    lblTheme: '颜色主题',
    themeSystem: '跟随系统',
    themeLight: '纯白墨水',
    themeDark: '纯黑反白',
    saveBtn: '保存设置',
    savingBtn: '保存中...',
    resetBtn: '恢复默认设置（保留 Wi-Fi 与进度）',
    resetCfmTitle: '恢复默认设置',
    navOverview: '概览',
    navLibrary: '书库',
    navFiles: '文件',
    navSettings: '设置',
    sdMounted: '已挂载',
    sdNone: '未插卡',
    delBtn: '删除',
    fontActive: '使用中',
    fontUse: '启用',
    noFonts: '未在 /fonts/ 下找到 .rfnt 字库',
    errConn: '连接设备失败',
    pickFile: '请先选择文件',
    uploading: '上传中...',
    uploadingIdx: (cur, total, pct) => `正在上传 ${cur}/${total} (${pct}%)...`,
    uploadOk: '上传完成',
    uploadFail: '上传失败',
    conflict: '同名文件已存在，请改名后重试',
    deleted: '已移至 .txt.del，可随时恢复',
    delFail: '删除失败',
    fontSwitched: '字库已切换',
    fontFail: '切换失败',
    saved: '设置已保存',
    saveFail: '保存失败',
    cfmReset: '确认恢复默认设置？（保留 Wi-Fi 配置和阅读进度）',
    resetOk: '已恢复默认设置',
    resetFail: '重置失败',
    timeSynced: '时间已同步',
    timeFail: '时间同步失败',
    pinTitle: '设备 PIN 验证',
    pinDesc: '请输入墨水屏传书页上显示的 6 位数字 PIN 码',
    pinSubmit: '验证并进入',
    pinVerifying: '验证中...',
    pinWrong: 'PIN 码错误，请核对设备屏幕',
    pinLocked: (sec) => `尝试次数过多，请 ${sec} 秒后重试`,
    pinInvalid: '请输入 6 位数字 PIN',
    lockSession: '锁定会话',
  },
  en: {
    appTitle: 'InkSlip',
    appSubtitle: '2.9" E-PAPER CONSOLE',
    httpNotice: 'HTTP | Trusted LAN or device hotspot only',
    modeLan: 'LAN',
    modeAp: 'Hotspot',
    devStatus: 'Status',
    syncTime: 'Sync Time',
    refresh: 'Refresh',
    battery: 'Battery',
    sdCard: 'SD Card',
    flashStorage: 'Internal Flash',
    freeHeap: 'Free Heap',
    activeFont: 'Active Font',
    indoorEnv: 'Indoor Env',
    diagStat: 'Refresh / Read',
    uptime: 'Uptime',
    screenTitle: 'E-Ink Live Screen',
    screenSub: '296×128 | 1-BIT',
    screenRefresh: 'Refresh',
    screenExportPng: 'Export PNG',
    screenUnavailable: 'Framebuffer unavailable',
    screenSavedPng: 'Saved e-ink screenshot PNG',
    remoteTitle: 'Device Actions',
    actFullClean: 'Full Clean',
    actExitTransfer: 'Exit Transfer',
    actSleep: 'Deep Sleep',
    actReboot: 'Reboot',
    actSent: 'Command sent to device',
    actDisconnectNote: 'Device executing action; Wi-Fi will disconnect shortly',
    actFail: 'Action failed',
    cfmExitTitle: 'Exit Transfer Mode',
    cfmExitMsg: 'The device will turn off Wi-Fi and return to the main menu. This web page will disconnect. Continue?',
    cfmSleepTitle: 'Enter Deep Sleep',
    cfmSleepMsg: 'Progress and config will be saved before deep sleep. Press the hardware reset key to wake. Continue?',
    cfmRebootTitle: 'Reboot Reader',
    cfmRebootMsg: 'Progress will be saved and the device will restart immediately. Continue?',
    nowReading: 'Now Reading',
    noActiveBook: 'No local book opened (built-in guide)',
    bookmarksCount: (n) => `${n} ${n === 1 ? 'bookmark' : 'bookmarks'}`,
    wxCard: 'Outdoor Weather Cache',
    wxNoData: 'No outdoor weather synced yet',
    wxEditBtn: 'Edit / 3-Day',
    wxQuickSyncBtn: 'Quick Sync',
    wxModalTitle: 'Edit & Sync Outdoor Weather',
    lblCity: 'City',
    lblCond: 'Condition',
    lblTemp: 'Temp (°C)',
    lblRange: 'Low / High (°C)',
    lblHumi: 'Humidity (%, optional)',
    wxAutoBtn: 'Auto Fetch',
    wxFetching: 'Fetching...',
    wxAutoOk: 'Fetched weather & 3-day forecast',
    wxAutoFail: 'Fetch failed (needs internet or valid city)',
    wxForecastTitle: '3-Day Forecast (optional)',
    wxForecastHint: 'Day / Cond / Low / High',
    wxBtn: 'Sync Weather to Device',
    wxOk: 'Weather synced',
    wxFail: 'Weather sync failed',
    quickTransfer: 'Quick Upload',
    transferDesc: 'TXT goes to SD /books/ (or Flash /), .rfnt goes to /fonts/.',
    dropHint: 'Click or drop .txt / .rfnt files here',
    dropSub: 'Sequential atomic upload; existing files are never overwritten',
    autoUtf8Label: 'Auto-convert GBK / UTF-16 TXT to UTF-8',
    transcodedNote: (enc) => `Converted from ${enc} to UTF-8`,
    clearFiles: 'Clear',
    uploadBtn: 'Upload to Reader',
    uploadCount: (n) => `Upload (${n} ${n === 1 ? 'file' : 'files'})`,
    libTitle: 'Library & Fonts',
    libTabBooks: 'Bookshelf',
    libTabFonts: 'Bitmap Fonts',
    libSubAll: 'Books',
    libSubTrash: 'Trash',
    libSearchBooks: 'Search title or path',
    libUploadTxt: 'Upload TXT',
    libEmptyBooks: 'No TXT books found. Upload one above.',
    libEmptyTrash: 'Trash is empty (.txt.del files appear here)',
    libProgressFmt: (pct) => `${pct}% read`,
    libManageBmk: 'Bookmarks',
    libBmkTitle: 'Bookmarks & Progress',
    libBmkEmpty: 'No bookmarks saved for this book',
    libBmkClearAll: 'Clear All Bookmarks',
    libBmkDeleted: 'Bookmark removed',
    libBmkCleared: 'All bookmarks cleared',
    libResetProgress: 'Reset Progress to 0%',
    libResetProgressCfm: (name) => `Reset reading progress of "${name}" to 0%? (Bookmarks are kept)`,
    libProgressResetOk: 'Reading progress reset',
    libActionFail: 'Action failed',
    fmTitle: 'File Manager',
    fmStorageSd: 'SD Card',
    fmStorageFlash: 'Internal Flash',
    fmSpaceFmt: (used, total, pct) => `${used} / ${total} used (${pct}%)`,
    fmUploadHere: 'Upload Here',
    fmNewFolder: 'New Folder',
    fmUp: 'Up',
    fmSearch: 'Filter current directory',
    fmFilterAll: 'All',
    fmFilterBooks: 'TXT',
    fmFilterFonts: 'Fonts',
    fmFilterTrash: 'Deleted',
    fmSortName: 'Name',
    fmSortSize: 'Size',
    fmSortType: 'Type',
    fmItemCount: (n) => `${n} ${n === 1 ? 'item' : 'items'}`,
    fmEmptyDir: 'Empty folder. Drop files here to upload.',
    fmNoMatch: 'No matching items',
    fmBadgeActive: 'In Use',
    fmBadgeDeleted: 'Deleted',
    fmBadgeFont: 'Font',
    fmBadgeDir: 'Folder',
    fmActMore: 'More actions',
    fmActPreview: 'Preview',
    fmActDownload: 'Download',
    fmActRename: 'Rename / Move',
    fmActRestore: 'Restore',
    fmActDelete: 'Move to Trash',
    fmActPurge: 'Delete Permanently',
    fmActUseFont: 'Use Font',
    fmMkdirTitle: 'Create Folder',
    fmMkdirPlaceholder: 'Folder name (no /)',
    fmMkdirOk: 'Folder created',
    fmMkdirFail: 'Create failed (invalid or exists)',
    fmRenameTitle: 'Rename / Move',
    fmRenameHint: 'Enter a new name or a full path starting with / on the same storage',
    fmRenameOk: 'Path updated',
    fmRenameFail: 'Rename failed (conflict, invalid path, or in use)',
    fmPreviewTrunc: (total) => `Showing first 4 KB of ${total}`,
    fmPreviewFail: 'Preview failed',
    fmDownloadFail: 'Download failed',
    fmCfmSoftDelTitle: 'Move to Trash',
    fmCfmSoftDel: (name) => `Rename "${name}" to .txt.del? Bookmarks and progress are preserved.`,
    fmCfmPurgeTitle: 'Delete Permanently',
    fmCfmPurge: (name) => `Permanently delete "${name}"? This cannot be undone.`,
    fmCfmRmdirTitle: 'Delete Empty Folder',
    fmCfmRmdir: (name) => `Delete empty folder "${name}"?`,
    fmPurged: 'Permanently deleted',
    fmRestored: 'File restored',
    fmRestoreFail: 'Restore failed (conflict?)',
    fmDirNotEmpty: 'Folder is not empty',
    fmInUse: 'File is currently active and protected',
    fmCancel: 'Cancel',
    fmConfirm: 'Confirm',
    fmDropOverlay: 'Drop files to upload to this folder',
    fontMgr: 'Bitmap Fonts (Built-in / /fonts/*.rfnt)',
    fontDesc: 'Built-in 16px full CJK font works out of the box; upload or switch external .rfnt fonts anytime.',
    fontUploadBtn: 'Upload .rfnt Font',
    fontUploadOk: 'Font uploaded to /fonts/',
    fontMeta: (px, glyphs) => `${px}px | ${glyphs.toLocaleString()} glyphs`,
    fontBuiltinFull: 'Built-in Full Font',
    fontBuiltinBasic: 'Built-in Basic Font',
    fontBadgeBuiltin: 'Built-in',
    fontBuiltinDesc: 'Embedded in firmware PROGMEM (no SD required)',
    settingsTitle: 'Device Settings',
    setTabReading: 'Reading',
    setTabHardware: 'Hardware',
    setTabNetwork: 'Network',
    setTabSystem: 'System',
    unsavedHint: (count) => `${count} unsaved ${count === 1 ? 'change' : 'changes'}`,
    discardBtn: 'Discard',
    secReading: 'Reading & Layout',
    lblLang: 'Language / 界面语言',
    lblPortrait: 'Reading Orientation',
    optLand: 'Landscape (296×128)',
    optPort: 'Portrait (128×296)',
    lblFontSize: 'Body Font Size',
    lblLayout: 'Layout Preset',
    optLayout0: 'Standard (6 lines, Plan C default)',
    optLayout1: 'Compact (7 lines, narrow margins)',
    optLayout2: 'Comfort (5 lines, wide spacing)',
    optLayout3: 'Large (4 lines)',
    lblStatusBar: 'Reader Status Bar',
    optBarShow: 'Show (Chapter / Progress / Time / Bat)',
    optBarHide: 'Immersive (Hide status bar)',
    lblKinsoku: 'CJK Kinsoku Punctuation',
    optOn: 'On',
    optOff: 'Off',
    lblWordWrap: 'ASCII Word & Number Wrap',
    optWrapKeep: 'Keep words intact',
    optWrapSplit: 'Allow arbitrary break',
    secDisplay: 'Display, Keys & Power',
    lblClean: 'Full Clean Interval (pages, default 10)',
    lblSleep: 'Auto Deep-Sleep (minutes, 0 = Never)',
    lblRight2s: 'Right Hold 2s Action',
    optR2sSleep: 'Quick Sleep',
    optR2sSync: 'Start Web Transfer',
    optR2sClean: 'Force Full Clean',
    lblBootPage: 'Default Boot Page',
    optBootModes: 'Mode Select',
    optBootReader: 'Resume Reading',
    lblZone: 'Display Time Zone (fixed UTC offset)',
    softOnly: 'Software clock synced. RTC write unverified.',
    lblRtcChip: 'External RTC Chip',
    optRtcBl: 'BL8025T (Default)',
    lblRightPin: 'Right Key Pin',
    optPinAuto: 'Auto-Detect (Recommended)',
    lblBatCal: 'Battery Voltage Calibration (mV, -200..+200)',
    secNetwork: 'Network & Time',
    lblSsid: 'LAN Wi-Fi SSID (blank = AP only)',
    lblPass: 'Wi-Fi Password',
    phPass: 'Leave blank to keep unchanged',
    lblNtp: 'Custom NTP Server (blank = ntp.aliyun.com)',
    phNtp: 'e.g. pool.ntp.org / time.apple.com',
    scanWifiBtn: 'Scan Wi-Fi',
    scanningWifi: 'Scanning...',
    scanEmpty: 'No Wi-Fi networks found',
    scanFail: 'Scan failed',
    secOta: 'Wireless Firmware Update (OTA)',
    otaDesc: 'Upload a compiled ESP8266 .bin image. Keep power steady; reboots automatically preserving settings and books.',
    otaPickBtn: 'Choose .bin Firmware',
    otaStartBtn: 'Flash Firmware',
    otaUploading: (pct) => `Flashing firmware ${pct}%...`,
    otaCfmTitle: 'Confirm Firmware Flash',
    otaCfm: (name, size) => `Flash "${name}" (${size})? The device will reboot immediately after verification.`,
    otaOk: 'Firmware verified. Device is rebooting; reconnect shortly.',
    otaFail: (err) => `OTA failed: ${err}`,
    secBackup: 'Config Backup & Restore',
    backupDesc: 'Export reading, hardware, and network settings as JSON (Wi-Fi password is never exported).',
    backupExportBtn: 'Export JSON',
    backupImportBtn: 'Import JSON',
    backupExportOk: 'Config JSON exported',
    backupImportOk: 'Config imported and saved to device',
    backupImportFail: 'Invalid config JSON or save failed',
    secWebUi: 'Web Appearance',
    lblTheme: 'Color Theme',
    themeSystem: 'System',
    themeLight: 'Paper White',
    themeDark: 'Ink Black',
    saveBtn: 'Save Changes',
    savingBtn: 'Saving...',
    resetBtn: 'Reset Defaults (Keep Wi-Fi & Progress)',
    resetCfmTitle: 'Reset Default Settings',
    navOverview: 'Overview',
    navLibrary: 'Library',
    navFiles: 'Files',
    navSettings: 'Settings',
    sdMounted: 'Mounted',
    sdNone: 'No Card',
    delBtn: 'Delete',
    fontActive: 'Active',
    fontUse: 'Use',
    noFonts: 'No .rfnt fonts found in /fonts/',
    errConn: 'Connection failed',
    pickFile: 'Please choose a file first',
    uploading: 'Uploading...',
    uploadingIdx: (cur, total, pct) => `Uploading ${cur}/${total} (${pct}%)...`,
    uploadOk: 'Upload complete',
    uploadFail: 'Upload failed',
    conflict: 'File exists. Rename and retry.',
    deleted: 'Moved to .txt.del (recoverable)',
    delFail: 'Delete failed',
    fontSwitched: 'Font switched',
    fontFail: 'Switch failed',
    saved: 'Settings saved',
    saveFail: 'Save failed',
    cfmReset: 'Restore default settings? (Keeps Wi-Fi & progress)',
    resetOk: 'Defaults restored',
    resetFail: 'Reset failed',
    timeSynced: 'Time synced',
    timeFail: 'Time sync failed',
    pinTitle: 'Device PIN Verification',
    pinDesc: 'Enter the 6-digit PIN shown on the e-ink Transfer screen.',
    pinSubmit: 'Unlock Console',
    pinVerifying: 'Verifying...',
    pinWrong: 'Incorrect PIN. Check the device screen.',
    pinLocked: (sec) => `Too many attempts. Retry in ${sec}s.`,
    pinInvalid: 'Please enter a 6-digit PIN.',
    lockSession: 'Lock session',
  },
};

export function formatBytes(bytes: number): string {
  if (!Number.isFinite(bytes) || bytes <= 0) return '0 B';
  if (bytes >= 1024 * 1024 * 1024) return `${(bytes / (1024 * 1024 * 1024)).toFixed(2)} GB`;
  if (bytes >= 1024 * 1024) return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
  if (bytes >= 1024) return `${Math.max(1, Math.round(bytes / 1024))} KB`;
  return `${bytes} B`;
}

export function formatUptime(sec: number): string {
  const h = Math.floor(sec / 3600);
  const m = Math.floor((sec % 3600) / 60);
  if (h > 0) return `${h}h ${m}m`;
  return `${m}m`;
}

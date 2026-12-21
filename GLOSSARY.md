# InkSlip 领域术语表

定义 InkSlip 墨水屏阅读器固件与管理台的统一领域语言，用于消除代码、文档与接口中的歧义。

## 界面、合成与交互

**Screen（界面）**:
导航栈中占据主视图区域的全屏交互单元（如首页、阅读、文件浏览、时钟、设置）。
_Avoid_: Page, View, Mode

**Overlay（浮层）**:
叠加在当前 `Screen` 之上的临时模态层，用于确认对话、操作菜单、数值编辑或短时提示。
_Avoid_: Popup, Modal page, Sub-page

**Compositor（合成器）**:
负责管理多图层 Z 轴叠加顺序、合并脏区并协调墨水屏原子刷新的显示合成模块。
_Avoid_: Renderer, ScreenManager

**SystemBar（系统状态栏）**:
由 `Compositor` 统一托管的全局顶栏图层，用于呈现电量、时间、存储与传书标识；阅读界面禁用该层。
_Avoid_: Header, StatusBar（指单个界面手绘顶栏时）

**ReaderStatusBar（阅读状态栏）**:
位于阅读界面底部的单行状态条，独立于全局 `SystemBar`，用于呈现书签/自动翻页标识、页码或章节、阅读进度条、时间与电量。
_Avoid_: Footer, SystemBar（指阅读页底部状态条时）

**Toast（轻提示）**:
叠加在合成器最顶层、短时展示后自动消失的非阻塞提示条。
_Avoid_: Notice, Banner

**Action（语义动作）**:
输入子系统将物理按键或手势经键位映射翻译后的统一交互意图（如上一项、下一项、确认、返回、主页、快捷动作）。
_Avoid_: KeyEvent, ButtonPress（在界面与组件逻辑层）

**AppModule（应用模块）**:
注册在应用注册表中的独立顶层功能单元，声明入口界面、图标、所需硬件能力、空闲休眠策略与周期任务。
_Avoid_: Mode, Feature

## 阅读、文档与存储

**Document（文档源）**:
阅读管线消费的统一书籍内容抽象，向排版层屏蔽具体文件格式（TXT、后续 EPUB / Markdown 等）的差异。
_Avoid_: BookStream

**Book Page（书页）**:
`Document` 经过当前排版参数分页后形成的单屏正文内容；在阅读语境下可简称 `Page`。
_Avoid_: Screen

**VFS（虚拟文件系统）**:
将内部闪存（`/`）与外部 MicroSD（`/mnt/sd`）统一到单一路径命名空间下的存储访问层。
_Avoid_: StorageManager（指路径命名空间语境时）

**RecordStore（双副本记录存储）**:
提供原子替换与主备双副本校验回退的通用持久化字节存储，用于配置、书籍状态、天气缓存、电子纸条与壁纸。
_Avoid_: IndexStore, KVStore

**PageIndex（页偏移索引）**:
记录某本书在特定排版与字库条件下每一书页起始字节偏移的缓存文件，存放于可清理缓存区，可安全丢弃并重新生成。
_Avoid_: Bookmark index

**BookState（书籍状态）**:
单本书的持久化阅读状态，包含当前阅读字节位置、解码偏好与书签列表。
_Avoid_: BookmarkStore, Progress record

**FileBrowser（文件浏览）**:
面向统一 `VFS` 命名空间的目录遍历与文件管理能力（浏览、新建目录、重命名、删除与恢复）。
_Avoid_: BookLibrary（用于文件管理语境时）

**BookRepository（书籍仓）**:
负责打开书籍 `Document` 并关联对应 `BookState` 与 `PageIndex` 持久化存储的领域仓储。
_Avoid_: BookLibrary, FileManager

## 传书与运行态

**TransferMode（传书模式）**:
按需开启 Wi-Fi（STA 或 WPA2 热点）与本地 Web 服务、用于传书和远程管理的设备运行状态。
_Avoid_: TransferSession, Sync mode

**Pairing PIN（配对码）**:
进入 `TransferMode` 时随机生成的 6 位数字验证码，用于在网页端换取认证令牌。
_Avoid_: WebPassword, Password

**AuthToken（会话令牌）**:
网页端通过 `Pairing PIN` 认证后获得的临时请求凭证，随 `X-Reader-Token` 请求头传递。
_Avoid_: Session, Password

**ReadingContext（阅读上下文）**:
当前打开书籍的活动阅读状态，包含文档源、排版结果与待落盘翻页计数。
_Avoid_: ReadingSession

**ReadingRun（单次阅读计时）**:
用户在阅读界面内连续活跃阅读的时长统计周期。
_Avoid_: ReadingSession, SessionTime

## 字体与待机

**Emergency Font（应急字库）**:
随固件编译内嵌的最小点阵字库，仅包含可打印 ASCII 与界面文案所需字符，用于在缺少外置字库时保证系统界面与引导流程可读。
_Avoid_: Builtin full font, UI font, fallback font

**External Font（外置字库）**:
存放在设备内置文件系统或 MicroSD 卡中、按需流式读取的完整点阵字库，用于正文阅读与任意动态文本渲染。
_Avoid_: Custom font, RFNT font

**StandbyScreen（待机画面）**:
设备进入深度休眠前保留在墨水屏上的静态画面，支持进度卡、定格当前页、电子纸条与自定义壁纸四种形态。
_Avoid_: Sleep screen, Screensaver

**MemoSlip（电子纸条）**:
展示在 `StandbyScreen` 上的离线备忘卡片，包含标题、多行文本与可选二维码。
_Avoid_: SleepNote, Note

**StorageClear（收纳清屏）**:
设备长期断电存放前执行的全白刷屏维护动作，不属于常规休眠原因。
_Avoid_: SleepReason::kStorageClear

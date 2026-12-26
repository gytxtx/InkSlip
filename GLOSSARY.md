# InkSlip 领域术语表

[项目首页](README.md) | [架构蓝图](docs/architecture-v2.md) | [ADR 索引](docs/adr/README.md)

代码、Schema、测试和文档沿用下列英文拼写。面向读者的说明可直接使用中文。表中的领域概念不一定对应同名 C++ 类。

## 界面、合成与输入

| 规范用语 | 含义与边界 |
| --- | --- |
| Screen（界面） | 参与栈导航的主视图，例如首页、阅读和设置。使用 `IScreen` 表达生命周期。避免以 Page 泛指界面 |
| Overlay（浮层） | 叠在当前 Screen 上、优先接收输入的临时模态层，例如确认框和阅读菜单。打开时保留下层工作区 |
| OverlaySlot（浮层存储槽） | 供通用对话框复用的定长存储。一次只容纳一个对象 |
| Toast（轻提示） | 最上层的限时非阻塞提示，到期后恢复原区域 |
| SystemBar（系统状态栏） | 合成器管理的全局顶栏，阅读时隐藏 |
| ReaderStatusBar（阅读状态栏） | Reader 底部的书签、自动翻页、进度、时间和电量信息。`readerStatusBarEnabled` 在阅读中控制这条状态栏 |
| Canvas（画布） | 在单帧像素缓冲上按逻辑视口和裁剪区绘制的接口 |
| Compositor（合成器） | 跟踪脏区，依次合成 Screen、SystemBar、Overlay、Toast，协调面板提交和完成 |
| RefreshScheduler（刷新调度器） | 根据脏区和历史刷新情况选择局部刷新或全刷模式 |
| Action（语义动作） | 经 Keymap 映射后的交互意图，如上一项、确认或返回。物理输入使用 RawKeyEvent |

## 运行时与硬件

| 规范用语 | 含义与边界 |
| --- | --- |
| AppModule（应用模块） | 由 AppRegistry 登记的顶层功能，`AppModuleDescriptor` 声明入口、图标、能力要求和回调 |
| AppRuntime（应用运行时） | 主机和设备共用的事件分发、栈导航、工作区与任务调度主体 |
| Event（事件） / Command（命令） | 事件向接收者传递输入、时钟或结果。命令请求运行时执行导航、保存、模式切换等操作 |
| WorkArena（共享工作区） | Reader、Files 和 TransferMode 互斥使用的一块静态存储。切换所有者后，旧世代句柄失效 |
| Capability Profile（能力档位） | 编译期资源预算和能力分层。具体板型还通过 BoardCaps 标明可用外设 |
| BusManager（总线管理器） / BusGuard（总线守卫） | 前者仲裁共享引脚，后者通过作用域管理占用与归还，退出时恢复空闲状态 |

## 阅读、文档与存储

| 规范用语 | 含义与边界 |
| --- | --- |
| Document（文档源） | 阅读管线消费的内容源，当前由 `TxtDocument` 实现 `IDocument` |
| Book Page（书页） | 当前排版下的一屏正文。仅在明确阅读语境中可简称 Page |
| BookIdentity（书籍身份） | 文件长度与内容采样构成的匹配依据。相同内容可跨路径复用状态，采样有漏检可能 |
| BookRepository（书籍仓） | 打开 Document 并按身份关联 BookState 和 PageIndex |
| ReadingContext（阅读上下文） | 当前书籍的活动文档、排版、偏移和待保存状态，分布在 ReaderScreen 和 ReaderWorkspace 中 |
| ReadingRun（单次阅读计时） | 连续活跃阅读时长和翻页统计，避免与阅读上下文混称 ReadingSession |
| BookState（书籍状态） | 持久化的续读字节偏移、编码偏好与书签列表 |
| PageIndex（页偏移索引） | 特定书籍和排版条件下各书页的起始偏移缓存，可安全丢弃重建 |
| VFS（虚拟文件系统） | 将内部 LittleFS 的 `/` 和 MicroSD 各分区 `/mnt/mmcblk0pN` 统一到一个命名空间 |
| RecordStore（双副本记录存储） | 对持久记录提供主备轮换与恢复，供 BookState、天气和 MemoSlip 使用。配置由 ConfigStore 独立管理 |
| FileBrowser（文件浏览） | 在允许的用户目录下列出、创建、改名或删除文件系统条目的服务。FilesScreen 是设备上的界面 |

## 传书与资源

| 规范用语 | 含义与边界 |
| --- | --- |
| TransferMode（传书模式） | 按需开启 Wi-Fi 和本地 HTTP 服务的运行状态。TransferScreen 是它的交互界面 |
| Web Console（Web 控制台） | 随固件内嵌、由 `GET /` 提供的离线单文件管理页面，用于配对、文件传输和设备配置 |
| AP（热点） / STA（站点） | AP 由设备提供热点，STA 由设备加入已有网络。热点密码只用于入网 |
| Captive Portal（强制门户） | AP 模式下将 DNS 查询指向设备并把门户探测或未知导航重定向到 Web 控制台认证页的机制。仅 AP 会话启用 |
| Pairing PIN（配对码） | 设备为传书会话生成的六位数字字符串，通过 `POST /api/auth` 换取令牌 |
| AuthToken（会话令牌） | 配对成功后签发的临时凭据，放在 `X-Reader-Token` 请求头中 |
| Emergency Font（应急字库） | 编译进固件的最小点阵字库，覆盖可打印 ASCII 和界面文案 |
| External Font（外置字库） | 存放在内部文件系统或 MicroSD 上的独立点阵字库，按需读取。RFNT 是其文件格式 |

## 待机与维护

| 规范用语 | 含义与边界 |
| --- | --- |
| StandbyScreen（待机画面） | 深睡前留在屏幕上的静态画面，可显示进度卡、保留当前画面、电子纸条或自定义壁纸。它不进入导航栈 |
| MemoSlip（电子纸条） | 待机时显示的离线卡片，包含标题、正文和可选的二维码内容 |
| StorageClear（收纳清屏） | 长期存放前将屏幕刷白再休眠的维护动作。与清除分页缓存、恢复默认设置和擦除存储分开处理 |

## 天气与环境传感

| 规范用语 | 含义与边界 |
| --- | --- |
| WeatherSnapshot（室外天气快照） | 经网络同步或外部推送获取并持久化的室外实况与多日预报缓存，带更新时间与过期语义。避免泛称“天气数据”而与本地传感混淆 |
| IndoorReading（室内传感读数） | 由板载环境传感器本地采集的室内温湿度读数，不依赖网络，与室外天气独立更新、校验与降级 |

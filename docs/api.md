# TransferMode 与 HTTP API v2

[项目首页](../README.md) | [设备使用](user-guide.md) | [开发与验证](development.md) | [实机验证](hardware-validation.md)

[API Schema](../schema/api.json) 定义方法、路径、请求头、数据模型和错误码，[配置 Schema](../schema/config.json) 定义字段、类型、权限、范围和默认值。本页说明调用方式及[当前 HTTP 服务](../firmware/src/net/transfer_server.cpp)的实现边界。

**适用范围**：固件已注册 30 条 API 路由，`GET /` 返回内嵌的离线 Web 控制台。AP / STA 传输、断线恢复、栈余量与 OTA 仍为 `PENDING HARDWARE VALIDATION`（见 [HW-10 至 HW-12](hardware-validation.md)）。`native_sim` 不监听 HTTP 端口。

## 连接与配对

1. 在首页打开传书。若 `wifiAutoConnectEnabled` 开启（默认）且已选择 `wifiSsid`，设备先尝试加入该局域网（STA），约 15 秒未连接则切到热点（AP）。关闭自动连接、没有选择网络或网络连接失败时直接启用热点。
2. AP 下短按中键或右键切换入网和地址二维码，先连入设备热点。热点模式启用强制门户：连接后系统通常会自动打开设备控制台的 Pairing PIN 认证页；若未弹出，请手动打开屏幕显示的 `http://` 地址（端口 80）。门户重定向不作用于 `/api` 路径，脚本客户端仍按 JSON 接口调用。STA 下让客户端与设备在同一可达网络。只在可信的本地网络使用，HTTP 明文传输。
3. 使用屏幕上的六位 Pairing PIN 配对。去掉显示分隔空格，**保留前导零**。热点密码、Pairing PIN 和 AuthToken 用途各不相同。
4. 串行发送请求。除 `POST /api/auth` 外，所有 `/api/` 请求都需 `X-Reader-Token`。所有非 GET 请求（含配对）还需 `X-Reader: 1`。普通 JSON 请求使用 `Content-Type: application/json`。JSON 响应带 `Cache-Control: no-store`。
5. 结束时在设备上返回，或发送退出命令。退出后令牌失效。重新成功配对会替换上一次令牌。不要把配对码、令牌、热点二维码或含凭据的截图放进日志和问题报告。

### PowerShell 7 示例

下例只配对、查看设备和列出内部书籍。输入设备显示的完整地址，不要带路径。

```powershell
$base = (Read-Host '设备地址，含 http://').TrimEnd('/')
$pin = (Read-Host '六位配对码' -MaskInput) -replace ' ', ''
$auth = Invoke-RestMethod -Method Post -Uri "$base/api/auth" -Headers @{'X-Reader'='1'} -ContentType 'application/json' -Body (@{pin=$pin} | ConvertTo-Json -Compress) -ErrorAction Stop
$headers = @{'X-Reader-Token'=$auth.token; 'X-Reader'='1'}
Invoke-RestMethod -Uri "$base/api/system" -Headers $headers
Invoke-RestMethod -Uri "$base/api/fs?path=%2Fbooks" -Headers $headers
```

上传时先选取一个未使用的目标名。以下命令会写入设备的 `/books/demo.txt` 和本地的 `./demo-readback.txt`。**内部 LittleFS 会直接打开目标写入**，覆盖中断可能丢失原文件。请先备份或换用新名称。`path` 是目标完整路径，文件内容通过 `multipart/form-data` 发送。下载后可与本地文件比对。

```powershell
$book = Get-Item -LiteralPath (Read-Host '本地 TXT 路径') -ErrorAction Stop
$path = [uri]::EscapeDataString('/books/demo.txt')
Invoke-RestMethod -Method Post -Uri "$base/api/fs/upload?path=$path" -Headers $headers -Form @{file=$book} -ErrorAction Stop
Invoke-RestMethod -Uri "$base/api/fs/file?path=$path" -Headers $headers -OutFile ./demo-readback.txt -ErrorAction Stop
(Get-FileHash -LiteralPath $book.FullName).Hash -eq (Get-FileHash -LiteralPath ./demo-readback.txt).Hash
```

## 路由速查

下面按 `方法 路径` 列出已注册的处理程序。查询参数中的路径按 UTF-8 做 URL 编码，JSON 内的路径直接写绝对路径。写入成功通常返回 `{"ok":true}`。对保存配置、清缓存、重启和休眠等排队命令，响应代表已提交，持久化结果或设备动作需另行核实。

### 配对、系统与配置

| 方法和路径 | 输入或返回 |
| --- | --- |
| `POST /api/auth` | `{"pin":"012345"}`，请求体最多 64 B。返回 `{"token":"…"}` |
| `GET /api/system` | 设备能力、连接模式、SD、时钟、电池、堆与运行时间，字段见 `systemInfo` |
| `POST /api/system/time` | `{"utcSeconds":1767225600}`，最多 64 B。传 UTC Unix 秒，设备日历支持 2020 至 2099 年。不要传毫秒或叠加本地时差 |
| `GET /api/system/screen` | PBM P4 帧缓冲快照，可能包含当前配对信息 |
| `POST /api/system/action` | `{"action":"exitTransfer"}`，最多 96 B。另可用 `sleep`、`reboot`、`storageClear`。收纳清屏会刷白并休眠 |
| `POST /api/system/cache/clear` | 请求清理 `/var/cache/idx` 下的分页索引，保留 BookState |
| `GET /api/config` | 只返回 `public` 字段 |
| `PATCH /api/config` | 最多 512 B。`batteryDisplay` 可选 `icon_percent`（默认）、`icon`、`percent` 或 `voltage`。例如 `{"readingLayout":"compact","readingFontSizePx":16,"utcOffsetMinutes":480}` |
| `POST /api/config/reset` | 重置设置，保留语言、Wi-Fi 网络历史与当前选择、最近书籍路径和偏移 |
| `GET /api/wifi/scan` | 扫描结果 `networks` 最多 12 项 |
| `GET /api/wifi/networks` | 已保存的 Wi-Fi 列表 `networks`（仅 `ssid` 和 `active`，不含密码）和 `maxNetworks` |
| `PUT /api/wifi/active` | `{"ssid":"HomeNet"}`，选择已保存网络为当前 STA 目标 |
| `DELETE /api/wifi/networks?ssid=…` | 忘记已保存网络；若删除当前网络则同时清空 `wifiSsid` 与密码 |

配置 Schema 为 v5（命名规范与迁移见 [ADR-0027](adr/0027-config-naming-settings-ia.md)）：`PATCH /api/config` 只接受新字段名与小写 ASCII 枚举值（旧键名仅在本地 `ConfigStore` 迁移时兼容）。`wifiPassword` 只写，`lastBookPath`、`lastBookOffset`、`lastApp` 为内部字段；未知键、内部字段、旧键名或非法值均会导致解析失败。`utcOffsetMinutes` 仅用于显示，系统接口在边界将内部 2020 年纪元转换为 Unix 秒。

| 配置 | 取值与行为 |
| --- | --- |
| `readingFontSizePx`、`readingLayout`、`readingOrientation` | 正文字号 12/14/16/18/20/24；排版 `standard`/`compact`/`comfort`/`large`；方向 `landscape`/`portrait` |
| `readingFontPath`、`uiFontPath` | 阅读字库与界面字库路径；空值跟随 `/usr/fonts/` 系统默认字库 |
| `kinsokuEnabled`、`asciiWordWrapEnabled`、`readerStatusBarEnabled` | 中文标点避头尾、英文单词换行、阅读底部状态栏开关，默认均开启 |
| `autoTurnIntervalSeconds` | 0 关闭，或 10 至 120 之间的 5 的倍数 |
| `fullCleanIntervalPages`、`invertDisplayEnabled`、`batteryDisplay` | 每 N 页全刷（1 至 100，默认 10）；深色显示默认关闭；电量样式取 `icon_percent`（默认）、`icon`、`percent` 或 `voltage` |
| `startupScreen` | `launcher`、`reader`、`last`。上次功能仅记录阅读、文件、时钟、天气 |
| `standbyMode`、`autoSleepMinutes`、`lowPowerIdleEnabled` | 待机画面取 `progress_card`/`freeze_page`/`memo_slip`/`wallpaper`；无操作休眠 0 至 120 分钟（0 关闭）；空闲节能默认开启 |
| `timeRegion`、`utcOffsetMinutes`、`clock12HourEnabled`、`clockMinimalEnabled`、`clockFullCleanMinutes` | `timeRegion` 取 `fixed`（默认，使用 `utcOffsetMinutes`）、`shanghai` 或 `berlin`，仅影响显示；12 小时制与极简时钟默认关闭；时钟全刷间隔 1 至 120 分钟，默认 10 |
| `autoTimeSyncEnabled`、`ntpServer` | 默认关闭。开启后每次传书会话仅在 STA 连通时尝试一次，服务器留空使用 `pool.ntp.org`。有效的手动校时请求优先于该次自动校时 |
| `systemBarClockEnabled`、`systemBarSdEnabled`、`systemBarNetworkEnabled`、`systemBarBatteryEnabled` | 顶栏时间、SD、网络、电量开关，默认均开启 |
| `quickHoldAction`、`rtcChip`、`rightKeyPin`、`batteryCalibrationMv` | 快捷长按 `sleep`（默认）/`transfer`/`full_clean`；RTC `bl8025t`（默认）/`rx8025t`；右键引脚 `auto`（默认）/`gpio3`/`gpio5`；电池校准 -500 至 +500 mV |
| `sdEnabled`、`sdMaxFrequency`、`fileManagerMode`、`showSystemFilesEnabled` | `sdEnabled` 默认开启，关闭后禁用 SD 探测；`sdMaxFrequency` 取 `4mhz`、`1mhz` 或 `400khz`；`fileManagerMode` 取 `simple`（默认）或 `directory`，只影响设备文件管理器；`showSystemFilesEnabled` 默认关闭，开启后在文件管理器和 `/api/fs/list` 中显示隐藏文件、点文件与操作系统目录（不开放 `/etc`、`/usr`、`/var`） |
| `locale`、`wifiSsid`、`wifiPassword`、`ntpServer` | 界面语言 `zh-CN`（默认）/`en`；Wi-Fi 名称与只写密码；自定义校时服务器 |

`GET /api/system` 返回可选的 `partitions` 数组，每项包含 `number`、`path`、`label`、`state`（`mounted`、`unsupported_fs`、`mount_failed` 或 `limit_exceeded`）；仅 `mounted` 项带 `totalBytes` 与 `freeBytes`。`sdMounted` 表示至少有一个分区可用。

### 文件、书籍与字库

只对 `/books`、`/fonts` 和挂载表中的 `/mnt/mmcblk0pN` 分区及其子路径操作。`/` 仅用于列出虚拟入口；旧 `/mnt/sd` 路径不再可用，`/mnt` 本身不开放。路径必须以 `/` 开头，拒绝 `..`、反斜杠、控制字符和超长路径。移动时两端都要符合规则且位于同一挂载点，跨分区移动返回 409。`/etc`、`/usr`、`/var` 由专用接口管理。

| 方法和路径 | 输入或返回 |
| --- | --- |
| `GET /api/fs` | 必传 `?path=…`，返回 `path` 和 `entries`，最多 16 项，无分页 |
| `GET /api/fs/file` | `?path=…`，下载二进制文件 |
| `POST /api/fs/upload` | `?path=…` 和一个 multipart 文件。覆盖 MicroSD 文件时需能同时容纳新旧两份 |
| `POST /api/fs/mkdir` | 当前从 `?path=…` 取新目录路径 |
| `POST /api/fs/move` | `{"from":"/books/a.txt","to":"/books/b.txt"}`，最多 360 B |
| `DELETE /api/fs` | `?path=…` 直接删除文件或空目录。不支持 `soft=1`，传入时返回 400 |
| `GET /api/books/state` | `?path=…` 指向书籍文件，返回字节偏移、编码偏好和书签 |
| `DELETE /api/books/state` | `?path=…`，移除进度和关联索引。应在原书仍可打开时执行，内容相同的副本也可能受影响 |
| `GET /api/fonts` | 查看阅读与界面活动路径（`activePath`、`activeUiPath`；空值表示默认使用 `/usr/fonts/fusion12.rfnt`）和字库，依次扫描 `/usr/fonts`、`/fonts` 及每个已挂载分区的 `/fonts`，合计最多 16 项 |
| `PUT /api/fonts/active` | `{"path":"/fonts/custom.rfnt","target":"reading"}`，最多 220 B；`target` 为 `reading` 或 `ui`，缺省 `reading`。校验后请求保存选择 |
| `POST /api/fonts/system` | 从设备已有文件安装系统字库，无需上传请求体。先找已挂载分区的 `/fonts/fusion12.rfnt`，不存在时再找 `/fonts/fusion12.rfnt` |

**离线修复字库**：先[生成完整 RFNT](../tools/fonts/fusion-pixel/README.md)，再复制到卡的 `fonts/` 或经上传接口写入内部 `/fonts/`（注意卡上同名文件优先级更高）。安装时复制到 `/usr/fonts/.fusion12.tmp`，校验后改名发布；接口不直接接收上传体，也不传入全文件校验值。安装后核对字库列表并重开书验证。

### 天气、待机与固件

| 方法和路径 | 输入或返回 |
| --- | --- |
| `PUT /api/weather` | 最多 900 B。`{"city":"Shanghai","tempTenths":235,"humidityPct":60}` 表示 23.5 °C、60%。`days` 最多 3 项，`lowC` 和 `highC` 用整摄氏度。可省略 `updatedUtcSec` 让设备填写内部 UTC 秒值 |
| `GET /api/standby/memo` | 读取 MemoSlip 的 `title`、`body` 和 `qrPayload` |
| `PUT /api/standby/memo` | 整体写入，最多 420 B。三个字段分别最多 39、239、95 个 UTF-8 字节。示例 `{"title":"计划","body":"读第六章","qrPayload":""}` |
| `PUT /api/standby/wallpaper` | multipart 文件，上传上限 32,768 B。待机只加载与帧缓冲等长的裸 1-bit 数据，296×128 为 4,736 B，400×300 为 15,000 B。不要带 PBM 头 |
| `DELETE /api/standby/wallpaper` | 删除壁纸文件 |
| `POST /api/ota` | 固件上传入口。ESP8266 平台返回不支持，请按[部署与恢复](deployment.md)串口升级；ESP32 系列已有适配代码，尚无实机验收记录 |

## 失败后如何处理

| HTTP 状态 | 处理建议 |
| --- | --- |
| 400 | 检查字段、类型、字节长度、路径和请求格式 |
| 401 / 429 | 核对配对码或令牌。若有 `retryAfterMs`，等待指定毫秒数。连续输错会延长等待时间，并可能更换配对码 |
| 403 | 检查 `X-Reader: 1` 和允许访问的路径 |
| 404 / 409 | 检查源文件是否存在、卡是否挂载、移动是否跨挂载点 |
| 500 / 501 | 检查存储空间、介质、设备状态或平台功能。MicroSD 上传中断后先核对目标、`.old` 和 `.part`，保留完整副本 |

实现入口包括[请求策略](../firmware/lib/services/request_policy.h)、[配对服务](../firmware/lib/services/auth_service.h)、[JSON 编解码](../firmware/lib/services/api_codecs.h)和[网络核心测试](../firmware/test/test_net_core/test_main.cpp)。新增或更改接口时同步修改 Schema、生成绑定并核对实际处理程序。

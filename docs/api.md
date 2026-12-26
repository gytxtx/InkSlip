# TransferMode 与 HTTP API v2

[项目首页](../README.md) | [设备使用](user-guide.md) | [开发与验证](development.md) | [实机验证](hardware-validation.md)

接口与配置契约以 [api.json](../schema/api.json) 和 [config.json](../schema/config.json) 为单一真源。固件在 [transfer_server.cpp](../firmware/src/net/transfer_server.cpp)（及分模块路由 `transfer_routes_{config,fs,media}.cpp`）中注册了 **30 条 API 路由**与内嵌离线 Web 控制台（`GET /`）。AP / STA 传输峰值、断线恢复与 OTA 仍为 `PENDING HARDWARE VALIDATION`（见 [HW-10 至 HW-12](hardware-validation.md)）；`native_sim` 不监听端口。

## 连接、配对与请求约定

1. **进入传书**：首页打开“传书”。若 `wifiAutoConnectEnabled` 开启且已选定 `wifiSsid`，先尝试连接 STA（约 15 秒超时后回退 AP）；否则直接启动 AP。
2. **接入与门户**：AP 下短按可切换入网与地址二维码，并启用强制门户自动弹出 Pairing PIN 认证页（未弹出时手动访问屏幕显示的 `http://` 地址；`/api` 不重定向）。仅在可信局域网使用明文 HTTP。
3. **认证头与串行**：
   - 除 `POST /api/auth` 外，所有 `/api/*` 请求必须携带 `X-Reader-Token`。
   - 所有非 `GET` 请求（含 `/api/auth`）必须携带 `X-Reader: 1`。
   - 请求须串行发送；JSON 请求带 `Content-Type: application/json`，JSON 响应带 `Cache-Control: no-store`。
4. **凭据边界**：Pairing PIN（6 位数字，去掉显示空格、**保留前导零**）仅用于换取会话 AuthToken；退出传书后令牌失效，重新配对会顶替旧令牌。切勿在日志或截图中暴露 PIN、令牌或热点凭据。

### PowerShell 7 示例

```powershell
# 配对并列出内部书籍
$base = (Read-Host '设备地址，含 http://').TrimEnd('/')
$pin  = (Read-Host '六位配对码' -MaskInput) -replace ' ', ''
$auth = Invoke-RestMethod -Method Post -Uri "$base/api/auth" -Headers @{'X-Reader'='1'} `
  -ContentType 'application/json' -Body (@{pin=$pin} | ConvertTo-Json -Compress) -ErrorAction Stop
$headers = @{'X-Reader-Token'=$auth.token; 'X-Reader'='1'}
Invoke-RestMethod -Uri "$base/api/system" -Headers $headers
Invoke-RestMethod -Uri "$base/api/fs?path=%2Fbooks" -Headers $headers

# 上传并回读校验（内部 LittleFS 直接覆写目标，请先备份或使用新文件名）
$book = Get-Item -LiteralPath (Read-Host '本地 TXT 路径') -ErrorAction Stop
$path = [uri]::EscapeDataString('/books/demo.txt')
Invoke-RestMethod -Method Post -Uri "$base/api/fs/upload?path=$path" -Headers $headers -Form @{file=$book} -ErrorAction Stop
Invoke-RestMethod -Uri "$base/api/fs/file?path=$path" -Headers $headers -OutFile ./demo-readback.txt -ErrorAction Stop
(Get-FileHash -LiteralPath $book.FullName).Hash -eq (Get-FileHash -LiteralPath ./demo-readback.txt).Hash
```

## 路由速查

查询参数路径需按 UTF-8 URL 编码，JSON 内直接写绝对路径。写入成功一般返回 `{"ok":true}`；排队命令（保存配置、清缓存、重启、休眠）返回成功仅表示已入队。

### 配对、系统、配置与 Wi-Fi

| 方法与路径 | 说明与请求体上限 |
| --- | --- |
| `POST /api/auth` | `{"pin":"012345"}`（<= 64 B），返回 `{"token":"…"}` |
| `GET /api/system` | 设备能力、网络、时钟、电池、堆、运行时间及可选 `partitions` 数组（`mounted` 项含总/余容量；`sdMounted` 表示至少一分区可用） |
| `POST /api/system/time` | `{"utcSeconds":1767225600}`（<= 64 B），传 UTC Unix 秒（2020–2099），勿传毫秒或本地偏移 |
| `GET /api/system/screen` | 当前帧缓冲 PBM P4 快照（1=黑、0=白，可能含屏幕配对信息） |
| `POST /api/system/action` | `{"action":"exitTransfer"|"sleep"|"reboot"|"storageClear"}`（<= 96 B） |
| `POST /api/system/cache/clear` | 清理 `/var/cache/idx` 分页缓存，保留 BookState |
| `GET /api/config` | 返回全部 `public` 配置字段 |
| `PATCH /api/config` | 局部更新配置（<= 512 B），仅接受 Schema v5 字段名与小写枚举值 |
| `POST /api/config/reset` | 重置设置，保留语言、Wi-Fi 历史与当前选择、最近书籍记录 |
| `GET /api/wifi/scan` | 扫描周边网络，最多返回 12 项 |
| `GET /api/wifi/networks` | 已保存 Wi-Fi 列表（仅 `ssid` 与 `active`，不回显密码）与 `maxNetworks` |
| `PUT /api/wifi/active` | `{"ssid":"HomeNet"}`，切换当前 STA 目标网络 |
| `DELETE /api/wifi/networks?ssid=…` | 忘记已保存网络；若为当前网络则同步清空 `wifiSsid` 与密码 |

### 文件、书籍与字库

仅开放 `/books`、`/fonts` 与已挂载的 `/mnt/mmcblk0pN` 及其子路径；`/` 仅可列虚拟入口，`/mnt` 与 `/etc`、`/usr`、`/var` 禁止通用访问，旧路径 `/mnt/sd` 已失效。拒绝 `..`、反斜杠、控制字符和跨分区移动（409）。

| 方法与路径 | 说明与限制 |
| --- | --- |
| `GET /api/fs?path=…` | 列目录，最多返回 16 项（无分页） |
| `GET /api/fs/file?path=…` | 下载二进制文件 |
| `POST /api/fs/upload?path=…` | `multipart/form-data` 上传；MicroSD 覆写需同时容纳新旧副本 |
| `POST /api/fs/mkdir?path=…` | 创建目录 |
| `POST /api/fs/move` | `{"from":"…","to":"…"}`（<= 360 B），同挂载点内移动/改名 |
| `DELETE /api/fs?path=…` | 直接删除文件或空目录（不支持 `soft=1`，传入返回 400） |
| `GET /api/books/state?path=…` | 读取书籍字节偏移、编码偏好与书签 |
| `DELETE /api/books/state?path=…` | 删除书籍进度与关联索引（建议在原书可读时调用） |
| `GET /api/fonts` | 返回 `activePath`、`activeUiPath`（空值即 `/usr/fonts/fusion12.rfnt`）及可用字库列表（最多 16 项） |
| `PUT /api/fonts/active` | `{"path":"…","target":"reading"|"ui"}`（<= 220 B，`target` 默认 `reading`），校验后激活 |
| `POST /api/fonts/system` | 离线安装系统字库（无请求体）：优先从已挂载分区的 `/fonts/fusion12.rfnt`，其次内部 `/fonts/fusion12.rfnt` 复制校验并原子发布到 `/usr/fonts/fusion12.rfnt` |

### 天气、待机与 OTA

| 方法与路径 | 说明与限制 |
| --- | --- |
| `PUT /api/weather` | 推送天气（<= 900 B），温度为 0.1 °C 整数（`tempTenths`），`days` 最多 3 天，可省略 `updatedUtcSec`；可选 `windScale`（0–17）与 `days[].popPct`（0–100），未知时不传即可（快照 v3 见 ADR-0030） |
| `GET /api/standby/memo` | 读取 MemoSlip（`title`、`body`、`qrPayload`） |
| `PUT /api/standby/memo` | 整条写入（<= 420 B），三字段上限分别为 39 / 239 / 95 UTF-8 字节 |
| `PUT /api/standby/wallpaper` | multipart 上传裸 1-bit 帧数据（上限 32,768 B；296×128 需精确 4,736 B，400×300 需 15,000 B，无 PBM 头） |
| `DELETE /api/standby/wallpaper` | 删除壁纸 |
| `POST /api/ota` | 固件上传；ESP8266 返回不支持（请走串口升级），ESP32 有适配代码但尚未实机验收 |

## 配置 Schema v5 速查

未知键、旧键名、内部字段（`lastBookPath`/`lastBookOffset`/`lastApp`）或非法值均会导致 `PATCH /api/config` 失败；`wifiPassword` 只写不回显。完整范围与默认值见 [schema/config.json](../schema/config.json) 与 [ADR-0027](adr/0027-config-naming-settings-ia.md)。

| 分组 | 字段与主要取值 |
| --- | --- |
| 阅读与排版 | `readingFontSizePx`（12/14/16/18/20/24）、`readingLayout`（`standard`/`compact`/`comfort`/`large`）、`readingOrientation`（`landscape`/`portrait`）、`readingFontPath`、`uiFontPath`、`kinsokuEnabled`、`asciiWordWrapEnabled`、`readerStatusBarEnabled`、`autoTurnIntervalSeconds`（0 或 10–120 步进 5） |
| 显示与状态栏 | `fullCleanIntervalPages`（1–100）、`invertDisplayEnabled`、`batteryDisplay`（`icon_percent`/`icon`/`percent`/`voltage`）、`systemBar{Clock,Sd,Network,Battery}Enabled` |
| 时间与时钟 | `timeRegion`（`fixed`/`shanghai`/`berlin`）、`utcOffsetMinutes`、`clock12HourEnabled`、`clockMinimalEnabled`、`clockFullCleanMinutes`（1–120）、`autoTimeSyncEnabled`、`ntpServer` |
| 电源与待机 | `standbyMode`（`progress_card`/`freeze_page`/`memo_slip`/`wallpaper`）、`autoSleepMinutes`（0–120）、`lowPowerIdleEnabled` |
| 系统、存储与网络 | `startupScreen`（`launcher`/`reader`/`last`）、`quickHoldAction`（`sleep`/`transfer`/`full_clean`）、`rtcChip`（`bl8025t`/`rx8025t`）、`rightKeyPin`（`auto`/`gpio3`/`gpio5`）、`batteryCalibrationMv`（-500..+500）、`sdEnabled`、`sdMaxFrequency`（`4mhz`/`1mhz`/`400khz`）、`fileManagerMode`（`simple`/`directory`）、`showSystemFilesEnabled`、`locale`（`zh-CN`/`en`）、`wifiSsid`、`wifiPassword`、`wifiAutoConnectEnabled` |

## 错误码处理

| HTTP 状态 | 常见原因与建议 |
| --- | --- |
| `400` | 字段名、类型、长度、路径格式或参数非法 |
| `401` / `429` | PIN 或 Token 无效；含 `retryAfterMs` 时等待退避，连续错输会延长退避并可能重置 PIN |
| `403` | 缺少 `X-Reader: 1` 或访问受限路径 |
| `404` / `409` | 路径不存在、SD 未挂载或跨挂载点移动 |
| `500` / `501` | 存储满/介质故障/平台不支持；MicroSD 覆写中断后请核对原文件、`.old` 与 `.part` |

核心策略与编解码见 [request_policy.h](../firmware/lib/services/request_policy.h)、[auth_service.h](../firmware/lib/services/auth_service.h)、[api_codecs.h](../firmware/lib/services/api_codecs.h) 及 [test_net_core](../firmware/test/test_net_core/test_main.cpp)。

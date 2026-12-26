---
status: accepted
---

# 硬件天气系统：纯 HTTP 多源同步、短时 STA 会话与室内传感闭环

[ADR-0029](README.md) | [架构蓝图](../architecture-v2.md) | [术语表](../../GLOSSARY.md) | [HTTP API](../api.md) | 天气展示与快照 v3 补充见 [ADR-0030](0030-weather-screen-r1-and-snapshot-v3.md)

## 背景

InkSlip 已有 ESP8266 板载 SHT30 温湿度采集和仅靠 `PUT /api/weather` 推送的离线室外天气缓存，但缺少设备端自主联网同步、`WeatherScreen` 实时室内刷新与过期提示、以及 Web 控制台天气回显与配置闭环。在 ESP8266 基线（4 KB 栈、静态 RAM ≤ 53,248 B、BIN ≤ 678,900 B）下直接引入 BearSSL TLS（约 14–22 KB 连续堆、40–60 KB Flash）或 gzip 解压极易触及内存与闪存上限；同时国内网络对海外免费源（如 Open-Meteo）直连不稳定，非官方免 Key 接口（如小米天气）则存在强制 HTTPS、10–30 KB 大响应体与改签限流风险。

## 决策

1. **领域边界**　在术语表中明确分离 `WeatherSnapshot`（室外天气快照，经网络同步或 `PUT /api/weather` 写入，持久化于 `/var/state/weather.bin`）与 `IndoorReading`（板载 SHT30 等本地硬件采集的室内温湿度，独立更新与降级）。本轮聚焦桌面常亮模式（`ClockScreen` / `WeatherScreen`）与按需同步，不引入深睡定时唤醒与新的天气 `StandbyScreen` 模式。
2. **纯 HTTP 轻量数据源抽象**　固件内置三个纯 HTTP 源（零 BearSSL TLS、零 gzip），解析器与 URL 构造（含 UTF-8 百分号编码）放在纯 C++17 零堆的 `firmware/lib/services/` 以便原生单测：
   - `seniverse`（心知天气，默认）：`now.json` + `daily.json`（3 日预报含湿度，单次响应 ≤ 1.5 KB），支持城市名/拼音/`ip`/经纬度。
   - `amap`（高德天气）：`extensions=base` + `extensions=all`，按 6 位 `adcode` 查询。
   - `custom_http`：单次 GET 用户自建或中转的纯 HTTP JSON 端点，复用与 `PUT /api/weather` 同构的精简契约（可用于代理和风、彩云、小米或 Open-Meteo）；若误填 `https://` 返回明确错误码而非静默失败。
   - 继续完整保留 `PUT /api/weather` 离线推送入口。
3. **整次原子提交与未校时容错**　双请求源仅在实况与预报两次请求均成功且校验通过后，才原子写入 `WeatherStore` 并更新 `AppState::weather`；任意一步失败保留上一次完整快照。设备尚未校时（`!timeValid`）时允许以 `updatedUtcSec = 0` 保存和展示，不误判为过期。
4. **短时 STA 同步状态机（不占 `WorkArena`）**　在 `firmware/src/net/` 实现非阻塞 `WeatherSyncController`：`kIdle -> kWifiConnecting (<= 15 s) -> kFetching (<= 10 s) -> 立即关闭 Wi-Fi`。
   - 启停延迟至主循环顶层调度，不在 `Screen::onEvent()` 栈内开 Wi-Fi；不启动 HTTP/DNS 服务，不抢占 `WorkArena`。
   - 自动同步失败采用指数退避（5 min -> 15 min -> 60 min）；在 `WeatherScreen` 按 `kNext` 手动触发可重置退避并立即重试（`kConfirm` 仍一键切换 `ClockScreen`）。
   - 进入 `TransferMode` 或准备深睡时立即中止后台天气同步并让出 Wi-Fi；已在 `TransferMode` 且 STA 连通时直接复用当前 STA 拉取且完成后不关 Wi-Fi。
   - 若 `autoTimeSyncEnabled` 开启且当前时间无效或距上次校时超过 24 h，短时 STA 连通时顺带执行一次短超时 SNTP。
5. **室内传感、过期降级与交互**　`WeatherScreen` 响应 `kTick` 在 `IndoorReading` 变化时按脏区局部刷新，并启用运行期 `IndoorRangeTracker` 记录当日室内极值（不持久化，296×128 紧凑附带、400×300 宽松展示，`ClockScreen` 保持简洁）。无 `kCapTempHumi` 时明确区分无硬件与读取失败（连续失败超阈值降级为 `--` 并记录诊断错误）；室外快照过期（默认 > 6 h）仍保留旧数据并标注更新时刻与过期标识。
6. **配置 Schema、API 与 Web 控制台**　在 `schema/config.json` 向后兼容新增 `weatherSyncEnabled`（默认 `false`）、`weatherProvider`、`weatherLocation`（96 B，统一承载城市/`adcode`/HTTP URL）、`weatherApiKey`（48 B，`write_only` 不回显）、`weatherSyncMinutes`（默认 60），恢复默认时重置；设备端 `SettingsScreen` 仅暴露开关、周期与只读状态。新增 `GET /api/weather`（回显 `WeatherSnapshot`、`IndoorReading` 含当日极值与上次同步状态）与 `POST /api/weather/sync`，修复 Web 控制台 `condCode` 0/1 偏移并补齐配置、同步与 3 日预报手动推送（保持单文件 gzip < 60 KB）。

## 备选方案

- **Open-Meteo / 和风天气 / 彩云天气**：Open-Meteo 服务器在海外导致国内直连超时率高；和风天气强制 HTTPS + gzip，在 ESP8266 上叠加 TLS 与解压窗口风险过高；彩云天气个人免费额度已收紧。
- **小米天气（免 Key，HTTPS 流式过滤）**：免注册体验好，但属非官方接口且强制 HTTPS + 10–30 KB 大响应体，引入 BearSSL 显著压缩 ESP8266 Flash 与堆余量，故改为由用户通过 `custom_http` 或 `PUT /api/weather` 按需中转。
- **仅在 `TransferMode` 顺带同步或桌面常驻 Wi-Fi**：前者无法在桌面模式自动刷新，后者持续开启射频功耗过高。

## 影响

- ESP8266 保持零 TLS / 零 gzip 依赖，静态 RAM 增量主要为配置字段（约 165 B）及少量同步状态字段；HTTP 接收缓冲限定在同步会话期有界分配，需在实机上复测 `kBaseline8266` 预算与峰值堆（HW-07 / HW-10）。
- `firmware/lib/services/` 中的三源解析与映射逻辑可完全在 `native_test` 离线覆盖；ESP32 系列自动复用同一核心与网络逻辑，并按 `BoardCaps::kCapTempHumi` 条件启用室内传感。

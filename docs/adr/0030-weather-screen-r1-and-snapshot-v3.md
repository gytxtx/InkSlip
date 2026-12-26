---
status: accepted
---

# 天气界面 R1 精修与 WeatherSnapshot v3 可选风雨字段

[ADR-0030](README.md) | [ADR-0029](0029-hardware-weather-system.md) | [架构蓝图](../architecture-v2.md)

## 背景

`WeatherScreen`（`SleepPolicy::kDesk`）原版面在 296×128 上将天气状况与城市拼接成一行易触发省略号，硬编码英文 `"Sync..."` / `"Stale"` / `"Err - "` 未本地化，无温湿度传感器的板型仍常驻 24 px 底栏显示 `室内 N/A`，且 400×300 留白偏大。用户确认保留现有“左当前天气 + 右 3 日预报”骨架与 `22.5°C` 小数精度，仅做舒展精修，并扩展可选风力与降水概率字段。

## 决策

1. **保留骨架与交互**：沿用左右分栏、底栏室内条与 `Confirm` 切 `ClockScreen`、`Back` 返回、`Next` 手动同步，不新增天气 `StandbyScreen`（维持 ADR-0029）。城市名移入动态 `SystemBar` 标题（`天气 - 上海`，顶栏 32 B 内截断），左栏只放天气状况（有风力时 `多云  3级`，超宽省略风力后缀优先保天气状况）、高低温与湿度。
2. **底栏按能力收起**：新增统一的 `indoorStripHeight(state, viewport)` 辅助函数，供 `render` 与 `onEvent` 局部刷新脏区共用。仅在 `kCapTempHumi` 存在时绘制底栏（296×128 高 24 px，400×300 高 30 px），无传感器时收起并把空间还给主内容区与底部状态行。底栏右侧显示本地化更新时间 `HH:MM`；过期或同步中改显示反色标签（`已过期` / `同步中`），所有文案走 i18n。
3. **WeatherSnapshot v3 可选字段**：在快照尾部 `checksum` 前追加 `windScale`（实况风力等级 0–17，`0xFF` 未知）和 `dayPopPct[3]`（逐日降水概率 0–100，`0xFF` 未知），`kVersion` 从 2 升为 3。`WeatherStore::validate` 拒绝旧版本记录（沿用 v1→v2 机制，旧 `/var/state/weather.bin` 自动失效重拉，不做字节迁移）。`WeatherSnapshot::empty()` 与 `WeatherStore::save()` 必须将未填字段规范化为 `0xFF`，避免默认 `0` 被误显示为 0 级风或 0% 降水。
4. **多源解析与 API 契约**：`seniverse` 实况 `now.wind_scale` 解析为 `windScale`；`amap` 实况 `lives.windpower` 支持整数或 `"3级"` 形式解析（中文风力区间如 `"3-4级"` 取下限 3）；`pop`（0–100）若出现于 `daily`/`casts` 则顺带解析。两源 HTTP 通道、纯 HTTP 限制与两步原子提交保持不变。`schema/api.json` 中 `weatherPayload`、`weatherStatusResponse` 与 `weatherDay` 增加对应可选字段，UI 在值为 `0xFF` 时省略不画（不画 `--` 占位）。

## 备选方案

- **推翻左右骨架改大字整数温度或上横幅三卡片**：296×128 下用户更偏好保留小数与熟悉布局，故否决。
- **新增 26px 中间档数字点阵**：虽更醒目但增加 Flash 与维护面，R1 复用 `kMedium` 即可达到舒展效果。

## 影响

- `WeatherSnapshot` 因 packed 布局增加 4 B，持久化二进制格式版本升至 3；`PUT /api/weather` 请求体仍 ≤ 900 B，新增可选小整数不会推高常规报文超限。
- `gen_i18n.py` 生成的新词条汉字自动进入 Emergency Font，`gen_ui_assets.py` 补充 `kCloudFog16`（Lucide `cloud-fog`）与 `kCloudDrizzle16`（Lucide `cloud-drizzle`）各 32 B PROGMEM，静态 RAM 增量为 0 B。

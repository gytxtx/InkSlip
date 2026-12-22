---
status: accepted
---

# Wi-Fi 网络历史与自动连接

[ADR-0028](README.md) | [架构蓝图](../architecture-v2.md) | [HTTP API](../api.md)

## 背景

P2 第 14 项要求限制保存的 Wi-Fi 网络数，支持在已保存网络间选择、开关自动连接和忘记网络，同时保证旧配置可迁移、连接失败回退 AP、凭据不回显。配置 Schema 的标量字段不适合承载固定大小的凭据列表，把密码展开为多个公开字段也会增加泄露面和表单噪声。

## 决策

1. **独立的有界记录存储**　新增 `services::WifiHistory`，最多保存 4 个 `{ssid[33], pass[65]}` 条目，整体作为一条记录保存在 `/var/state/wifi.bin`，复用 `VfsRecordStore` 的双副本原子替换和校验和回退。对象本身即序列化记录，由 `TransferServer` 持有，避免在 4 KB 栈上复制整表。
2. **选中的网络仍是配置字段**　`/etc/config.cfg` 继续保存 `wifiSsid`、`wifiPassword` 和新增的 `wifiAutoConnectEnabled`。选中某条历史记录时把其凭据同步回这两个字段；`wifiPassword` 保持只写访问，任何 API 只返回 SSID 与 `active` 标记。
3. **容量与淘汰**　新增网络在满 4 条时淘汰最早的非当前网络，避免新增时静默丢掉正在使用的网络。重复保存同一 SSID 更新密码而不新增条目。忘记当前网络会清空选中状态，其他已保存网络保留。
4. **旧配置迁移**　进入传书模式加载历史时，若记录缺失或损坏，用当前 `wifiSsid`/`wifiPassword` 初始化第一条记录并保存；以后配置中出现未保存的 SSID 也会并入历史。关闭 `wifiAutoConnectEnabled` 或 `wifiSsid` 为空时直接启用 AP，STA 超时仍按现有流程回退 AP。
5. **新增 HTTP 接口**　`GET /api/wifi/networks` 列出历史，`PUT /api/wifi/active` 选择网络，`DELETE /api/wifi/networks?ssid=…` 忘记网络；新增和更新凭据仍复用 `PATCH /api/config`。

## 影响

- 静态 RAM 仅增加一个默认开启的布尔配置字段；约 400 B 的历史记录位于传书会话对象中，运行时堆需在 HW-10 重新测量。
- 忘记网络不会立即断开正在使用的 HTTP 连接，新目标在下次进入传书模式时生效。
- 实际连接失败回 AP、AP / STA 切换和凭据不回显仍需按 HW-10 实机复测。

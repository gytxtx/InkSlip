---
status: accepted
---

# AP 模式强制门户认证

[ADR-0026](README.md) | [架构蓝图](../architecture-v2.md) | [ADR-0007](0007-single-source-schema-codegen.md) | [HTTP API](../api.md)

## 背景

TransferMode 的 AP 热点需要用户手动打开设备地址并输入屏幕显示的 Pairing PIN 才能使用 Web 控制台。手机或电脑连上热点后通常先探测外网连接，如果设备不拦截这些探测请求，系统不会提示用户登录，用户容易误以为热点不可用。控制台已经具备 Pairing PIN 认证页，缺少的是把客户端引导到该页面的强制门户流程。

## 决策

- 仅在 AP 会话中启动通配 DNS 应答器（UDP 53），将所有 A 查询解析到当前热点 IPv4 地址。进入 STA、退出 TransferMode、休眠或 AP 启动失败时立即停止；STA 模式不启动该 DNS。
- AP 模式下，`GET` / `HEAD` 请求若 `Host` 不是热点地址（或为空）且路径不属于 `/api`，返回 `302` 到 `http://<热点地址>/`。该规则覆盖 `captive.apple.com`、`connectivitycheck.gstatic.com`、`www.msftconnecttest.com` 等被 DNS 劫持的主机名。
- AP 模式下未注册的 `GET` / `HEAD` 非 `/api` 路径（例如 `/generate_204`、`/hotspot-detect.html`、`/connecttest.txt` 和浏览器资源）同样重定向到根路径。根路径继续返回内嵌的离线 Web 控制台，由现有 Web 控制台配对页完成 Pairing PIN 认证并换取 AuthToken。
- `/api` 命名空间不参与重定向，保持原有 `401`、`403`、`404` JSON 响应；非 `GET` / `HEAD` 请求也不重定向。重定向响应带 `Cache-Control: no-store`。
- DNS 在每次主循环 tick 最多处理 4 个请求，限制单次工作时间。DNS 绑定失败不阻止热点和直接地址访问，并在本次 AP 会话内不反复重试。

## 备选方案

- **单独实现极简门户页面**：需要额外嵌入和维护界面，也会绕开现有 Pairing PIN 认证页与完整控制台。
- **AP 模式下把所有未知路径（包括 API）都重定向到门户**：会破坏脚本客户端对 404/405 JSON 错误的预期。
- **STA 模式也拦截 DNS 或 HTTP**：会干扰局域网路由器的正常域名解析和外部访问。
- **依赖用户扫码或手动输入地址**：保留为二维码入口，但连接热点后缺少自动发现和认证引导。

## 影响

- 常见手机和桌面系统连入 AP 后可自动弹出控制台配对页；用户取消系统弹窗后仍可通过屏幕地址或二维码访问。
- 仅支持明文 HTTP，仍只应在可信的本地网络使用。热点密码、Pairing PIN 与 AuthToken 的边界不变。
- `DNSServer` 只存在于传书会话的堆对象中，不增加静态 RAM；需要按 HW-10 实测 ESP8266 同时运行 AP、DNS 与 HTTP 时的最低空闲堆、最大连续块和连接稳定性。
- 硬件验证需覆盖 iOS、Android 与 Windows 的探测路径、认证失败退避、退出传书后 DNS 端口关闭，以及 STA 模式下不劫持外部域名。

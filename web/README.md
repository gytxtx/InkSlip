# InkSlip Web 管理端（Preact + Vite）

> 返回项目主页：[README.md](../README.md)

Standalone Preact + TypeScript + Vite management console for the InkSlip multi-platform e-paper reader firmware (`v0.1.0-alpha.1`).

InkSlip 配套的平台无关离线无线传书与设备管理控制台，采用 Preact + TypeScript + Vite 构建，打包为单个无外链的 HTML 文件并经 gzip 压缩后，导出为 `PROGMEM` 头文件 [firmware/src/drivers/web_ui_html.h](../firmware/src/drivers/web_ui_html.h)（当前约 45 KB gzip），供 ESP8266 及 ESP32 系列设备在纯离线 AP 或局域网 STA 模式下直接提供服务。

## 功能概览

- **安全认证**：基于设备屏幕显示的 6 位随机 PIN 码登录（`/api/auth`），支持会话锁定与中英文 / 明暗主题切换。
- **首页总览**：展示设备连接模式、电量、SD 卡与内置闪存容量、可用堆内存、室内外环境、刷新/阅读统计，以及一键校时、室外天气同步与快捷传书。
- **文件管理**：支持 SD 卡与内置闪存目录浏览、新建文件夹、上传、下载、预览、重命名、软删除与恢复。
- **字库管理**：在「点阵字库」选择内置闪存或 SD 卡，上传 `.rfnt` 至 `/fonts/` 并启用。只有正文字体会切换，书名、城市名等界面文字固定使用 Fusion Pixel 12 px。
- **设备设置**：配置 Wi-Fi 扫描与连接、显示时区、排版与阅读参数、右键引脚模式、恢复默认设置以及网页 OTA 固件升级（`/api/ota`）。

## 设备设置接口与备份

`GET /api/status` 在 `config` 中返回设备设置。`POST /api/config` 接收使用相同 ID 和取值的 URL 编码表单，支持部分更新。例如可提交 `readerOrientation=portrait&showStatusBar=false&autoSleepMinutes=0`，其中 `0` 表示关闭自动休眠。重复字段、未知字段和无效值会返回 HTTP 400，整次更新不生效。

`wifiPassword` 只接受写入。表单省略该字段时保留已保存的密码，显式提交空值可清空密码。网页备份使用 `inkslip-config-v2`，`config` 保存与状态接口相同的字段和类型。旧版 JSON 备份无法导入。

## 开发与构建命令

### 安装依赖

```bash
cd web
npm install
```

### 本地 UI 开发（使用内置 Mock 设备 API）

```bash
npm run dev
```

### 连接局域网真实设备调试

通过 `ESP_HOST` 将 `/api/*` 请求代理到设备真实地址：

```powershell
# PowerShell
$env:ESP_HOST="http://192.168.1.36"; npm run dev
```

```bash
# Bash / macOS / Linux
ESP_HOST=http://192.168.1.36 npm run dev
```

### 类型检查、导出固件头文件与校验

```bash
npm run typecheck
npm run build:fw
```

`npm run build:fw` 会生成单文件 `dist/index.html`，以最高压缩级别进行 gzip 压缩、计算内容 ETag，并自动写入 `firmware/src/drivers/web_ui_html.h`。

完成后在仓库根目录运行校验脚本，确认产物无外部网络依赖且全部 API 标记完整：

```bash
cd ..
node tools/check_web.mjs
```

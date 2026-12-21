# InkSlip Web 管理台

> [项目主页](../README.md) | [固件说明](../firmware/README.md)

InkSlip 的离线无线传书与设备管理控制台，使用 Preact + TypeScript + Vite 构建。产物打包成单个无外链的 HTML，经 gzip 压缩后导出为 `PROGMEM` 头文件 [firmware/src/drivers/web_ui_html.h](../firmware/src/drivers/web_ui_html.h)（约 49 KiB gzip），由设备在 AP 或局域网 STA 模式下直接提供，全程无需联网。

## 功能

- **认证**：输入设备屏幕上的 6 位随机 PIN（`/api/auth`）；支持中英文与明暗主题。
- **总览**：连接模式、电量、SD 卡与内置闪存容量、可用堆内存、室内外环境、刷新与阅读统计；一键校时、同步室外天气、快捷传书。
- **文件**：浏览 SD 卡与内置闪存，新建文件夹、上传、下载、预览、重命名、软删除与恢复。
- **字库**：在「点阵字库」选择存储位置，上传 `.rfnt` 到 `/fonts/` 并启用。只有正文字体会切换，书名与城市名等界面文字固定使用 Fusion Pixel 12 px。
- **设置**：Wi-Fi 扫描与连接、显示时区、排版与阅读参数、右键引脚模式、恢复默认、网页 OTA（`/api/ota`）。

## TXT 编码与预览

概览、书库和文件页默认在上传前预览 TXT。浏览器在本地检查前 64 KiB，优先识别 BOM，再尝试无 BOM 的 UTF-16、UTF-8 和 GB18030。推测可能出错，请核对预览，必要时手动选 GBK、Big5、Shift_JIS 或 Windows-1252。可逐本选择原样上传，也可取消勾选预览以跳过整批转换。

确认时按 64 KiB 分块严格解码，保留跨块字符，去掉开头的 Unicode BOM，将 CRLF 和 CR 统一为 LF，输出同名 UTF-8 文件。浏览器暂存本批输出 Blob，空间不足时请分批上传。文件尾损坏时可改选编码或原样上传。预览阶段取消不会发送本批文件。上传开始后沿用原有顺序写入规则，冲突会停止队列，已写入文件保留。

## 设置接口与备份

- `GET /api/status` 在 `config` 字段返回设备设置。
- `POST /api/config` 接收使用相同字段 ID 的 URL 编码表单，支持部分更新，例如 `readerOrientation=portrait&showStatusBar=false&autoSleepMinutes=0`（`0` 表示关闭自动休眠）。重复字段、未知字段或无效值返回 HTTP 400，整次更新不生效。
- `wifiPassword` 只可写入：省略则保留已保存密码，显式提交空值则清空。
- 网页备份格式为 `inkslip-config-v2`，`config` 的字段与类型和状态接口一致；旧版 JSON 备份无法导入。

## 开发

```bash
cd web
npm install
npm run dev          # 使用内置 Mock 设备 API
```

连接真实设备调试，通过 `ESP_HOST` 把 `/api/*` 代理到设备地址：

```powershell
$env:ESP_HOST="http://192.168.1.36"; npm run dev
```

```bash
ESP_HOST=http://192.168.1.36 npm run dev
```

## 构建与校验

```bash
npm run typecheck
npm test
npm run build:fw
cd ..
node tools/check_web.mjs
```

`build:fw` 生成单文件 `dist/index.html`，以最高等级 gzip 压缩并计算 ETag，写入 `firmware/src/drivers/web_ui_html.h`。该头文件由脚本生成，请勿手改，并与源码改动一起提交。`check_web.mjs` 确认产物不含外部网络依赖且全部 API 标记齐全。头文件变化后还需在 `firmware/` 运行 `pio run -e esp8266`。

## 约定

- 包体保持自包含，gzip 后远低于 80 KB，不引用任何外部脚本、样式或 CDN。
- 所有设备请求经 `src/api.ts` 的串行 `enqueue()` 队列发出，避免单连接的 ESP8266WebServer 因并发而卡住。
- 修改 `/api/*` 时同步更新 `firmware/src/drivers/web_service.cpp`、`web/src/api.ts`、`web/vite.config.ts` 中的 Mock 与 `tools/check_web.mjs` 的 `requiredTokens`。非 GET 接口需带 `X-Reader: 1`，需认证的接口需带 `X-Reader-Token`。

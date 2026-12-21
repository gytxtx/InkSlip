---
status: accepted
---

# 外置资源交付、完整性校验与离线恢复契约

解决全量中文字库外置（ADR-0002）与 Web 管理台单文件离线运行（< 60 KB gzip、零外链）之间的资源来源与异常恢复问题，明确 M2.x 固件校验契约与 M3/M4 交付验收标准。

## Decision

1. **三条互补资源交付通道**：
   - **完整安装包（出厂 / 首次刷机）**：固件二进制（`firmware.bin`）+ 独立 LittleFS 资源镜像（内置 `/usr/fonts/fusion12.rfnt`，由 `tools/gen_builtin_fonts.py --rfnt-out` 构建）；刷机工具同时烧录应用分区与 LittleFS 分区实现开箱即用。
   - **离线资源恢复（主恢复路径）**：用户脱离互联网时可通过 AP 模式访问 Web 管理台，在本地选择随发行包提供的 `.rfnt` 文件，经 `POST /api/fonts/system`（M3 实现）流式上传至 `/usr/fonts/.fusion12.rfnt.tmp` 并激活。
   - **可选在线恢复（浏览器侧按需获取）**：当用户手机/电脑具备公网连接时，Web 管理台可提供显式“下载并上传默认字库”按钮，由浏览器侧拉取对应版本的 `.rfnt` 资产后再经同一 `POST /api/fonts/system` 上传至设备；Web SPA 本身**绝不**内嵌完整中文字库、**绝不**在启动期加载任何外部脚本/样式/CDN 资源，保持离线单文件 < 60 KB gzip 约束。
2. **激活前强校验与故障隔离（`services::ResourcePackageValidator`）**：
   - 上传前执行剩余空间预检（`checkUploadSpace()`，保留至少 4 KB 内部闪存余量，空间不足返回 `ErrorCode::kNoSpace` 且不触碰现有文件）。
   - 流式写入临时文件 `.tmp` 完成后，调用 `installValidatedFont()` 校验魔数 `"RFNT"`、版本 `1`、字号与行高范围、字形表界限、首尾码点单调性与位图边界及可选完整 FNV-1a CRC（单次栈缓冲 <= 256 B）。
   - 若写入中断、截断或校验失败，立即删除 `.tmp` 并保留原可用外置字库；仅在校验全部通过后原子重命名激活。
3. **应急字库独立可用底线**：
   - 固件内嵌约 8.2 KB `Emergency Font` 必须独立支撑开机引导、主菜单、设置、错误提示、`TransferMode` 二维码与 6 位 `Pairing PIN` 展示及离线字库恢复全流程，无需依赖 SD 卡或任何外置字库。

## Considered Options

- **将完整 288 KB 中文字库直接打入 Web SPA**：会直接突破 < 60 KB gzip 预算并反向挤占固件 Flash 程序区。
- **上传直接覆写 `/usr/fonts/fusion12.rfnt`**：写入中途断电或传输截断会导致旧字库被破坏。

## Consequences

- M2 阶段已落地零堆校验器 `ResourcePackageValidator` 与单元测试；M3 实现 `/api/fonts/system` 与 Web 恢复 UI 时直接复用同一校验与原子替换路径。

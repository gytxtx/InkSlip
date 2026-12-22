---
status: accepted
---

# UI 字库默认使用系统外置字库

[ADR-0025](README.md) | [架构蓝图](../architecture-v2.md) | [ADR-0002](0002-external-full-cjk-font.md) | [ADR-0018](0018-resource-delivery-and-offline-recovery.md) | [ADR-0024](0024-ui-and-reading-font-split.md)

## 背景

[ADR-0024](0024-ui-and-reading-font-split.md) 让界面默认使用内嵌 Emergency Font，虽然保证缺卡或坏字库时菜单可读，但标准资源镜像已经安装完整 `/usr/fonts/fusion12.rfnt`，界面仍需用户手动选择外置字库才能获得完整字形。阅读字库已经在 `activeFontPath` 为空时尝试系统默认外置字库，界面应与之一致，同时保留 Emergency Font 作为最终兜底。

## 决策

- `activeUiFontPath` 为空时，界面字库先尝试 `/usr/fonts/fusion12.rfnt`；显式路径优先于系统默认字库。配置 schema 仍为 v3，现有空值无需迁移。
- 界面渲染链固定为 `UI External Font（activeUiFontPath 或系统默认） -> Emergency Font`。文件不存在、RFNT 无效、打开失败、缺字或读取失败时，整体或按码点回退 Emergency Font，保证菜单、配对与恢复路径仍可读。
- 已打开的系统默认字库在被安装接口替换后，若当前界面字库使用系统默认路径，主动强制重开并清空缓存；其他界面字库路径不受影响。
- 设置页和 Web 控制台的“默认”选项显示为系统默认字库，不再标注为内置应急字库。
- `AppRuntime` 的常驻 `UiFontWorkspace`、8 槽缓存、双流上限和阅读分页独立身份保持不变。

## 备选方案

- **把 `/usr/fonts/fusion12.rfnt` 写入 `activeUiFontPath` 默认值**：会让空值语义与现有配置迁移复杂化，且无法自然表达“系统字库被替换后跟随生效”。
- **继续默认使用 Emergency Font**：缺少完整 CJK 界面字形，用户需额外配置才能使用标准镜像中的系统字库。
- **界面字库读取失败时再回退 `/fonts/` 用户目录**：会掩盖坏字库并增加存储访问，直接回退 Emergency Font 更可预测。

## 影响

- 标准资源镜像中存在系统字库时，界面默认使用 `/usr/fonts/fusion12.rfnt`，会增加 8 槽缓存的存储读取；ESP8266 静态 RAM 布局不变。
- 空文件系统或系统字库缺失、损坏时，界面自动回到 Emergency Font，仍满足离线引导与恢复要求。
- 硬件验证清单 HW-06 与 HW-20 需覆盖默认系统字库生效、缺失或损坏时回退 Emergency Font，以及系统字库替换后的热重载。

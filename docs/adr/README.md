# 架构决策索引

[项目首页](../../README.md) | [架构蓝图](../architecture-v2.md) | [术语表](../../GLOSSARY.md)

ADR 保存决策背景、备选方案和影响。`status: accepted` 表示方案已采纳，交付情况见[阶段与验收](../architecture-v2.md#阶段与验收)，板上结果见[实机验证](../hardware-validation.md)。修订旧决策时保留原编号，在新旧记录中相互引用，并更新本表和蓝图。

| 编号 | 主题 | 决策 | 关键影响 |
| --- | --- | --- | --- |
| 0001 | 平台 | [双轨零堆核心与能力分层](0001-dual-track-zero-heap-core.md) | 限定纯 C++17 核心和基线能力 |
| 0002 | 字库 | [外置完整中文字库](0002-external-full-cjk-font.md) | 区分内嵌应急字库与独立资源，交付见 0018 |
| 0003 | 显示 | [自研 MIT 面板驱动](0003-in-house-mit-panel-drivers.md) | 将控制器时序和坐标映射收在驱动内 |
| 0004 | 运行时 | [静态 Screen 栈与事件、命令](0004-screen-stack-and-command-runtime.md) | 统一模拟器和设备的导航入口，生命周期见 0014 |
| 0005 | 平台 | [PlatformIO 与 Arduino Core](0005-unified-arduino-core-hal.md) | 复用跨芯片硬件抽象层 |
| 0006 | 显示 | [单帧 Canvas 与视口](0006-single-frame-viewport-canvas.md) | 按板型分配一份帧缓冲 |
| 0007 | 契约 | [Schema 与 REST API](0007-single-source-schema-codegen.md) | 由同一份定义生成 C++ 和 TypeScript 绑定 |
| 0008 | 显示 | [图层合成与 OverlaySlot](0008-zero-buffer-zorder-compositor.md) | 按脏区合成，异步完成见 0016 |
| 0009 | 存储 | [VFS 与目录规范](0009-linux-fhs-vfs-layout.md) | 隔离用户区和系统目录，约束 MicroSD 写入 |
| 0010 | 输入 | [语义输入和应用注册表](0010-evdev-input-and-app-registry.md) | 分离物理按键、Action 和应用能力 |
| 0011 | 阅读 | [Document 与内存约束](0011-document-seam-and-memory-invariants.md) | 隔离格式、限制栈和静态缓冲 |
| 0012 | 运行时 | [互斥 WorkArena](0012-mode-scoped-work-arena.md) | 阅读、文件与传书共享存储 |
| 0013 | 资源 | [资源预算与遥测](0013-resource-budget-and-telemetry.md) | 区分构建预算与运行时水位 |
| 0014 | 运行时 | [Screen 生命周期与世代校验](0014-screen-lifecycle-and-arena-ownership.md) | 细化 0004 和 0012，明确挂起、恢复与释放顺序 |
| 0015 | 恢复 | [零堆错误处理](0015-zero-heap-error-and-fault-recovery.md) | 约定命令溢出、刷屏和存储故障的处理 |
| 0016 | 调度 | [协作任务与刷新完成](0016-cooperative-bounded-tasks.md) | 分片执行并保护面板占用中的帧缓冲 |
| 0017 | 阅读 | [书籍身份和分页缓存](0017-book-identity-and-cache-invalidation.md) | 保留 v3 的设计依据，采样与格式由 0021 修订 |
| 0018 | 字库 | [资源交付与离线恢复](0018-resource-delivery-and-offline-recovery.md) | 验证资源后激活，保留应急路径 |
| 0019 | 电源 | [深睡与诊断](0019-power-state-machine-and-diagnostics.md) | 保存进度、处理收尾失败，唤醒从持久状态重建 |
| 0020 | 部署 | [ESP8266 4m2m 布局](0020-esp8266-flash-and-recovery.md) | 区分程序升级、资源安装与整片恢复 |
| 0021 | 阅读 | [书籍中段采样](0021-book-middle-sample.md) | 修订 0017，BookState 和 PageIndex 改用 v4 |
| 0022 | 交互 | [墨水屏视觉与双键操作](0022-eink-ui-design-system-and-interaction.md) | 统一阅读状态栏、菜单与双视口布局 |
| 0023 | 运行时 | [桌面时钟与上次功能恢复](0023-clock-and-resume.md) | 约束校时、恢复入口与跳页资源 |
| 0024 | 字库 | [分离 UI 字库与阅读字库](0024-ui-and-reading-font-split.md) | 常驻轻量界面字库缓存，双流上限与独立分页身份 |
| 0025 | 字库 | [UI 字库默认使用系统外置字库](0025-default-ui-external-font.md) | 修订 0024，空界面路径先尝试 `/usr/fonts/fusion12.rfnt`，失败回退 Emergency Font |
| 0026 | 传书 | [AP 模式强制门户认证](0026-ap-captive-portal.md) | 仅 AP 会话启用通配 DNS 和探测重定向，复用 Pairing PIN 认证页，API 路径保持不变 |
| 0027 | 配置 | [配置命名规范、Schema v5 迁移与设置信息架构](0027-config-naming-settings-ia.md) | 统一字段与枚举命名，规范设备和 Web 设置分组，旧配置自动映射迁移 |
| 0028 | 网络 | [Wi-Fi 网络历史与自动连接](0028-wifi-history.md) | 有界凭据历史、选择/忘记与旧配置迁移 |
| 0029 | 天气 | [硬件天气系统](0029-hardware-weather-system.md) | 纯 HTTP 多源同步、短时 STA 状态机、室内传感与 Web 闭环 |
| 0030 | 天气 | [天气界面 R1 精修与 WeatherSnapshot v3](0030-weather-screen-r1-and-snapshot-v3.md) | 保留左右骨架与小数温度，按能力收起室内底栏，扩展可选风力/降水字段（修订 0029 天气展示） |

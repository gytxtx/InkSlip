---
status: accepted
---

# ESP8266 保留标准 4m2m 映射，显式部署 LittleFS

## Decision

继续使用 espressif8266 4.2.1 的 eagle.flash.4m2m.ld 与 eboot。完整安装以一次连接核验目标、备份及输入镜像，在 stub 中擦除并验证全片，再按固定偏移写入和校验。普通升级仅写应用镜像。禁止正常启动时自动格式化。详见[部署与恢复](../deployment.md)。

## Considered Options

- 4m1m 减少了字体和书籍空间，不能扩大单个应用的映射窗口。
- 4m3m 只剩 1 MiB 给运行和暂存镜像，两份达到现有 678,900 B 预算时无法并存。
- 自制引导程序会改变恢复链，当前没有必要。

## Consequences

LittleFS 实际为 2,072,576 B。首次使用必须提供资源镜像。文件系统损坏时保留原始数据和 Emergency Font，需显式重新部署或恢复。OTA 仍需 M3 实现传输和验证。

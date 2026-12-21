---
status: accepted
---

# 精简 Linux FHS 目录规范与统一 VFS 挂载

引入统一虚拟文件系统（`VFS`），将内部 LittleFS 挂载为根 `/`，将外部 MicroSD 挂载为 `/mnt/sd`（阅读期间保持只读语义），内部闪存遵循精简 Linux FHS 分工：`/etc/`（可变系统配置）、`/usr/fonts/`（预置系统外置字库）、`/var/state/`（持久业务状态）、`/var/cache/`（可安全删除重建的分页索引缓存）、`/books/` 与 `/fonts/`（用户内容，与 `/mnt/sd/` 对称）。

## Considered Options

- **沿用 v0.1 的零散目录（`/config/` + `/idx/` + 双介质布尔标志）**：路径缺乏统一命名空间，持久化状态与可丢弃缓存混杂，代码各处需传递 `bool fromSd` 参数。
- **嵌入式 `/system` + `/data` 分区风格**：将系统与用户数据二分，但缺少 `/etc`、`/var/state`、`/var/cache` 之间对配置、状态与可清理缓存的显式隔离。

## Consequences

- 业务层与 Web API 统一以单一 VFS 路径标识文件，不再到处传递 `fromSd` 二元组。
- `/var/cache/` 可在存储空间紧张或排查故障时一键安全清空，不影响 `/etc/` 配置与 `/var/state/` 中的阅读进度和书签。
- 设备端 `FileBrowser` 与通用 `/api/fs` 接口默认仅暴露用户区（`/books`、`/fonts`、`/mnt/sd`），系统目录 `/etc`、`/usr`、`/var` 对通用路径写删保持隔离保护，仅经由专用接口（`/api/config`、`/api/fonts`、`/api/books/state`、`/api/system/cache/clear`）安全操作。

---
status: accepted
---

# 基于轻量内容指纹的书籍身份校验与 9 因子分页缓存失效

[ADR-0017](README.md) | [架构蓝图](../architecture-v2.md)

> 下文记录原始 v3 方案。[ADR-0021](0021-book-middle-sample.md) 已将身份匹配和存储格式修订为 v4。头尾两段、96 位和 512 B 的描述仅适用于旧方案。排版缓存还区分文本编码。

解决单纯依赖路径 FNV-1a 哈希带来的重命名丢失进度、同路径等长替换串读与哈希碰撞风险，同时将 `PageIndex` 确立为严格可丢弃缓存，确保索引损坏或排版变更绝不破坏持久 `BookState`。

## 决策

1. **96 位轻量内容指纹（`reader::BookIdentity`）**：
   - `computeBookIdentity()` 仅执行至多两次 256 B 读取（文件头 `<= 256 B` 的 `headHash` 与文件尾 `<= 256 B` 的 `tailHash`），结合 `fileSize` 组成 96 位内容指纹 `{fileSize, headHash, tailHash}`，单次栈占用 <= 256 B，开书无需扫描全文件。
   - `BookState`（格式 v3）与 `PageIndex`（格式 v3）文件头均写入完整的 `{fileSize, headHash, tailHash}` 并通过 CRC 校验；仓储以 `c<contentKey>_<fileSize>.state` / `.ridx` 作为主键。
   - **重命名 / 移动**：`fileSize`、`headHash`、`tailHash` 不变，开书自动恢复原阅读进度与书签。
   - **同路径替换（含等长替换）**：头/尾指纹变化，旧状态与旧索引自动失效，避免落入错误偏移。
   - **哈希碰撞**：即使不同文件命中同一路径或目录键，头内 96 位指纹校验仍会拒绝误用。
2. **字符边界安全的源文件偏移恢复**：
   - 阅读进度始终以源文件字节偏移为核心持久字段（而非页码）；恢复偏移与加载书签时通过 `alignOffsetToCharBoundary()` 修正：
     - UTF-8：若落入续字节 `10xxxxxx`，最多回退 3 字节至首字节。
     - UTF-16 LE/BE：按 BOM 相对 2 字节对齐；若命中低代理项（`U+DC00..U+DFFF`），回退 2 字节至对应高代理项。
3. **9 因子 `PageIndex` 失效条件与故障隔离**：
   - `PageIndex` 缓存校验覆盖全部 9 类失效条件：
     1. 文件内容或身份变化（`fileSize`、`headHash`、`tailHash`）
     2. 字体变化（`fontIdentity`）
     3. 字号变化（`fontPixelSize`）
     4. 行间距变化（`lineStepPx`）
     5. 页边距变化（`marginX`、`marginTop`、`marginBottom`）
     6. 视口尺寸变化（`viewportW`、`viewportH`）
     7. 屏幕方向变化（`portrait`）
     8. 排版算法版本变化（`kPaginatorAlgoVersion`）
     9. 索引格式版本变化（`kFormatVersion`）
   - 若 `.ridx` 损坏、截断或版本/哈希不匹配，`PageIndex::tryLoadFromVfs()` 自动删除损坏缓存并原地重建，绝不影响 `/var/state/books/` 下的 `BookState`。

## 备选方案

- **开书计算整文件 SHA-256**：在 ESP8266 上读取数 MB MicroSD 书籍耗时数秒且增加额外加密库代码体积。
- **仅以路径哈希标识书籍**：无法应对移动/重命名、同路径等长替换或 32 位哈希碰撞。

## 影响

- 开书指纹校验恒定 O(1)（至多 512 B I/O），完全兼容 ESP8266 4 KB 栈约束。
- `BookState` 与 `PageIndex` 彻底解耦：索引随时可清空或损坏重建而不丢失用户阅读进度。

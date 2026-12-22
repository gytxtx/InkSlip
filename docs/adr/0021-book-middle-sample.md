---
status: accepted
---

# 补充书籍中段采样

[ADR-0021](README.md) | [架构蓝图](../architecture-v2.md)

## 决策

修订 [ADR-0017](0017-book-identity-and-cache-invalidation.md)。长度大于 512 B 的文件增加居中 256 B 的独立 FNV-1a 校验值，纳入内容键、BookState 和 PageIndex 的 v4 记录。任一样本短读均拒绝建档。旧版记录不迁移。

## 备选方案

全文件校验能识别更多改动，但需要扫描整本书。深度扫描应在将来有明确需求时分片实现。

## 影响

最多三个采样窗口，共 768 B。[当前实现](../../firmware/lib/reader/book_state.cpp)以 64 B 分块读取每个窗口。至多 768 B 的文件样本覆盖全部内容，更长文件仍有未采样区域。采样和 32 位散列都可能碰撞，不用于认证。移动不改变身份。

---
status: accepted
---

# 薄层 IDocument 格式抽象与嵌入式内存安全铁律

[ADR-0011](README.md) | [架构蓝图](../architecture-v2.md)

## 决策

阅读管线引入薄层 `IDocument` 接口（首期实现 `TxtDocument`，为后续原生 GBK / Markdown / EPUB 预留扩展接口），并与排版层、缓存索引、持久化状态解耦。同时确立三条底层内存与总线铁律：总线仲裁必须通过 RAII `BusGuard` 获取释放；禁止在 ESP8266 的 4 KB 栈上分配超过 256 B 的局部缓冲（配置读写改为流式）；所有大型静态缓冲结构必须保持零初始化落入 `.bss`，禁止因非零默认字段或非必要虚表掉入 `.data` 浪费 Flash。

## 备选方案

- **阅读器直接绑定 TXT 字节流，暂不做格式抽象**：短期略省一层薄接口，但未来在 ESP32 上引入 EPUB 或 Markdown 时必须重写阅读引擎边界。

## 影响

- 消除 v0.1 中 `ConfigStore` 1,280 B 栈缓冲溢出风险与 6.7 KB `.data` 隐性 Flash 浪费。
- 任意早期返回路径都无法导致 ESP8266 共享 `GPIO0`/`GPIO5`/`GPIO12`/`GPIO13`/`GPIO14` 锁死。

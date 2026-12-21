---
status: accepted
---

# 单源声明式 Schema 驱动配置与规整化 REST API

不承担 v0.1 配置与接口的向后兼容包袱；引入单一声明式配置 Schema（构建期自动生成 C++ 配置结构/校验表与 TypeScript 类型/表单规则），并将原 2,360 行 `WebTransferService` 拆分为网络/鉴权传输层与资源化 REST 控制器，Web 端继续保持离线单文件 Preact SPA 并按新契约重构。

## Considered Options

- **保持 v0.1 兼容性与手工双端对齐**：需持续在固件、前端 API、Vite Mock 与校验脚本 4 处镜像维护历史字段与 28 个重叠端点，长期拖慢迭代。

## Consequences

- 彻底消除 C++ 与 TypeScript 间的配置字段命名、极性（如 `showStatusBar` vs `hideStatusBar`）及范围校验漂移。
- 旧版配置备份与 v0.1 网页客户端不再与 v2 固件互通；文档与发版说明需明确标注破坏性升级。

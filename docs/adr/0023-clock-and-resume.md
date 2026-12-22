---
status: accepted
---

# 桌面时钟与上次功能恢复

[ADR-0023](README.md) | [架构蓝图](../architecture-v2.md)

## 决策

- RTC 和软件时钟沿用 UTC，运行时从 2020 年计秒，SNTP 和 HTTP 边界使用 Unix 秒。设备手调明确输入 UTC，避免夏令时回拨时同一个本地时刻有两个解释。仅显示层应用固定偏移、上海或柏林规则。柏林按[欧盟夏令时指令](https://eur-lex.europa.eu/legal-content/EN/TXT/?uri=CELEX%3A32000L0084)计算三月和十月最后一个周日的 01:00 UTC。省去时区数据库，法规变更需更新固件。
- SNTP 由用户开启，只借用 TransferMode 的 STA 连接，有界等待一次同步，在主循环写 RTC。退出时停止客户端，手动校时优先。时钟界面不自行开启无线电。
- “上次功能”只记 Reader、Files、Clock、Weather。设置和首页是导航入口，TransferMode 需要显式启动。只在选择该模式时记录。稳定停留后合并写入，正常休眠前补存，快速断电可能回到前一次记录。Reader 只通过既有 BookIdentity 与 BookState 恢复，缺书或能力不足回首页。
- 章节表维持 64 项，超出时标注截断。未命中 PageIndex 的跳转按 Tick 单页推进，期间不提前修改 BookState，取消后保留原位置。禁止为了跳页扩张 WorkArena。

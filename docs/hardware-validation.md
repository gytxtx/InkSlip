# InkSlip v2 实机硬件验证方案（PENDING HARDWARE VALIDATION）

> 本文件记录无法通过 `native_test` 或 `native_sim` 替代的真实硬件验证步骤与观测指标。  
> **规则**：模拟器与主机单元测试通过**不得**等同于实机通过；所有硬件项在真机完成实测并记录实测值前，统一标记为 `PENDING HARDWARE VALIDATION`。

---

## 1. 目标验证硬件

- **主验证目标**：2.9 寸 ESP8266（ESP-12E, 4 MB Flash / 80 KB DRAM, GDEM029A01 / IL3820 面板），覆盖 **V2.3x（GPIO5 共享右键/SD_CS）** 与 **V2.41+（GPIO3 独立右键）** 两代板型。
- **串口监控**：`74880 baud`（TX-only 模式，保留 GPIO3 供 V2.41+ 右键）。

---

## 2. 分阶段实机检查清单

### M2.1 — 最小运行、显示、按键与总线仲裁

| 编号 | 验证项 | 操作步骤 | 预期结果与观测指标 | 状态 |
|---|---|---|---|---|
| HW-01 | 自研 `PanelIl3820` 冷启全刷与灰边抑制 | 烧录 `esp8266` 固件并上电冷启，目视首页与边框 | 首页网格清晰无残影，四边无灰边（`0x3C=0x33` 生效），全刷耗时 <= 2.5 s | `PENDING HARDWARE VALIDATION` |
| HW-02 | 横竖屏映射与 8 px 对齐局刷 | 首页短按切换焦点；进入设置切换横/竖屏方向 | 焦点切换仅局部闪烁、无错位/鬼影；双 RAM 同步正常；180°/270° 方向无镜像倒置 | `PENDING HARDWARE VALIDATION` |
| HW-03 | `BusGuard` 共享引脚防短地与右键探测 | 在 V2.3x 与 V2.41+ 板型上于刷屏、读卡与空闲期按住中键/右键 | 自动探测正确识别 GPIO3 / GPIO5；读卡期间按住 V2.3x 右键无芯片复位或拉低异常；退出后所有引脚恢复 `kIdle` | `PENDING HARDWARE VALIDATION` |
| HW-04 | 启动与空闲态内存水位基线 | 启动后与空闲 60 s 后分别读取 `DiagnosticsSnapshot`（`freeHeapBytes`、`largestFreeBlockBytes`、`stackHeadroomBytes`） | 记录实测空闲堆、最大连续块与 4 KB 栈余量，作为后续运行期安全阈值依据 | `PENDING HARDWARE VALIDATION` |

### M2.2 — 阅读、存储、外置字库与深睡闭环

| 编号 | 验证项 | 操作步骤 | 预期结果与观测指标 | 状态 |
|---|---|---|---|---|
| HW-05 | MicroSD 阶梯降频与热拔恢复 | 插入含长文本（> 1 MB UTF-8 & UTF-16LE）的 MicroSD，开书翻页后在阅读中途拔出 SD 卡 | 4M/1M/400k + `CMD16` 正常挂载；拔卡后翻页显示可恢复错误提示且 `Back`/`Home` 仍可操作，不触发 WDT 复位 | `PENDING HARDWARE VALIDATION` |
| HW-06 | 空机 `Emergency Font` 引导与外置字库切换 | 擦除 `/usr/fonts/` 后启动；随后放入 `fusion12.rfnt` | 空机状态下菜单、提示与设置完全可读；放入外置字库后正文 CJK 正常排版且无明显卡顿 | `PENDING HARDWARE VALIDATION` |
| HW-07 | RTC / SHT30 / 电池 ADC 采样 | 观察时钟页时间、温湿度与系统栏电量，持续运行 10 分钟 | BL8025T/RX8025T `0xD7` UTC 读写一致；SHT30 CRC 校验通过；电池滤波读数稳定 | `PENDING HARDWARE VALIDATION` |
| HW-08 | 深睡收尾与无 RAM 依赖唤醒 | 阅读中途翻至第 N 页，手动触发休眠后按键唤醒 | 休眠前展示配置 `StandbyScreen` 且面板进入 `hibernate()`；唤醒后 `ResetReason == kDeepSleepWake`，自动从 LittleFS 恢复相同书籍与字节偏移；记录深睡静态电流（目标 uA 级） | `PENDING HARDWARE VALIDATION` |
| HW-09 | 阅读期堆/栈水位观测 | 连续翻页 50 次 + 后台协作章节扫描 + 打开菜单浮层 | 记录 `minFreeHeapBytes`、`largestFreeBlockBytes` 与 `stackHeadroomBytes`，确认无堆泄漏与栈告警 | `PENDING HARDWARE VALIDATION` |

### M3 — 传书模式、离线字库恢复与 OTA

| 编号 | 验证项 | 操作步骤 | 预期结果与观测指标 | 状态 |
|---|---|---|---|---|
| HW-10 | `TransferMode` 堆峰值与 Wi-Fi/HTTP 并发 | 从阅读页进入 `TransferMode`（AP 与 STA），经 Web 管理台上传书籍与 `.rfnt` | 进入前 `BookState` 正确落盘并释放 `ReaderWorkspace`；记录传书期最低 `freeHeapBytes` 与 `largestFreeBlockBytes` | `PENDING HARDWARE VALIDATION` |
| HW-11 | 离线字库恢复与中断回退 | 模拟上传损坏 `.rfnt` 或中途断链，随后上传完整 `fusion12.rfnt` | 损坏上传被 `ResourcePackageValidator` 拒绝且不影响已有字库/应急字库；正常上传原子激活 | `PENDING HARDWARE VALIDATION` |
| HW-12 | HTTP OTA 升级 | 经 `POST /api/ota` 上传新固件并自动重启 | 写入校验成功重启，配置与 `/var/state/` 阅读状态完好保留 | `PENDING HARDWARE VALIDATION` |

### M4 — 长时间稳定性与跨平台回归

| 编号 | 验证项 | 操作步骤 | 预期结果与观测指标 | 状态 |
|---|---|---|---|---|
| HW-13 | 长时间稳定性测试 | 连续阅读/翻页/休眠唤醒/传书循环 >= 24 小时 | `commandQueueOverflows == 0`、`panelFailures == 0`、无 WDT/异常复位、堆碎片稳定 | `PENDING HARDWARE VALIDATION` |

---

## 3. 实测记录表（待上板填写）

| 阶段 | 构建 Commit | `freeHeapBytes` (B) | `largestFreeBlockBytes` (B) | `minFreeHeapBytes` (B) | `stackHeadroomBytes` (B) | 备注 |
|---|---|---|---|---|---|---|
| `Boot` | _TBD_ | _TBD_ | _TBD_ | _TBD_ | _TBD_ | `PENDING HARDWARE VALIDATION` |
| `Idle` | _TBD_ | _TBD_ | _TBD_ | _TBD_ | _TBD_ | `PENDING HARDWARE VALIDATION` |
| `Reading` | _TBD_ | _TBD_ | _TBD_ | _TBD_ | _TBD_ | `PENDING HARDWARE VALIDATION` |
| `Files` | _TBD_ | _TBD_ | _TBD_ | _TBD_ | _TBD_ | `PENDING HARDWARE VALIDATION` |
| `Transfer` | _TBD_ | _TBD_ | _TBD_ | _TBD_ | _TBD_ | `PENDING HARDWARE VALIDATION` |
| `Ota` | _TBD_ | _TBD_ | _TBD_ | _TBD_ | _TBD_ | `PENDING HARDWARE VALIDATION` |

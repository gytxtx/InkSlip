# InkSlip v2 实机硬件验证方案与单板记录

> 本文件记录无法通过 `native_test` 或 `native_sim` 替代的真实硬件验证步骤与观测指标。  
> **规则**：模拟器与主机单元测试通过**不得**等同于实机通过；所有硬件项在真机完成实测并记录实测值前，统一标记为 `PENDING HARDWARE VALIDATION`。

---

## 1. 目标验证硬件

- **主验证目标**：2.9 寸 ESP8266（ESP-12E, 4 MB Flash / 80 KB DRAM, GDEM029A01 / IL3820 面板），覆盖 **V2.3x（GPIO5 共享右键/SD_CS）** 与 **V2.41+（GPIO3 独立右键）** 两代板型。
- **串口监控**：`74880 baud`（TX-only 模式，保留 GPIO3 供 V2.41+ 右键）。

---

## 2. 分阶段实机检查清单

下表是完整验收要求。单板已测子项和限制详见第 3 节。

### M2.1 — 最小运行、显示、按键与总线仲裁

| 编号 | 验证项 | 操作步骤 | 预期结果与观测指标 | 状态 |
|---|---|---|---|---|
| HW-01 | 自研 `PanelIl3820` 冷启全刷与灰边抑制 | 烧录 `esp8266` 固件并上电冷启，目视首页与边框 | 首页网格清晰无残影，四边无灰边（`0x3C=0x33` 生效），全刷耗时 <= 2.5 s | `PENDING HARDWARE VALIDATION` |
| HW-02 | 横竖屏映射与 8 px 对齐局刷 | 首页短按切换焦点；进入设置切换横/竖屏方向 | 焦点切换仅局部闪烁、无错位/鬼影；双 RAM 同步正常；180°/270° 方向无镜像倒置 | `PENDING HARDWARE VALIDATION` |
| HW-03 | `BusGuard` 共享引脚防短地与右键探测 | 在 V2.3x 与 V2.41+ 板型上于刷屏、读卡与空闲期按住中键/右键 | 自动探测正确识别 GPIO3 / GPIO5；读卡期间按住 V2.3x 右键无芯片复位或拉低异常；退出后所有引脚恢复 `kIdle` | `PENDING HARDWARE VALIDATION` |
| HW-04 | 启动与空闲态内存水位基线 | 启动后与空闲 60 s 后分别读取 `DiagnosticsSnapshot`（`freeHeapBytes`、`largestFreeBlockBytes`、`stackHeadroomBytes`） | 记录实测空闲堆、最大连续块与 4 KB 栈余量，作为后续运行期安全阈值依据 | `PASS` 单板 |

### M2.2 — 阅读、存储、外置字库与深睡闭环

| 编号 | 验证项 | 操作步骤 | 预期结果与观测指标 | 状态 |
|---|---|---|---|---|
| HW-05 | MicroSD 阶梯降频与热拔恢复 | 插入含长文本（> 1 MB UTF-8 & UTF-16LE）的 MicroSD，开书翻页后在阅读中途拔出 SD 卡 | 4M/1M/400k + `CMD16` 正常挂载；拔卡后翻页显示可恢复错误提示且 `Back`/`Home` 仍可操作，不触发 WDT 复位 | `PASS` 单板（4 MHz UTF-8 与热拔；UTF-16LE 待补测） |
| HW-06 | 空机 `Emergency Font` 引导与外置字库切换 | 擦除 `/usr/fonts/` 后启动；随后放入 `fusion12.rfnt` | 空机状态下菜单、提示与设置完全可读；放入外置字库后正文 CJK 正常排版且无明显卡顿 | `PENDING HARDWARE VALIDATION` |
| HW-07 | RTC / SHT30 / 电池 ADC 采样 | 观察时钟页时间、温湿度与系统栏电量，持续运行 10 分钟 | BL8025T/RX8025T `0xD7` UTC 读写一致；SHT30 CRC 校验通过；电池滤波读数稳定 | `PENDING HARDWARE VALIDATION` |
| HW-08 | 深睡收尾与无 RAM 依赖唤醒 | 阅读中途翻至第 N 页，手动触发休眠后按键唤醒 | 休眠前展示配置 `StandbyScreen` 且面板进入 `hibernate()`；定时深睡（`GPIO16 -> EXT_RSTB`）唤醒后 `ResetReason == kDeepSleepWake`，甘草 015-03-A7-OTA 实机左键接 `CH_PD` 报 `kPowerOn` 并从 LittleFS 无 RAM 依赖恢复；记录深睡静态电流（目标 uA 级） | `PASS` 唤醒路径（静态电流待测） |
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

## 3. 单板实测与回归基线

2026-12-21，甘草 015-03-A7-OTA，ESP8266EX，26 MHz，4 MiB DIO 80 MHz，USB 供电，右键探测为 GPIO3，用户确认卡槽为空。仅此板。序列号、MAC、整片备份和串口原文保留在本机忽略目录。布局、维护命令和恢复说明见[部署指南](deployment.md)。

### 构建与存储

以下为同机、同一 PlatformIO Release 环境的字节数。起点 `c3989ec` 没有在设备上跑过，原设备是另一个固件。Flash 使用量取 PlatformIO，预算工具按含 eboot 的 BIN 计。IRAM 单列可执行部分，另有 32 KiB 缓存。静态 RAM 按 PIO 口径，不计 56 B 的 `.noinit`。

| 项目 | 起点 | 本轮 Release | 变化 |
|---|---:|---:|---:|
| Flash 使用量 | 424575 | 433299 | +8724 |
| BIN | 428720 | 437456 | +8736 |
| .text + .text1 + .irom0.text | 416695 | 425791 | +9096 |
| .text / .text1 | 230 / 28461 | 230 / 28473 | 0 / +12 |
| .irom0.text | 388004 | 397088 | +9084 |
| IRAM / 32768 | 28691 | 28703 | +12 |
| .rodata | 5328 | 5800 | +472 |
| .data | 2552 | 1708 | -844 |
| .bss | 42472 | 43688 | +1216 |
| 静态 RAM | 50352 | 51196 | +844 |

保持 678900 B BIN、53248 B 静态 RAM 门槛，静态 RAM 预算还剩 2052 B。常驻 Launcher、Files、Reader 共 872 B 改为在 .bss 中构造，gRuntime 11144 B、gFb 4736 B 也在 .bss。工具链告警来自 Core 的未使用 LittleFS 函数和 elf2bin.py 转义序列。

- PASS 双读整片、逐字节一致、SHA-256 一致。擦前复核目标和芯片全片摘要。下载 stub 中擦除后先核对全 0xFF 的 4 MiB MD5，再写入固件及 LittleFS，两个地址均通过 esptool verify-flash。
- PASS 首次启动 ROM (3,7)，SDK power_on，RF 校准扇区 1020。创建默认配置与十个目录，字库 890347 B、样书 2550 B。普通升级保留 LittleFS，后续启动 `new=0 config=1`。未观察到异常或看门狗复位。
- 旧系统整片恢复仅验证输入和恢复流程，未实际覆写回滚。配置使用独立临时文件和已校验备份。RecordStore 先把主文件移至 .old，新文件发布成功才轮换 .bak，断电后读取时可回退到 .old 和 .bak。

### 运行期测量

串口 74880。堆与栈为 B。min 为采样最低空闲堆，stack 为 ESP8266 延续栈的历史剩余水位。采样无法捕获每个瞬时分配。首个全擦探针、改进探针、普通固件分别记录，不能将跨构建的数据当作同一时序。

| 构建与阶段 | heap | min | block | 碎片 | stack |
|---|---:|---:|---:|---:|---:|
| 探针 438128 B 启动 | 28456 | 28456 | 28456 | 0% | 1472 |
| 探针开书、翻三页 | 28456 | 28456 | 28456 | 0% | 928 |
| 探针开启 STA | 28088 | 未单独记录 | 26896 | 5% | 624 |
| 探针休眠前 | 27488 | 27488 | 26984 | 2% | 624 |
| 按唤醒或复位键后启动 | 28456 | 28456 | 28456 | 0% | 1760 |
| 普通版 437296 B 启动、首页 | 28400 | 28400 | 28400 | 0% | 2000 |
| 普通版开书，全刷中 heap 28096 | 28400 | 28096 | 28400 | 0% | 1136 |
| 普通版翻页、回首页、空闲至 95.7 s | 28400 | 28096 | 28400 | 0% | 880 |
| 恢复修复版 437456 B 启动、空闲 52.7 s | 28384 | 28384 | 28384 | 0% | 2000 |
| 同版完全断电后重开书，31.6–61.7 s | 28384 | 28080 | 28384 | 0% | 1024 |

最终固件 `2a977d2`，BIN SHA-256 `3cabc7e61b7d1fe9d882d1b2b858f2dea1a47d490abe4b9b05e09987268d9570`。首次安装的资源镜像 SHA-256 `5101d60b1382433d9916e6ebbf1f2293948c400269452a5e1ce7b838969fb1d1`。最后一次写入只覆盖 0 至 0x06AFFF，读回比对通过。ROM (3,6)，SDK power_on，启动采样 174 ms，首页完成 2052 ms。以下时延从 MCU 启动计时，不含烧录和主机枚举时间。

用户确认完全断电再上电后可继续阅读。USB 断开时监视器终止，重新枚举后从 31.6 s 开始收到阅读阶段日志，未捕获这次冷启动的 ROM 行。此轮 2 次全刷、11 次局刷，面板失败、超时和命令溢出均为零。循环主体峰值 1877 ms，任务峰值 6142 µs，空闲等待 80 MHz。

### 本轮硬件矩阵与限制

| 项目 | 状态 | 观察 |
|---|---|---|
| HW-01、02 面板和 BUSY | PASS 基本操作 | 最终版首刷 1762 ms，BUSY 1714 ms。前一普通版翻页 468–469 ms，BUSY 420–421 ms。用户确认方向、文字和翻页。未验证全部旋转角度、边框与长期残影 |
| HW-03 按键 | PASS 本板 | 中键和右键短长按、开书、前后翻页、返回首页正常，GPIO3。未测试 GPIO5 版或高频按键 |
| HW-04、09 内存和时延 | PASS 短测 | 见上表。首个探针栈仅余 176 B，缩减排版和路径栈、复用单循环字体句柄后有改善。未做实机连续 50 页 |
| HW-05 microSD | BLOCKED | 空槽探测由 9031 ms 降至 43 ms。无插卡大文件、拔卡、降频和真实 SPI 竞争数据。sdReadMaxUs=0 表示无样本 |
| HW-06 LittleFS | PASS 已安装资源 | 字库和样书可读，配置、进度跨重启。无字库回退仅主机测试 |
| HW-07 RTC、SHT30、ADC | PASS 读取 | rtc=1、indoor=1。USB 供电期间 ADC 换算约 4305–4385 mV，超过电量映射上限 4150 mV，不能据此判断电池真实电压或电量。待仪表校准和长时观测 |
| HW-08 待机、重新开书 | PASS 可见行为，FAIL 指定复位原因 | 探针进入待机，用户按键后看到首页、书页。ROM cause 1，SDK power_on，未得到 deep_sleep_wake。探针主动重开上次保存的 1238 字节位置，未证明常规深睡自动恢复。休眠电流、外设电源轨未测 |
| HW-10 至 12 | BLOCKED | 仅探针短暂使能 STA，未关联路由器。HTTP、上传、联网 OTA 未实现，仅校验 OTA 空间 |
| HW-13 | NOT TESTED | 未运行 24 h、真实断电写入中断或满负载网络测试 |

普通版 437296 B 在空闲等待时测到 80 MHz，动作时 160 MHz。Core 3.1.2 的 preloop_update_frequency 每轮恢复编译频率，低频设置需在外设操作完成后每次等待前执行。观察到 3 次全刷、8 次局刷、0 个面板失败或超时。循环主体最大 1873 ms，含同步 BUSY 等待，不含末尾休眠。任务调度最大 6087 µs。同步刷屏仍会推迟输入。WorkArena 已构造对象峰值 8368 B，CommandQueue 峰值 1/8，溢出 0。输入事件直接分发，没有另一个事件队列。

在相同样书、无 SD、无线关闭的台架复测时，以 27 KiB 空闲堆、26 KiB 最大块、768 B 栈余量作为初步排查线，任一低于该值或随循环持续下降即调查。依据为上表普通版读数向下留有采样波动，非最坏情况保证。探针 STA 的栈已低于该线，M3 前需继续压栈，另测关联、HTTP 与 OTA。先前静态门禁不变。

### 补充验证：microSD、深睡复位根因、栈余量与非阻塞 BUSY（同板续测）

在同一块甘草 015-03-A7-OTA 单板上插入 microSD 卡并升级至非阻塞 `PanelIl3820` + 栈优化 Release 固件（BIN **438,784 B**，SHA-256 `525c316363295b14039507c4bd9adca3ce295d0770d2937c6e0c8f56cc4b77dc`，静态 RAM **51,236 B**，IRAM **28,703 B**，`.data` **1,708 B**，OTA 候选空间 **1,654,784 B**）：

1. **microSD 实机读写与热拔恢复（HW-05）**
   - 挂载：`sd=1 sdHz=4000000`，冷启 133 ms、热启 7–15 ms，直接命中 4 MHz 最高档位。
   - 只读读取：检测到 23 本 TXT（最大 18,778,402 B）；对 18.78 MB 文件头/中/尾各 256 B 只读测速为 22.7 ms / 46.4 ms / 73.3 ms。
   - 实机阅读与热拔：用户在 `Files -> /mnt/sd` 打开 UTF-8 书籍正常排版与连续翻页（非 UTF-8 编码书籍按设计触发编码提示；阅读单次 `sdReadMaxUs=40,855 µs`，协作章节扫描峰值 `taskMaxUs=70,783 µs`）。阅读中途直接拔卡后翻页，`VfsSd` 经非破坏性 `CMD13` 判定卡离线并立即卸载，屏幕显示 `Read error - storage unavailable`，按右键长按正常退回，全程 0 超时、0 WDT 复位。
2. **深睡唤醒 `power_on` 硬件根因确认（HW-08）**
   - 诊断探针实测三种复位并校验 `ESP.rtcUserMemoryRead/Write` 魔数留存：
     - `ESP.restart()`：`sdk=4 (software_reset)`，RTC User Memory 保留。
     - 3 秒定时深睡 `ESP.deepSleep(3000000ULL)`：设备自动唤醒，ROM `rst cause:2, boot mode:(3,6)`，`sdk=5 (deep_sleep_wake)`，`rom=2`，RTC User Memory 保留。证明 `GPIO16` 与 `EXT_RSTB` 在该板物理连通。
     - CH340 RTS 自动复位与人工按左键（清醒态与深睡态均实测）：ROM `rst cause:1`，`sdk=0 (power_on)`，`rom=1`，RTC User Memory 被清空。
   - **结论**：015-03-A7-OTA 的物理左键与 CH340 RTS 接入 `CH_PD / CHIP_EN`（芯片使能脚），按下左键会彻底断电复位包括 RTC 域在内的整颗芯片，因此芯片硬件必然报告 `power_on`；ADR-0019 的“无 RAM/RTC 依赖、统一经 LittleFS 重建状态”是该板唯一可靠的唤醒恢复路径。深睡静态电流仍待仪表测量。
3. **栈余量优化与 Wi-Fi 隔离实测**
   - 通过 `-fstack-usage` 与 `ESP.resetFreeContStack()` 发现此前探针 `stack=624 B` 实际来自 `goHome -> persistProgress -> BookRepository::saveBookState -> VfsRecordStore::replace -> MountTable::rename/resolve` 的多层 160 B 路径栈缓冲叠加（以及 `renderStandbyScreen` 992 B 栈帧），而非 Wi-Fi 自身。
   - 优化 `MountTable::resolve` 原地规整（-160 B/调用）、收紧 `VfsRecordStore`（`primary_[80]`）与 `BookRepository` 路径缓冲、`computeBookIdentity` 64 B 流式分块校验、`ConfigStore::save` 与 `renderStandbyScreen` 拆分栈帧，并将 `onEnterTransfer` 网络启动延迟到 `loop()` 顶层执行。
   - 实机复测结果：
     - 普通启动/空闲：`stack=2,000 B`，`heap=28,344 B`（碎片 0%）。
     - 浏览 `/mnt/sd`：`stack=1,808 B`。
     - 打开并阅读 SD 书籍：`stack=1,344 B`；连续翻页触发第 5 页 `BookState` LittleFS 落盘后最低 **`stack=864 B`**（较前次 `624 B` 提升 **+240 B**，高于 768 B 排查线）。
     - 顶层隔离 Wi-Fi 实测：`WiFi.mode(WIFI_STA)` 余量 **`3,072 B`**（`heap=27,944 B`，最大块 `26,752 B`）；隐藏 WPA2 `WiFi.softAP` 余量 **`2,000 B`**（`heap=26,344 B`，最大块 `25,872 B`，碎片 2%）。
4. **非阻塞屏幕 BUSY（`PanelIl3820` + `Compositor`）**
   - `PanelIl3820::flush()` 在发出 `0x20` 激活命令后立即释放 `BusGuard(kSpiEpd)`，使 `GPIO0`（中键）立刻恢复 `INPUT_PULLUP`；`Compositor::commit()` 轮询 `pollComplete()` 完成第二 RAM 同步与超时脏区回滚。
   - 实机复测：启动进主循环由 `2,052 ms` 降至 **`284 ms`**；启动与空闲期 `loopMaxMs` 由 `1,877 ms` 降至 **`36 ms`**（52× 下降）；浏览 `/mnt/sd` 期间 `loopMaxMs=80–164 ms`；SD 开书（含三段指纹校验、配置保存与首屏排版）`loopMaxMs=971 ms`（此前探针为 `3,642 ms`）。本轮连续执行 **6 次全刷、32 次局刷，0 次超时、0 次失败、0 次队列溢出**。

### 主机和模拟验证

- PASS 原生增至 **43/43 项**（新增 `test_async_panel_busy_completion_and_timeout_recovery`，覆盖异步 `isBusy`/`pollComplete` 帧缓冲所有权保护、无新脏区时完成轮询与异步 BUSY 超时脏区恢复）。
- PASS 双分辨率（`296×128` 与 `400×300`）各 7 个界面及局部脏区、Schema 一致性、工具测试 2 项、四个芯片目标（`esp8266` / `esp32` / `esp32c3` / `esp32s3`）Release 构建与预算检查。ESP32 系列仅编译。
- NOT TESTED Web 缺少 test 和 build:fw 脚本及可验收的单文件包。无 24 小时长期堆追踪、无仪表深睡电流与电池 ADC 校准。

## 外设驱动修复后的复测

在仓库根目录运行 `python tools/test_drivers.py`，用主机 C++17 编译器、模拟 GPIO、SPI、Wire 和文件系统执行 ESP8266 驱动。板上测试前先备份测试卡，使用可丢弃的样本。下表各项均为 `PENDING HARDWARE VALIDATION`。

| 编号 | 操作 | 预期结果 |
|---|---|---|
| HW-02 | 横竖屏各显示四个不同的角标，切换方向，执行局刷和全刷 | 竖屏 180°、横屏 270°，无镜像或新旧帧错位 |
| HW-03 | 分别在两代板型自动识别时注入短于 25 ms 的脉冲，再按住实际右键 | 毛刺和两脚同时为低时不锁定。持续单键低电平后正确识别，旧板共享 GPIO5 空闲为上拉输入 |
| HW-05、10 | 传书时读中拔卡、覆盖上传时取消、模拟卡满和 GPIO5 占用，再次上传 | 下载截断、上传失败均不误报成功，原文件可用。释放总线后清理临时文件；如已转只读，下一次传书或关机收尾再清理。测收尾时最小空闲堆、最大块与栈余量 |
| HW-07 | 发送 Unix 秒校时并读回，跨 UTC 午夜后重启。断开 RTC 备用电源后重新校时。Wi-Fi 开关两种情况下用仪表对照 ADC | 周位与 UTC 日期一致，掉电数据被拒绝，重新校时后秒递增。记录 3.30 V 附近电压误差 |
| HW-08 | 按住共享键或使 BUSY 超时，触发普通休眠与 StorageClear，解除故障后重试 | 失败时能继续操作且阅读位置不变。重试成功时抓到 BUSY 低后发出的 `0x10 0x01`，分别记录有卡、无卡静态电流。低电量紧急路径在有限等待后仍进入深睡 |

MicroSD 覆盖上传需要容纳新旧文件。FAT 上的两次改名无法保证断电原子性。若异常中断，先核对原路径与同名 `.old` 备份，保留完好副本，再处理残留的 `.part`；驱动不会覆盖已存在的辅助文件。

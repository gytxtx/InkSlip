# ESP8266 部署与恢复

[项目首页](../README.md) | [开发与验证](development.md) | [设备使用](user-guide.md) | [实机验证](hardware-validation.md)

适用甘草方案 015-03-A7-OTA、ESP8266EX、26 MHz 晶振、4 MiB SPI Flash，当前 [device.py](../tools/device.py) 只接受实测 JEDEC `20 40 16`。板上结果见[实机验证](hardware-validation.md)，布局决策见 [ADR-0020](adr/0020-esp8266-flash-and-recovery.md)。

## 先选择操作

| 目标 | 命令动作 | 会被覆盖的内容 |
| --- | --- | --- |
| 验证构建、打包资源 | `images` | 本机构建目录内的资源镜像与摘要，不连接设备 |
| 同布局 v2 升级 | `flash` | 应用镜像覆盖的扇区，保留 LittleFS |
| 重装指定资源 / 重建标准资源 | `upload-filesystem` / `factory-reset` | 整个 LittleFS，包括配置、进度、内部书籍和用户字库 |
| 首次完整安装或从旧布局迁入 | `deploy` | 先擦除整片，再写程序与资源。旧配置和阅读记录不会自动迁移 |
| 恢复原机完整备份 | `restore` | 全部 4 MiB，包括系统参数和预留区 |

**先备份，再选一项执行。** `erase` 是单独的维修操作，完整安装已包含擦除。ESP8266 的 [OTA 平台实现](../firmware/src/platform/platform_esp8266.cpp) 当前禁用，升级用串口。不要对 ESP32 目标使用本页的工具和偏移。

## Flash 地址

以下均为物理字节偏移，End 包含最后一个字节。表中应用边界以历史 438,784 B 版本为例，其他版本根据 BIN 长度按 4 KiB 向上取整。通过 `xtensa-lx106-elf-nm` 核对链接结果，文件系统符号地址减去 `0x40200000` 即物理偏移。旧机备份的 eboot 长度字段为 999,376 B，旧 LittleFS 两个超级块均声明 253 × 8192 B。仓库起点已选标准 `eagle.flash.4m2m.ld`，全量重装沿用该布局。未迁入旧内部数据。

| Region | Start | End | Size | Purpose |
| --- | --- | --- | ---: | --- |
| eboot | 0x000000 | 0x000FFF | 4 KiB | 随 firmware.bin 一起写入 |
| 应用及尾部扇区填充 | 0x001000 | 0x06BFFF | 428 KiB | 实际边界取决于当次 BIN |
| 空闲与 OTA 候选区 | 0x06C000 | 0x1FFFFF | 1,616 KiB | 应用增长会压缩此区，候选镜像从高地址向下安排 |
| LittleFS | 0x200000 | 0x3F9FFF | 2,024 KiB | 253 × 8 KiB，页 256 B |
| 对齐保留 | 0x3FA000 | 0x3FAFFF | 4 KiB | 不分配 |
| EEPROM 预留 | 0x3FB000 | 0x3FBFFF | 4 KiB | 应用不读写 |
| RF 校准 | 0x3FC000 | 0x3FCFFF | 4 KiB | SDK 第 1020 扇区 |
| SDK 系统参数 | 0x3FD000 | 0x3FFFFF | 12 KiB | SDK 管理，包括 Wi-Fi 参数 |

总计 4,096 KiB，逐区相接、无重叠，起点均为 4 KiB 倍数。整片擦除与整片恢复影响全部扇区，普通升级仅写 BIN 覆盖的扇区。`_FS_end=0x405FA000` 是排他上界。ESP8266 不使用 ESP32 分区表。

Arduino Core 3.1.2 的 `Updater.cpp` 将镜像按 4096 B 向上取整。暂存起点为 `0x200000 - align4k(候选长度)`，不得低于 `align4k(当前长度)`。历史 438,784 B 版本实机 `ESP.getFreeSketchSpace()` 报告 1,654,784 B。两份 1,044,464 B 的 BIN 对齐后各占 255 扇区，合计 510 扇区，仍余 2 扇区。该值是项目采用的保守单镜像上限，实际还需 ELF 各段可链接、BIN 校验和 678,900 B 预算合格。链接脚本的 IROM 起点是 `0x40201010`，长度 `0xFEFF0`。不能把暂存区大小直接当作可执行程序上限。更新由 eboot 在重启时复制，未提供 A/B 回滚。参考 [Core OTA 文档](https://arduino-esp8266.readthedocs.io/en/3.1.2/ota_updates/readme.html) 与 [文件系统说明](https://arduino-esp8266.readthedocs.io/en/3.1.2/filesystem.html)。

内部 `/etc/config.cfg` 及备份、`/var/state/books` 和 `/var/cache/idx` 分开管理。`/usr/fonts/fusion12.rfnt` 为唯一默认完整字库，`/books/welcome.txt` 为公开测试文本。`/books`、`/fonts` 供用户使用，大书和附加字体优先放在只读的 `/mnt/mmcblk0pN` MicroSD 分区。日志与诊断驻 RAM，串口可采集，未预留崩溃专用区。传书模式提供 [HTTP API](api.md) 与内嵌的离线 Web 控制台。

## 构建与打包

先按[开发与验证](development.md)准备 Python、PlatformIO 和 Pillow。串口操作需 esptool 5.x 与 pyserial。以下命令在仓库根目录的 PowerShell 7 中运行，只生成和检查本机文件。

```powershell
python -m pip install "esptool>=5,<6" pyserial
python tools/test_device.py
Push-Location firmware
python -m platformio run -e esp8266
Pop-Location
python tools/check_budget.py esp8266 --check --top 10
python tools/device.py images
```

确认每一步都成功。工具默认在用户目录下的 `.platformio/packages` 查找 Xtensa 工具链、Arduino Core 和 `tool-mklittlefs`。可通过 `PLATFORMIO_PACKAGES_DIR` 指定其他位置。缺少 `mklittlefs` 时，在 `firmware/` 运行 `python -m platformio pkg install -e esp8266 --tool "platformio/tool-mklittlefs" --no-save` 后重新打包。请使用可信的本机构建和受保护的备份目录，工具不验证第三方发布者签名。

`images` 读取链接符号、验证 BIN 的头和 eboot CRC，重新生成完整字库，用 mklittlefs 打包并解包逐文件比较。`littlefs.bin` 和 `littlefs.sha256` 位于 `firmware/.pio/build/esp8266`，重新打包的时间戳可能不同。

独立的短测只用于全新台架，可临时设置 `$env:PLATFORMIO_BUILD_FLAGS='-DINKSLIP_BRINGUP=1'` 后重建。[当前探针](../firmware/src/platform/bringup_esp8266.h)会自动开样书，发送两次下页动作后回首页，分别测量 STA 和隐藏 AP，再关闭网络并打印汇总。它不会主动触发深睡。测试后用 `Remove-Item Env:PLATFORMIO_BUILD_FLAGS` 撤销该临时变量并重新构建和烧录普通固件。

## 识别设备和备份

先关闭串口监视器，确认目标 USB 串口。识别、备份和擦除结束时保持下载状态，写入成功后硬复位并监视 74880 波特率 TX 输出。不要逐行执行下面的全部维护命令。

```powershell
python -m serial.tools.list_ports -v
$port = Read-Host '目标串口'
python tools/device.py device-info --port $port
$mac = Read-Host '核对后输入目标 MAC'
$target = @('--port', $port, '--mac', $mac)
python tools/device.py backup @target
$backup = Read-Host '刚才输出的备份目录'
```

- `backup` 连读两次 4 MiB，核对磁盘镜像、大小、MAC、Flash ID 和 SHA-256。保留目录中两份镜像、`device.json` 和 `RESTORE.txt`。备份含私密数据，单独安全保管。校验失败时停止，排查供电和串口后重新备份。

## 按需执行一项维护操作

以下命令沿用上一步的 `$target`、`$port` 和 `$backup`。设备正常启动或写入后，旧备份可能与当前全片不再一致。若工具提示 `device changed since backup`，请保留原始备份，为当前状态另做一次双读备份。

- **普通升级**用 `python tools/device.py flash @target`。仅写固件，不全擦，不替换 LittleFS。
- **监视**用 `python tools/device.py monitor --port $port --seconds 120`。无串口接收命令，GPIO3 可能是右键。
- **更新文件系统**用 `python tools/device.py upload-filesystem @target --backup $backup`。仅写 `images` 产出的已校验镜像。整个 LittleFS 被替换，包括用户数据。
- **恢复出厂内容**用 `python tools/device.py factory-reset @target --backup $backup`。重新生成标准资源镜像再替换 LittleFS，默认目录和配置由启动代码创建。保留当前程序和 SDK 区，不保证擦除 SDK 凭据。
- **完整安装**用 `python tools/device.py deploy @target --backup $backup --seconds 60`。先准备两个镜像并复核当前全片与双读备份，再调用 esptool 的 erase-flash、校验空白、写入、verify-flash、复位。以上三种破坏性操作和单独擦除都要求备份与当前全片匹配。
- **仅全擦**用 `python tools/device.py erase @target --backup $backup`。校验全片空白后保持下载状态，不会自行启动。需要再部署时先备份当前空片或直接恢复原始整片。
- **回滚**用 `python tools/device.py restore @target --backup $backup`。重新检验原始两份镜像、目标 MAC 和 Flash ID，从 0 写入全部 4 MiB 并校验。恢复会覆盖现状，包括 SDK 区。先另存当前镜像，不跨布局恢复单个旧文件系统。若中途断电，重新进入下载模式后使用原始备份重试。

## 启动验收与恢复

- 烧录工具应先报告 `PASS verify-flash`。串口检查 `fs=1`、`config=1`、`fontBytes` 非零。首次完整安装会创建默认配置，之后保留配置启动时通常显示 `new=0`。
- 进入内部 `books`，打开 `welcome.txt` 并翻页，正常返回后重新打开，检查正文与进度。无卡时 `sd=0` 可以预期。
- 若只刷了程序且从未安装资源，启动成功也可能没有样书和系统字库。先保存现有数据，再按上表选择资源恢复路径。

挂载失败时先保存全片。正常启动不格式化，不要反复写入损坏介质。无外置字库时用 Emergency Font，检查 `fs`、`config`、`fontBytes` 和目录，再决定恢复路径。SDK RF 校准和系统参数允许正常启动重新生成。

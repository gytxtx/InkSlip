# InkSlip 多平台架构与移植指南

> [项目主页](../README.md) | [固件说明](README.md)

本文说明 InkSlip 如何把业务逻辑、芯片差异与板型配置分层，各平台当前的验证状态，以及适配新的 ESP32 / ESP32-C3 / ESP32-S3 开发板与墨水屏的步骤。

## 1. 分层架构

```text
+-------------------------------------------------------------------+
| 业务核心（firmware/lib/，纯 C++17，无 Arduino / 芯片 SDK 依赖）     |
|   gfx / reader / input / refresh / services / ui                  |
+-------------------------------------------------------------------+
| 平台无关接口（firmware/lib/hal_if/）                               |
|   IDisplay / IBookLibrary / IReadStream / IIndexStore             |
|   platform_types.h：ChipFamily、PanelKind、SystemInfo、OTA 校验     |
|   progmem.h：Flash 只读表访问（ESP8266 用 PROGMEM，其余直读）        |
+-----------------------------------+-------------------------------+
| 芯片 HAL（src/platform/）          | 板型配置（src/boards/）        |
|   platform_hal.h                  |   board_select.h              |
|   platform_esp8266.cpp            |   board_esp8266_gdem029a01.h  |
|   platform_esp32.cpp              |   board_esp32_generic.h       |
|   看门狗、堆、系统信息、深睡、      |   board_esp32c3_generic.h     |
|   SPI / I2C / ADC、LittleFS / SD、 |   board_esp32s3_generic.h     |
|   Wi-Fi、SNTP、OTA、目录迭代        |   board_native_sim.h          |
+-----------------------------------+-------------------------------+
| 设备驱动（firmware/src/drivers/，无芯片 #ifdef，按板型能力裁剪）     |
|   bus_manager / epd_driver / input_driver / sensor_driver /       |
|   fs_storage / sd_library / web_service                           |
+-------------------------------------------------------------------+
```

设计原则：

- **芯片差异不外泄**：`lib/`、`src/main.cpp`、`src/drivers/` 不直接判断 `FIRMWARE_TARGET_*`，差异只放在 `src/platform/` 与 `lib/hal_if/progmem.h`。
- **芯片与板型解耦**：`FIRMWARE_TARGET_*` 选择 SoC 后端，`INKSLIP_BOARD_*` 选择引脚、屏幕型号、传感器与共享总线能力。同一芯片可有多个板型。
- **编译期选择**：优先使用 `constexpr` / `if constexpr` 与独立编译单元，不给 ESP8266 增加运行时开销。
- **不依赖高级特性**：阅读器、4,736 B 单色画布与流式字库不需要 PSRAM 或多核绑定。ESP32-S3 的 PSRAM 只由 `platform::systemInfo()` 动态探测并上报。
- **持久化格式跨平台一致**：`/config/reader.cfg` 是版本化文本；`/config/weather.bin`、`/idx/*.ridx`、`/idx/*.rbmk` 与 `.rfnt` 使用显式打包的小端结构，可在 Xtensa、RISC-V 与 x86 间共享。

## 2. 验证状态

> [!IMPORTANT]
> 只有真实硬件完成烧录、显示、按键、存储、传感器、Wi-Fi 与深睡的全链路实测后，才可把板型的 `board::kHardwareVerified` 设为 `true`。目前所有 ESP32 系列环境都只是没有虚构引脚的编译基线，不得描述为已通过硬件验证。

| 环境 | 芯片 | 板型 | 引脚 / 外设 | 编译 | 实机 |
|---|---|---|---|---|---|
| `esp8266` | ESP8266EX（单核，80 KB RAM） | `esp8266_gdem029a01` | 完整（V2.3x / V2.41+） | 通过 | **已验证** |
| `esp32` | ESP32（Xtensa LX6 双核） | `esp32_generic` | 全为 `-1`，`PanelKind::kNone` | 通过 | 未验证 |
| `esp32c3` | ESP32-C3（RISC-V 单核，无 PSRAM） | `esp32c3_generic` | 全为 `-1`，`PanelKind::kNone` | 通过 | 未验证 |
| `esp32s3` | ESP32-S3（Xtensa LX7 双核，可选 PSRAM） | `esp32s3_generic` | 全为 `-1`，`PanelKind::kNone` | 通过 | 未验证 |
| `native_test` / `native_sim` | PC | `native_sim` | 虚拟画布与内存 / 文件流 | 通过 | PC 回归 |

## 3. 各平台差异

**ESP8266（主平台）**
- 使用 `eagle.flash.4m2m.ld`（约 1 MiB 代码 + 约 2 MiB LittleFS）。80 KB DRAM 很紧张，字库、图标、农历、本地化表与 Web SPA 都经 `INKSLIP_PROGMEM` 放在 Flash。
- `kHasSharedSpiI2cBus = true`、`kHasDualRightKeyAutoDetect = true`：SPI、Soft-I2C 与 ADC 访问都经 `drivers::BusManager`，用完及时回到 `kIdle`。
- 通过 `ESP.deepSleep(0, WAKE_RF_DISABLED)` 休眠，由 `RST` / `CH_PD` 按键唤醒。

**ESP32**
- 分区表 [partitions/default_4mb_ota_littlefs.csv](partitions/default_4mb_ota_littlefs.csv)：双 1,472 KB OTA 槽（`ota_0` / `ota_1`）与 1,088 KB LittleFS（`spiffs` 子类型）。
- 当 `board::kPinWakeup >= 0` 且为合法 RTC GPIO 时，`platform::enterDeepSleep()` 配置上下拉并用 `esp_sleep_enable_ext0_wakeup()` 唤醒。
- 电池 ADC 使用工厂校准的 `analogReadMilliVolts()`，再乘 `board::kBatteryDividerScale`。
- `hal::isValidEspImageHeader()` 校验魔数 `0xE9` 与 `chip_id`（ESP32 为 `0x0000`），防止误刷其他芯片的固件。

**ESP32-C3**
- 单核：主循环与驱动均为单线程协作式，不假设双核任务绑定。
- 不支持 `EXT0`：`platform_esp32.cpp` 按 `SOC_GPIO_SUPPORT_DEEPSLEEP_WAKEUP` 改用 `esp_deep_sleep_enable_gpio_wakeup()`，仅限 RTC GPIO 0..5。
- 无 PSRAM；OTA 校验 `chip_id == 0x0005`。

**ESP32-S3**
- `psramFound()` 动态探测，上报 `SystemInfo::hasPsram` / `psramFreeBytes`（`/api/status` 的 `psramFree`）；阅读与渲染路径不依赖 PSRAM，N4 / N8 无 PSRAM 模组也能运行。
- 支持 `EXT0` RTC GPIO 唤醒；OTA 校验 `chip_id == 0x0009`。

## 4. 适配新开发板与墨水屏

以 ESP32-S3 + 2.9 寸墨水屏为例。

### 第 1 步：新增板型头文件

复制最接近的模板（如 [board_esp32s3_generic.h](src/boards/board_esp32s3_generic.h)）为 `src/boards/board_esp32s3_<your_board>.h`，然后：

1. 按实测原理图填写 `kPinSpiClk`、`kPinSpiMosi`、`kPinSpiMiso`、`kPinEpdCs`、`kPinEpdDc`、`kPinEpdRst`、`kPinEpdBusy` 等引脚；不存在的外设保持 `kPinUnassigned (-1)`。
2. 设置能力标志：
   - SPI / I2C 总线独立时保持 `kHasSharedSpiI2cBus = false`；
   - 单右键接线时保持 `kHasDualRightKeyAutoDetect = false` 并设置 `kPinKeyRight`；
   - 按实际焊接情况设置 `kHasSdSlot`、`kHasRtc`、`kRtcKind`、`kHasSht30`、`kEnvSensorKind`、`kHasBatteryAdc`、`kPinBatteryAdc`、`kBatteryDividerScale`。
3. 需要按键唤醒深睡时，把 `kPinWakeup` 设为芯片支持的 GPIO（ESP32 / S3 为 RTC GPIO，C3 为 GPIO 0..5）。
4. 绑定屏幕型号宏，如 `#define INKSLIP_PANEL_GDEM029A01 1`，或新增面板分支。
5. 实机验收前保持 `kHardwareVerified = false`。

### 第 2 步：注册板型

在 [board_select.h](src/boards/board_select.h) 增加 `#elif defined(INKSLIP_BOARD_ESP32S3_<YOUR_BOARD>)` 分支。

### 第 3 步：适配新墨水屏（非 GDEM029A01 时）

1. 在 [platform_types.h](lib/hal_if/platform_types.h) 的 `hal::PanelKind` 增加枚举值。
2. 在 [epd_driver.cpp](src/drivers/epd_driver.cpp) 用 `#elif defined(INKSLIP_PANEL_<NAME>)` 实现 `init()`、`flush()`、`powerOff()`、`hibernate()`。建议沿用分条带旋转写入，避免第二份整屏帧缓冲。
3. 分辨率不是 `296x128` 时，同步评估 `gfx::Canvas` 与 `lib/ui/` 的布局。

### 第 4 步：新增 PlatformIO 环境

在 [platformio.ini](platformio.ini) 继承 `[esp32_common]`：

```ini
[env:esp32s3_myboard]
extends = esp32_common
board = esp32-s3-devkitc-1
build_flags =
    ${esp32_common.build_flags}
    -DFIRMWARE_TARGET_ESP32S3=1
    -DINKSLIP_BOARD_ESP32S3_MYBOARD=1
lib_deps =
    zinggjm/GxEPD2@^1.5.9
    adafruit/Adafruit GFX Library@^1.11.9
```

若板子有 8 / 16 MB Flash 或 PSRAM，在该环境里覆盖 `board_build.partitions` 或添加 `BOARD_HAS_PSRAM`，不要改公共 `[esp32_common]`。

### 第 5 步：构建与实机验收

```bash
cd firmware
pio test -e native_test
pio run -e native_sim
python ../tools/check_sim.py .pio/build/native_sim/program   # Windows 为 program.exe
pio run -e esp32s3_myboard
```

逐项通过后才可标记 `kHardwareVerified = true`：

- [ ] 串口启动日志输出芯片名、板型名、主频、核数、堆内存与（若有）PSRAM。
- [ ] 全刷与局刷无花屏、无黑边、无坐标翻转，翻页后 `powerOff()` 正常。
- [ ] 中键与右键的短按 / 长按 / 长按 2 秒识别准确，无误触发。
- [ ] LittleFS 首次挂载不误格式化，配置与书签重启后保持。
- [ ] MicroSD 挂载、多级目录浏览与流式翻页稳定（阅读期只读）。
- [ ] 可选外设实测正常：RTC 校时与掉电保持、SHT3x 采样、电池 ADC 与低电保护。
- [ ] 传书模式的 STA / AP 切换、Web 控制台、文件上传与 OTA 升级通过。
- [ ] 深睡电流与按键唤醒正常。

# InkSlip 多硬件平台架构与移植指南

> 返回项目主页：[README.md](../README.md) | 固件说明：[firmware/README.md](README.md)

本文档说明 InkSlip 的多硬件平台分层架构、芯片与板型解耦方式、已配置平台当前的验证状态，以及适配新 ESP32 / ESP32-C3 / ESP32-S3 开发板与电子墨水屏的步骤。

---

## 1. 分层架构

InkSlip 将业务逻辑、芯片平台差异与具体硬件板型分为四层，优先采用编译期选择（`constexpr` / `if constexpr` 与独立编译单元）以零额外运行时开销保持 ESP8266 的内存与性能预算：

```text
+-------------------------------------------------------------------+
| 业务核心层（firmware/lib/，零 Arduino / 芯片 SDK 依赖，纯 C++17）   |
|   gfx / reader / input / refresh / services / ui                  |
+-------------------------------------------------------------------+
| 平台无关接口层（firmware/lib/hal_if/）                             |
|   IDisplay / IBookLibrary / IReadStream / IIndexStore             |
|   platform_types.h (ChipFamily, PanelKind, SystemInfo, OTA 校验)   |
|   progmem.h (统一 Flash 只读表访问，ESP8266 走 PROGMEM，其余直读)  |
+-----------------------------------+-------------------------------+
| 芯片平台 HAL（src/platform/）      | 板型配置（src/boards/）        |
|   platform_hal.h                  |   board_select.h              |
|   platform_esp8266.cpp            |   board_esp8266_gdem029a01.h  |
|   platform_esp32.cpp              |   board_esp32_generic.h       |
|   (看门狗/堆/系统信息/深睡/SPI/    |   board_esp32c3_generic.h     |
|    I2C/ADC/LittleFS/SD/WiFi/      |   board_esp32s3_generic.h     |
|    SNTP/OTA/目录迭代)              |   board_native_sim.h          |
+-----------------------------------+-------------------------------+
| 设备驱动层（firmware/src/drivers/，零芯片 #ifdef，按板型能力裁剪）   |
|   bus_manager / epd_driver / input_driver / sensor_driver /       |
|   fs_storage / sd_library / web_service                           |
+-------------------------------------------------------------------+
```

### 设计原则

- **零芯片条件编译泄漏**：`firmware/lib/`、`firmware/src/main.cpp` 及 `firmware/src/drivers/` 不直接写 `#if defined(FIRMWARE_TARGET_ESP8266)` / `ESP32`；芯片差异统一收口在 `firmware/src/platform/` 与 `firmware/lib/hal_if/progmem.h`。
- **芯片与板型解耦**：`FIRMWARE_TARGET_*` 决定 SoC 后端实现，`INKSLIP_BOARD_*` 决定引脚、显示屏型号、传感器类型与共享总线能力标志。同一芯片可并存多块不同外设组合的板型配置。
- **不强制高级特性**：核心阅读器、4,736 B 单色画布与流式字库均不依赖 PSRAM 或多核任务绑定；ESP32-S3 的 PSRAM 仅作为可选能力由 `platform::systemInfo()` 动态探测。
- **持久化格式完全一致**：`/config/reader.cfg`（`ReaderConfig v4`）、`/config/weather.bin`、`/idx/*.ridx`、`/idx/*.rbmk` 与 `.rfnt` 点阵字库全部采用显式 `#pragma pack(push, 1)` 与小端序布局，跨 Xtensa / RISC-V / x86 架构兼容。

---

## 2. 平台支持与验证状态矩阵

> [!IMPORTANT]
> 仅当真实硬件完成烧录、显示、按键、存储、传感器、Wi-Fi 与深睡全链路实测后，板型配置中的 `board::kHardwareVerified` 才允许设为 `true`。当前所有 ESP32 系列环境均为**无虚构引脚的编译基线**，严禁将其描述为已通过硬件验证。

| PlatformIO 环境 | 芯片架构 | 默认板型配置 | 引脚/外设配置 | 编译验证 | 硬件实测状态 |
|---|---|---|---|---|---|
| `esp8266`（默认主平台） | ESP8266EX（Xtensa LX106，单核，80 KB RAM） | `esp8266_gdem029a01` | 已完整配置（2.9" GDEM029A01，V2.3x / V2.41+） | 已通过 | **已完成硬件验证** |
| `esp32` | ESP32（Xtensa LX6，双核，320 KB RAM） | `esp32_generic` | 未分配（全部为 `-1`，`PanelKind::kNone`） | 已通过 | **尚未硬件验证** |
| `esp32c3` | ESP32-C3（RISC-V RV32IMC，单核，无 PSRAM） | `esp32c3_generic` | 未分配（全部为 `-1`，`PanelKind::kNone`） | 已通过 | **尚未硬件验证** |
| `esp32s3` | ESP32-S3（Xtensa LX7，双核，可选 PSRAM） | `esp32s3_generic` | 未分配（全部为 `-1`，`PanelKind::kNone`） | 已通过 | **尚未硬件验证** |
| `native_test` / `native_sim` | PC 原生（x86_64 / ARM64） | `native_sim` | 虚拟画布与内存/文件流 | 已通过 | PC 自动化回归验证 |

---

## 3. 各平台关键差异说明

### ESP8266（当前主要平台）

- **内存与 Flash**：采用 `eagle.flash.4m2m.ld`（约 1 MiB 代码 + 约 2 MiB LittleFS），80 KB DRAM 预算紧张；字库、图标、农历、本地化表与 Web SPA 通过 `INKSLIP_PROGMEM` 全部驻留 Flash。
- **共享总线**：`board::kHasSharedSpiI2cBus = true`、`board::kHasDualRightKeyAutoDetect = true`，所有 SPI / Soft-I2C / ADC 访问均经 `drivers::BusManager` 仲裁并及时释放回 `kIdle`。
- **深度睡眠**：通过 `ESP.deepSleep(0, WAKE_RF_DISABLED)` 休眠，由硬件 `RST / CH_PD` 按键唤醒。

### ESP32（Xtensa LX6 双核）

- **Flash 分区**：使用 [partitions/default_4mb_ota_littlefs.csv](partitions/default_4mb_ota_littlefs.csv)，提供双 1,472 KB OTA 槽（`ota_0` / `ota_1`）与 1,088 KB LittleFS 数据分区（`spiffs` 子类型）。
- **深度睡眠唤醒**：`platform::enterDeepSleep()` 在 `board::kPinWakeup >= 0` 且为合法 RTC GPIO 时配置内部上/下拉并使用 `esp_sleep_enable_ext0_wakeup()`。
- **电池 ADC**：使用工厂校准的 `analogReadMilliVolts()` 采样并乘以板级分压系数 `board::kBatteryDividerScale`。
- **OTA 镜像校验**：`hal::isValidEspImageHeader()` 校验魔数 `0xE9` 及 `esp_image_header_t.chip_id == 0x0000`，防止误刷其他芯片固件。

### ESP32-C3（RISC-V 单核）

- **单核约束**：主循环与所有驱动均为单线程协作设计，不假设双核 `xTaskCreatePinnedToCore(..., 1)`。
- **深睡唤醒差异**：ESP32-C3 不支持 `EXT0`，`platform_esp32.cpp` 自动通过 `SOC_GPIO_SUPPORT_DEEPSLEEP_WAKEUP` 切换为 `esp_deep_sleep_enable_gpio_wakeup()`（仅限 RTC GPIO 0..5）。
- **无 PSRAM**：`psramFound()` 返回 `false`，静态 RAM 与栈占用保持与单核低内存目标一致；OTA 校验 `chip_id == 0x0005`。

### ESP32-S3（Xtensa LX7 双核，可选 PSRAM）

- **可选 PSRAM**：通过 `psramFound()` 动态检测并上报 `SystemInfo::hasPsram` / `psramFreeBytes`（及 `/api/status` 中的 `psramFree`），但阅读器与渲染路径不依赖 PSRAM，可在无 PSRAM 模组（如 N4 / N8）上正常运行。
- **深睡唤醒与 OTA**：支持 `EXT0` RTC GPIO 唤醒，OTA 校验 `chip_id == 0x0009`。

---

## 4. 适配新开发板与墨水屏步骤

以适配一块真实的 ESP32-S3 + 2.9 寸墨水屏开发板为例：

### 第 1 步：新增板型配置头文件

复制最接近的通用模板（如 [src/boards/board_esp32s3_generic.h](src/boards/board_esp32s3_generic.h)）为 `firmware/src/boards/board_esp32s3_<your_board>.h`：

1. 根据实测原理图填写 `kPinSpiClk`、`kPinSpiMosi`、`kPinSpiMiso`、`kPinEpdCs`、`kPinEpdDc`、`kPinEpdRst`、`kPinEpdBusy` 等引脚；不存在的外设保持 `kPinUnassigned (-1)`。
2. 按实际硬件设置能力标志：
   - 独立 SPI / I2C 总线时保持 `kHasSharedSpiI2cBus = false`；
   - 单右键接线时保持 `kHasDualRightKeyAutoDetect = false` 并指定 `kPinKeyRight`；
   - 根据实板是否焊接 SD 卡槽、RTC、温湿度传感器与电池分压电阻设置 `kHasSdSlot`、`kHasRtc`、`kRtcKind`、`kHasSht30`、`kEnvSensorKind`、`kHasBatteryAdc`、`kPinBatteryAdc` 与 `kBatteryDividerScale`。
3. 如需深睡按键唤醒，将 `kPinWakeup` 设为对应芯片支持的合法唤醒 GPIO（ESP32 / S3 为 RTC GPIO；ESP32-C3 为 GPIO 0..5）。
4. 绑定显示屏型号宏（例如 `#define INKSLIP_PANEL_GDEM029A01 1` 或新增面板分支）。
5. 在完成实机验收前，保持 `kHardwareVerified = false`。

### 第 2 步：在 `board_select.h` 注册板型

在 [src/boards/board_select.h](src/boards/board_select.h) 中增加对应的 `#elif defined(INKSLIP_BOARD_ESP32S3_<YOUR_BOARD>)` 分支。

### 第 3 步：适配新墨水屏驱动（如非 GDEM029A01）

1. 在 [lib/hal_if/platform_types.h](lib/hal_if/platform_types.h) 的 `hal::PanelKind` 中增加面板枚举。
2. 在 [src/drivers/epd_driver.cpp](src/drivers/epd_driver.cpp) 中按 `#elif defined(INKSLIP_PANEL_<NAME>)` 实现 `EpdDriver::init()` / `flush()` / `powerOff()` / `hibernate()`（推荐沿用分条带旋转写入，避免引入第二份整屏帧缓冲）。
3. 若分辨率不是 `296x128`，请同步评估 `gfx::Canvas` 与 `lib/ui/` 布局尺寸适配。

### 第 4 步：添加 PlatformIO 构建环境

在 [platformio.ini](platformio.ini) 中继承 `[esp32_common]` 新增环境：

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

> 若目标板配有 8 MB / 16 MB Flash 或带 PSRAM 的模组，可在对应板型环境中覆盖 `board_build.partitions` 或添加 `BOARD_HAS_PSRAM` 编译参数，无需修改公共 `[esp32_common]` 配置。

### 第 5 步：编译与实机验收清单

```bash
cd firmware
pio test -e native_test
pio run -e native_sim
python ../tools/check_sim.py .pio/build/native_sim/program
pio run -e esp32s3_myboard
```

实机 bring-up 需逐项核验后方可标记 `kHardwareVerified = true`：

- [ ] 串口启动日志正常输出芯片名、板型名、主频、核数、堆内存与（若有）PSRAM 信息。
- [ ] 全刷与局部刷新无花屏、无黑边、无坐标翻转，翻页后 `powerOff()` 正常。
- [ ] 中键与右键三段式短按 / 长按 / 长按 2 秒识别准确，无误触发。
- [ ] LittleFS 首次挂载不误格式化，配置与书签重启持久化正常。
- [ ] MicroSD 挂载、多级目录浏览与流式翻页稳定（阅读期只读）。
- [ ] 可选外设（RTC 校时与掉电保持、SHT3x 采样、电池 ADC 电压与低电保护）实测正常。
- [ ] 传书模式 STA / AP 切换、Web 控制台访问、文件上传与 OTA 固件升级实测通过。
- [ ] 深睡电流与按键唤醒正常。

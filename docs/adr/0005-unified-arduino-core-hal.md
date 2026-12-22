---
status: accepted
---

# 统一使用 PlatformIO + Arduino Core 作为嵌入式 HAL 基座

[ADR-0005](README.md) | [架构蓝图](../architecture-v2.md)

> 芯片平台已共用构建框架。ESP32 系列仍使用[通用板型定义](../../firmware/src/boards/board_esp32_generic.h)，需要为具体板卡适配引脚。

## 决策

ESP8266 与 ESP32 / C3 / S3 系列在 `src/platform/` 下统一基于 PlatformIO + Arduino Core 构建；ESP32 侧按需在 `platform_esp32.cpp` 内直接调用底层 ESP-IDF C API（深睡唤醒、OTA 校验、SPI DMA 等），不拆分维护纯 ESP-IDF 第二套驱动与网络栈。

## 备选方案

- **ESP8266 用 Arduino Core，ESP32 系列切纯 ESP-IDF**：可获得原生 `esp_http_server` 与更细粒度的 `sdkconfig` 裁剪，但需要长期双倍维护两套完全不同的文件系统、HTTP、Wi-Fi、构建与测试适配层。

## 影响

- 外置全量字库（ADR-0002）与移除 GxEPD2（ADR-0003）已为 4 MB ESP32 释放超过 500 KB Flash，Arduino Core 的固定开销不再构成体积瓶颈。
- 平台差异严格收敛在 `src/platform/` 内，上层驱动与业务核心保持单套代码路径。

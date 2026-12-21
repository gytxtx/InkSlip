#pragma once

#if defined(FIRMWARE_TARGET_ESP8266) || defined(FIRMWARE_TARGET_ESP32) || \
    defined(FIRMWARE_TARGET_ESP32C3) || defined(FIRMWARE_TARGET_ESP32S3)
#define INKSLIP_TARGET_EMBEDDED 1
#else
#define INKSLIP_TARGET_EMBEDDED 0
#endif

#if defined(FIRMWARE_TARGET_ESP32) || defined(FIRMWARE_TARGET_ESP32C3) || \
    defined(FIRMWARE_TARGET_ESP32S3)
#define INKSLIP_TARGET_ESP32_FAMILY 1
#else
#define INKSLIP_TARGET_ESP32_FAMILY 0
#endif

#if defined(INKSLIP_BOARD_ESP8266_GDEM029A01)
#include "board_esp8266_gdem029a01.h"
#elif INKSLIP_TARGET_ESP32_FAMILY
#include "board_esp32_generic.h"
#endif

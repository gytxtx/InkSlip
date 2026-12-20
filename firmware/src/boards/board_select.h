#pragma once

// Compile-time board selection (decoupled from SoC platform).
// Select explicitly via -DINKSLIP_BOARD_<NAME>=1 in platformio.ini, or fall back
// to the default board profile for the active FIRMWARE_TARGET_*.

#if defined(INKSLIP_BOARD_ESP8266_GDEM029A01)
#include "board_esp8266_gdem029a01.h"
#elif defined(INKSLIP_BOARD_ESP32_GENERIC)
#include "board_esp32_generic.h"
#elif defined(INKSLIP_BOARD_ESP32C3_GENERIC)
#include "board_esp32c3_generic.h"
#elif defined(INKSLIP_BOARD_ESP32S3_GENERIC)
#include "board_esp32s3_generic.h"
#elif defined(INKSLIP_BOARD_NATIVE_SIM)
#include "board_native_sim.h"
#elif defined(FIRMWARE_TARGET_ESP8266)
#include "board_esp8266_gdem029a01.h"
#elif defined(FIRMWARE_TARGET_ESP32C3)
#include "board_esp32c3_generic.h"
#elif defined(FIRMWARE_TARGET_ESP32S3)
#include "board_esp32s3_generic.h"
#elif defined(FIRMWARE_TARGET_ESP32)
#include "board_esp32_generic.h"
#elif defined(FIRMWARE_TARGET_NATIVE)
#include "board_native_sim.h"
#else
#error "No InkSlip board selected. Define INKSLIP_BOARD_* or FIRMWARE_TARGET_*."
#endif

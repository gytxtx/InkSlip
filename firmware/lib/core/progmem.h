#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

// Centralized Flash rodata placement and read helpers.
// - On ESP8266 (Harvard-like ICACHE_RODATA_ATTR), read-only tables MUST reside in PROGMEM
//   and be accessed via pgm_read_* / memcpy_P to preserve the 80 KB DRAM budget.
// - On ESP32 / ESP32-C3 / ESP32-S3 and native PC targets, const rodata is memory-mapped
//   directly in the unified address space with zero DRAM copy overhead.
#if defined(FIRMWARE_TARGET_ESP8266)
#include <pgmspace.h>
#define INKSLIP_USE_PROGMEM 1
#define INKSLIP_PROGMEM PROGMEM
#define INKSLIP_PGM_READ_U8(ptr) pgm_read_byte((ptr))
#define INKSLIP_PGM_READ_U16(ptr) pgm_read_word((ptr))
#define INKSLIP_PGM_READ_U32(ptr) pgm_read_dword((ptr))
#define INKSLIP_PGM_READ_PTR(ptr) pgm_read_ptr((ptr))
#define INKSLIP_PGM_MEMCPY(dst, src, n) memcpy_P((dst), (src), (n))
#define INKSLIP_PGM_STRNCPY(dst, src, n) strncpy_P((dst), (src), (n))
#define INKSLIP_PGM_STRCMP(ramStr, pgmStr) strcmp_P((ramStr), (pgmStr))
#define INKSLIP_PGM_STRSTR(ramStr, pgmStr) strstr_P((ramStr), (pgmStr))
#define INKSLIP_SNPRINTF_P(buf, cap, pgmFmt, ...) snprintf_P((buf), (cap), (pgmFmt), ##__VA_ARGS__)
#define INKSLIP_PSTR(s) PSTR(s)
#else
#define INKSLIP_USE_PROGMEM 0
#define INKSLIP_PROGMEM
#define INKSLIP_PGM_READ_U8(ptr) static_cast<uint8_t>(*(ptr))
#define INKSLIP_PGM_READ_U16(ptr) static_cast<uint16_t>(*(ptr))
#define INKSLIP_PGM_READ_U32(ptr) static_cast<uint32_t>(*(ptr))
namespace core::detail {
template <typename T>
inline T* pgmReadPtrChecked(T* const* ptr) {
    return *ptr;
}
}  // namespace core::detail
#define INKSLIP_PGM_READ_PTR(ptr) (::core::detail::pgmReadPtrChecked((ptr)))
#define INKSLIP_PGM_MEMCPY(dst, src, n) std::memcpy((dst), (src), (n))
#define INKSLIP_PGM_STRNCPY(dst, src, n) std::strncpy((dst), (src), (n))
#define INKSLIP_PGM_STRCMP(ramStr, pgmStr) std::strcmp((ramStr), (pgmStr))
#define INKSLIP_PGM_STRSTR(ramStr, pgmStr) std::strstr((ramStr), (pgmStr))
#define INKSLIP_SNPRINTF_P(buf, cap, pgmFmt, ...) std::snprintf((buf), (cap), (pgmFmt), ##__VA_ARGS__)
#define INKSLIP_PSTR(s) (s)
#endif

#pragma once
#include <cstddef>
#include <cstring>

#define PROGMEM
#define pgm_read_byte(p) (*(p))
#define memcpy_P(dst, src, n) std::memcpy((dst), (src), (n))

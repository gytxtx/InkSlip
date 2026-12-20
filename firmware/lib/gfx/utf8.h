#pragma once

#include <cstddef>
#include <cstdint>

namespace gfx {

struct Utf8Result {
    uint32_t codepoint = 0;
    uint8_t bytesConsumed = 0;
    bool valid = false;
};

// Decode one UTF-8 codepoint from [data, data + len).
// Never returns bytesConsumed == 0 when len > 0 (advances 1 byte on invalid input).
Utf8Result decodeUtf8(const char* data, size_t len);

}  // namespace gfx

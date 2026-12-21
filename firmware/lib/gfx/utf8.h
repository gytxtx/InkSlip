#pragma once

#include <cstddef>
#include <cstdint>

namespace gfx {

struct Utf8Result {
    uint32_t codepoint = 0;
    uint8_t bytesConsumed = 0;
    bool valid = false;
    bool truncated = false;  // A legal prefix that still needs continuation bytes.
};

// Decode one UTF-8 codepoint from [data, data + len).
// For nonempty input, malformed and truncated sequences each consume one
// byte as U+FFFD. A caller with more data may retry a truncated prefix.
Utf8Result decodeUtf8(const char* data, size_t len);

// Strict validation of a complete buffer, including any partial final character.
bool isValidUtf8(const char* data, size_t len);

inline bool isAsciiWordChar(uint32_t cp) {
    return (cp >= '0' && cp <= '9') ||
           (cp >= 'A' && cp <= 'Z') ||
           (cp >= 'a' && cp <= 'z') ||
           cp == '_' || cp == '-';
}

inline bool hasUtf8Bom(const uint8_t* data, size_t len) {
    return data && len >= 3u && data[0] == 0xEFu && data[1] == 0xBBu && data[2] == 0xBFu;
}

}  // namespace gfx

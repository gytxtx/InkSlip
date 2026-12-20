#include "utf8.h"

namespace gfx {

Utf8Result decodeUtf8(const char* data, size_t len) {
    if (!data || len == 0) {
        return {0, 0, false};
    }

    const uint8_t b0 = static_cast<uint8_t>(data[0]);
    if (b0 < 0x80u) {
        return {b0, 1, true};
    }

    // 2-byte sequence: 110xxxxx 10xxxxxx (U+0080..U+07FF)
    if ((b0 & 0xE0u) == 0xC0u) {
        if (len < 2) {
            return {0xFFFDu, 1, false};
        }
        const uint8_t b1 = static_cast<uint8_t>(data[1]);
        if ((b1 & 0xC0u) != 0x80u) {
            return {0xFFFDu, 1, false};
        }
        const uint32_t cp = ((static_cast<uint32_t>(b0 & 0x1Fu) << 6) |
                             static_cast<uint32_t>(b1 & 0x3Fu));
        if (cp < 0x80u) {
            return {0xFFFDu, 1, false};  // Overlong
        }
        return {cp, 2, true};
    }

    // 3-byte sequence: 1110xxxx 10xxxxxx 10xxxxxx (U+0800..U+FFFF)
    if ((b0 & 0xF0u) == 0xE0u) {
        if (len < 3) {
            return {0xFFFDu, 1, false};
        }
        const uint8_t b1 = static_cast<uint8_t>(data[1]);
        const uint8_t b2 = static_cast<uint8_t>(data[2]);
        if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u) {
            return {0xFFFDu, 1, false};
        }
        const uint32_t cp = ((static_cast<uint32_t>(b0 & 0x0Fu) << 12) |
                             (static_cast<uint32_t>(b1 & 0x3Fu) << 6) |
                             static_cast<uint32_t>(b2 & 0x3Fu));
        if (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu)) {
            return {0xFFFDu, 1, false};  // Overlong or surrogate
        }
        return {cp, 3, true};
    }

    // 4-byte sequence: 11110xxx 10xxxxxx 10xxxxxx 10xxxxxx (U+10000..U+10FFFF)
    if ((b0 & 0xF8u) == 0xF0u) {
        if (len < 4) {
            return {0xFFFDu, 1, false};
        }
        const uint8_t b1 = static_cast<uint8_t>(data[1]);
        const uint8_t b2 = static_cast<uint8_t>(data[2]);
        const uint8_t b3 = static_cast<uint8_t>(data[3]);
        if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u || (b3 & 0xC0u) != 0x80u) {
            return {0xFFFDu, 1, false};
        }
        const uint32_t cp = ((static_cast<uint32_t>(b0 & 0x07u) << 18) |
                             (static_cast<uint32_t>(b1 & 0x3Fu) << 12) |
                             (static_cast<uint32_t>(b2 & 0x3Fu) << 6) |
                             static_cast<uint32_t>(b3 & 0x3Fu));
        if (cp < 0x10000u || cp > 0x10FFFFu) {
            return {0xFFFDu, 1, false};
        }
        return {cp, 4, true};
    }

    return {0xFFFDu, 1, false};
}

}  // namespace gfx

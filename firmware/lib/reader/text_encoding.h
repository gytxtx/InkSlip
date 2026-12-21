#pragma once

#include "interfaces.h"

namespace reader {

enum class TextEncoding : uint8_t { kUnknown, kUtf8, kUtf16LE, kUtf16BE, kUtf32LE, kUtf32BE };
// Stored in RBMK v4. Keep these values stable across firmware versions.
enum class EncodingPreference : uint8_t { kAuto = 0, kUtf8 = 1, kUtf16LE = 2, kUtf16BE = 3 };

inline bool isUtf16(TextEncoding encoding) {
    return encoding == TextEncoding::kUtf16LE || encoding == TextEncoding::kUtf16BE;
}

inline TextEncoding resolveEncoding(EncodingPreference preference, TextEncoding detected) {
    switch (preference) {
        case EncodingPreference::kUtf8: return TextEncoding::kUtf8;
        case EncodingPreference::kUtf16LE: return TextEncoding::kUtf16LE;
        case EncodingPreference::kUtf16BE: return TextEncoding::kUtf16BE;
        default: return isUtf16(detected) ? detected : TextEncoding::kUtf8;
    }
}

enum class EncodingConfidence : uint8_t { kUnknown, kAsciiOnly, kLikely, kBom };

// Evidence about the file prefix only. A BOM declares the encoding even if
// the following UTF-8 is damaged. Only supported signatures select a decoder.
struct EncodingDetection {
    TextEncoding encoding = TextEncoding::kUnknown;
    EncodingConfidence confidence = EncodingConfidence::kUnknown;
    uint8_t bomBytes = 0;
    bool invalidUtf8 = false;
    bool suspectedBinary = false;
    bool readError = false;
};

EncodingDetection detectTextEncoding(const core::IReadStream& stream);

}  // namespace reader

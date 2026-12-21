#pragma once

#include "stream_if.h"

namespace reader {

enum class TextEncoding : uint8_t { kUnknown, kUtf8, kUtf16LE, kUtf16BE, kUtf32LE, kUtf32BE };
enum class EncodingConfidence : uint8_t { kUnknown, kAsciiOnly, kLikely, kBom };

// Evidence about the file prefix only. A BOM declares the encoding even if
// the following UTF-8 is damaged. Detection never changes the reading mode.
struct EncodingDetection {
    TextEncoding encoding = TextEncoding::kUnknown;
    EncodingConfidence confidence = EncodingConfidence::kUnknown;
    uint8_t bomBytes = 0;
    bool invalidUtf8 = false;
    bool suspectedBinary = false;
    bool readError = false;
};

EncodingDetection detectTextEncoding(const hal::IReadStream& stream);

}  // namespace reader

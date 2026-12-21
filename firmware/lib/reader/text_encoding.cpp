#include "text_encoding.h"

#include <algorithm>
#include "utf8.h"

namespace reader {

EncodingDetection detectTextEncoding(const core::IReadStream& stream) {
    constexpr size_t kSampleBytes = 256;
    uint8_t sample[kSampleBytes + 3];
    const uint32_t total = stream.size();
    const size_t available = std::min<size_t>(total, sizeof(sample));
    EncodingDetection result;
    if (!available) return result;
    if (!stream.readExact(0, sample, available)) {
        result.readError = true;
        return result;
    }
    // Include up to three continuation bytes across the sample boundary.
    // A new lead or true EOF leaves an unfinished character invalid.
    size_t n = std::min(available, kSampleBytes);
    while (n < available && (sample[n] & 0xC0u) == 0x80u) ++n;

    // Match the longest signature first. UTF-32LE shares the UTF-16LE prefix.
    using Encoding = TextEncoding;
    using Confidence = EncodingConfidence;
    if (n >= 4 && sample[0] == 0 && sample[1] == 0 && sample[2] == 0xFE && sample[3] == 0xFF)
        return {Encoding::kUtf32BE, Confidence::kBom, 4};
    if (n >= 2 && sample[0] == 0xFF && sample[1] == 0xFE) {
        if (n >= 4 && sample[2] == 0 && sample[3] == 0)
            return {Encoding::kUtf32LE, Confidence::kBom, 4};
        return {Encoding::kUtf16LE, Confidence::kBom, 2};
    }
    if (n >= 2 && sample[0] == 0xFE && sample[1] == 0xFF)
        return {Encoding::kUtf16BE, Confidence::kBom, 2};
    if (gfx::hasUtf8Bom(sample, n)) result = {Encoding::kUtf8, Confidence::kBom, 3};

    const auto* body = sample + result.bomBytes;
    const size_t len = n - result.bomBytes;
    result.invalidUtf8 = !gfx::isValidUtf8(reinterpret_cast<const char*>(body), len);
    bool ascii = true;
    size_t controls = 0;
    for (size_t i = 0; i < len; ++i) {
        const uint8_t b = body[i];
        if (b >= 0x80) ascii = false;
        if (!b) result.suspectedBinary = true;
        if ((b < 0x20 && b != '\t' && b != '\n' && b != '\r' && b != '\f') || b == 0x7F)
            ++controls;
    }
    // NUL or a high density of non-text controls. Invalid UTF-8 alone can
    // simply mean legacy text, so never use it as a binary signature.
    if (controls * 10 > len) result.suspectedBinary = true;
    if (!result.bomBytes && !result.suspectedBinary && !result.invalidUtf8) {
        result.encoding = Encoding::kUtf8;
        result.confidence = ascii ? Confidence::kAsciiOnly : Confidence::kLikely;
    }
    return result;
}

}  // namespace reader

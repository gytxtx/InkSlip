// Host-only benchmark. Build instructions and measurement scope in firmware/ENCODING.md.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "text_decoder.h"

namespace {

using reader::TextEncoding;

class CountedStream final : public hal::MemoryReadStream {
public:
    using MemoryReadStream::MemoryReadStream;

    size_t readAt(uint32_t pos, uint8_t* dst, size_t len) const override {
        const size_t n = MemoryReadStream::readAt(pos, dst, len);
        ++reads;
        if (pos != next) ++seeks;
        next = pos + static_cast<uint32_t>(n);
        bytes += n;
        return n;
    }

    mutable uint32_t next = 0, reads = 0, seeks = 0, bytes = 0;
};

std::string utf16(const std::u16string& text, bool little) {
    std::string bytes;
    for (const auto unit : text) {
        bytes += static_cast<char>(little ? unit : unit >> 8);
        bytes += static_cast<char>(little ? unit >> 8 : unit);
    }
    return bytes;
}

uint32_t bench(const char* name, TextEncoding encoding, const std::string& line, bool damaged = false) {
    using Clock = std::chrono::steady_clock;
    std::string data;
    constexpr size_t copies = 131072;
    data.reserve(line.size() * copies);
    for (size_t i = 0; i < copies; ++i) data += line;

    std::array<double, 7> rates{};
    uint32_t digest = 0;
    for (size_t i = 0; i < rates.size(); ++i) {
        CountedStream stream(data.data(), data.size());
        const auto start = Clock::now();
        reader::StreamWindow window(stream);
        reader::TextDecoder decoder(window, encoding, 0);
        reader::DecodedChar ch;
        uint32_t hash = 0, errors = 0;
        while (decoder.next(ch)) {
            hash = (hash * 33u) ^ ch.codepoint;
            errors += !ch.valid;
        }
        const double seconds = std::chrono::duration<double>(Clock::now() - start).count();
        if (decoder.readError() || decoder.offset() != data.size() || damaged != (errors != 0) ||
            (i && digest != hash)) std::abort();
        digest = hash;
        rates[i] = data.size() / (1048576.0 * seconds);
        if (!i) {
            std::printf("%-10s input=%u bytes=%u reads=%u seeks=%u invalid=%u hash=%08x ",
                        name, stream.size(), stream.bytes, stream.reads, stream.seeks, errors, digest);
        }
    }
    std::sort(rates.begin(), rates.end());
    std::printf("median=%.2f MiB/s\n", rates[rates.size() / 2]);
    return digest;
}

}  // namespace

int main() {
    bench("ASCII", TextEncoding::kUtf8, "Chapter 1 - The beginning of the book.\r\n");
    const auto text = u"Chapter 1 流式阅读，跨窗口测试。\U0001F600\r\n";
    const auto utf8 = bench("UTF-8", TextEncoding::kUtf8, u8"Chapter 1 流式阅读，跨窗口测试。\U0001F600\r\n");
    const auto le = bench("UTF-16LE", TextEncoding::kUtf16LE, utf16(text, true));
    const auto be = bench("UTF-16BE", TextEncoding::kUtf16BE, utf16(text, false));
    bench("damaged", TextEncoding::kUtf8, "\xFF\xED\xA0\x80\xC0\xE2\r\nok\xF0\x90", true);
    return utf8 == le && le == be ? 0 : 1;
}

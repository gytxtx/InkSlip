#include "text_decoder.h"

#include <algorithm>
#include <cstring>
#include "utf8.h"

namespace reader {

size_t StreamWindow::view(uint32_t offset, const char*& ptr) {
    if (offset >= total_) {
        ptr = nullptr;
        return 0;
    }
    const uint32_t end = winStart_ + static_cast<uint32_t>(winLen_);
    const size_t remaining = offset >= winStart_ && offset < end ? end - offset : 0;
    if (remaining >= 4 || (remaining && end == total_)) {
        ptr = reinterpret_cast<const char*>(buf_ + (offset - winStart_));
        return remaining;
    }

    // Carry at most three bytes. The next SD read stays sequential, even
    // when a scalar or CRLF spans the window. Seeks outside it carry none.
    if (remaining) std::memmove(buf_, buf_ + (offset - winStart_), remaining);
    winStart_ = offset;
    winLen_ = std::min<size_t>(kWindowBytes, total_ - offset);
    if (!stream_.readExact(offset + remaining, buf_ + remaining, winLen_ - remaining)) {
        winLen_ = 0;
        readError_ = true;
        ptr = nullptr;
        return 0;
    }
    ptr = reinterpret_cast<const char*>(buf_);
    return winLen_;
}

namespace {

uint16_t readUnit(const uint8_t* p, TextEncoding encoding) {
    return encoding == TextEncoding::kUtf16LE ? p[0] | (p[1] << 8) : (p[0] << 8) | p[1];
}

}  // namespace

TextDecoder::TextDecoder(StreamWindow& window, TextEncoding encoding, uint32_t start)
    : window_(window), encoding_(encoding), offset_(start) {
    if (start || !window.totalSize()) return;
    const char* data;
    const size_t n = window.view(0, data);
    const auto* p = reinterpret_cast<const uint8_t*>(data);
    if (isUtf16(encoding)) {
        if (n >= 2 && readUnit(p, encoding) == 0xFEFFu) offset_ = 2;
    } else if (gfx::hasUtf8Bom(p, n)) {
        offset_ = 3;
    }
}

bool TextDecoder::next(DecodedChar& out) {
    const char* data;
    const size_t n = window_.view(offset_, data);
    if (!n) return false;
    // view() guarantees enough lookahead for a pair or CRLF unless at EOF.
    const auto* p = reinterpret_cast<const uint8_t*>(data);
    out.start = offset_;
    if (!isUtf16(encoding_)) {
        if (*p < 0x80u) {
            out.codepoint = *p;
            out.valid = true;
            ++offset_;
            if (*p == '\r' && n >= 2 && data[1] == '\n') ++offset_;
        } else {
            const auto r = gfx::decodeUtf8(data, n);
            out.codepoint = r.codepoint;
            out.valid = r.valid;
            offset_ += r.bytesConsumed;
        }
    } else if (n == 1) {
        out.valid = false;
        out.codepoint = 0xFFFDu;
        ++offset_;
    } else {
        const uint16_t first = readUnit(p, encoding_);
        offset_ += 2;
        out.valid = first < 0xD800u || first > 0xDFFFu;
        out.codepoint = out.valid ? first : 0xFFFDu;
        if (n >= 4 && first >= 0xD800u && first <= 0xDBFFu) {
            const uint16_t second = readUnit(p + 2, encoding_);
            if (second >= 0xDC00u && second <= 0xDFFFu) {
                out.codepoint = 0x10000u + ((first - 0xD800u) << 10) + (second - 0xDC00u);
                out.valid = true;
                offset_ += 2;
            }
        } else if (first == '\r' && n >= 4 && readUnit(p + 2, encoding_) == '\n') {
            offset_ += 2;
        }
    }
    if (out.codepoint == '\r') out.codepoint = '\n';
    out.end = offset_;
    return true;
}

uint8_t encodeUtf8(uint32_t cp, char* dst) {
    if (cp < 0x80u) {
        dst[0] = static_cast<char>(cp);
        return 1;
    }
    const uint8_t n = cp < 0x800u ? 2 : cp < 0x10000u ? 3 : 4;
    for (uint8_t i = n - 1; i > 0; --i) {
        dst[i] = static_cast<char>(0x80u | (cp & 0x3Fu));
        cp >>= 6;
    }
    dst[0] = static_cast<char>((n == 2 ? 0xC0u : n == 3 ? 0xE0u : 0xF0u) | cp);
    return n;
}

}  // namespace reader

#pragma once

#include "text_encoding.h"

namespace reader {

// Fixed 256-byte sliding read window over IReadStream (zero heap allocation).
class StreamWindow {
public:
    static constexpr size_t kWindowBytes = 256;

    explicit StreamWindow(const hal::IReadStream& s) : stream_(s), total_(s.size()) {}

    uint32_t totalSize() const { return total_; }
    bool readError() const { return readError_; }

    // Ensure at least 16 bytes (or until EOF) are buffered starting at offset.
    size_t view(uint32_t offset, const char*& ptr);

private:
    const hal::IReadStream& stream_;
    uint32_t total_ = 0;
    uint32_t winStart_ = 0;
    size_t winLen_ = 0;
    bool readError_ = false;
    uint8_t buf_[kWindowBytes]{};
};

struct DecodedChar {
    uint32_t codepoint;
    uint32_t start;
    uint32_t end;  // Exclusive raw file offset, including both halves of CRLF.
    bool valid;
};

// A cursor over a shared fixed-size window. Seek only to known character
// boundaries (e.g. a line start after rolling back a soft wrap).
class TextDecoder {
public:
    TextDecoder(StreamWindow& window, TextEncoding encoding, uint32_t start);
    bool next(DecodedChar& out);  // false at EOF or on I/O failure
    bool readError() const { return window_.readError(); }
    uint32_t offset() const { return offset_; }
    void seek(uint32_t offset) { offset_ = offset; }

private:
    StreamWindow& window_;
    TextEncoding encoding_;
    uint32_t offset_;
};

// Writes a decoded scalar into a buffer with at least four bytes free.
uint8_t encodeUtf8(uint32_t cp, char* dst);

}  // namespace reader

#pragma once

#include <cstddef>
#include <cstdint>

namespace services {

// Streaming JSON emitter with a fixed inline buffer (N <= 256 for the ESP8266 stack).
// Full buffers are pushed through the sink; nothing is accumulated on the heap.
// After a sink failure or structural error ok() stays false and output stops.
template <size_t N = 192>
class ChunkedJsonWriter {
    static_assert(N >= 8u && N <= 256u, "ChunkedJsonWriter buffer must be 8..256 bytes");

public:
    using SinkFn = bool (*)(void* ctx, const char* data, size_t len);
    static constexpr uint8_t kMaxDepth = 31u;

    void begin(SinkFn sink, void* ctx) {
        sink_ = sink;
        ctx_ = ctx;
        len_ = 0u;
        depth_ = 0u;
        hasItem_ = 0u;
        afterKey_ = false;
        ok_ = (sink != nullptr);
    }

    bool ok() const { return ok_; }

    void objectStart() { open('{'); }
    void objectEnd() { close('}'); }
    void arrayStart() { open('['); }
    void arrayEnd() { close(']'); }

    void key(const char* k) {
        if (!ok_ || afterKey_ || depth_ == 0u) {
            ok_ = false;
            return;
        }
        comma();
        string(k);
        put(':');
        afterKey_ = true;
    }

    void str(const char* s) {
        beforeValue();
        string(s);
    }

    void u32(uint32_t v) {
        beforeValue();
        char tmp[10];
        size_t n = 0u;
        do {
            tmp[n++] = static_cast<char>('0' + (v % 10u));
            v /= 10u;
        } while (v != 0u);
        while (n > 0u) put(tmp[--n]);
    }

    void u64(uint64_t v) {
        beforeValue();
        char tmp[20];
        size_t n = 0u;
        do {
            tmp[n++] = static_cast<char>('0' + (v % 10u));
            v /= 10u;
        } while (v != 0u);
        while (n > 0u) put(tmp[--n]);
    }

    void i32(int32_t v) {
        if (v < 0) {
            beforeValue();
            put('-');
            const uint32_t mag = 0u - static_cast<uint32_t>(v);
            char tmp[10];
            size_t n = 0u;
            uint32_t m = mag;
            do {
                tmp[n++] = static_cast<char>('0' + (m % 10u));
                m /= 10u;
            } while (m != 0u);
            while (n > 0u) put(tmp[--n]);
        } else {
            u32(static_cast<uint32_t>(v));
        }
    }

    void boolean(bool b) {
        beforeValue();
        const char* t = b ? "true" : "false";
        while (*t) put(*t++);
    }

    // Emits an already-formatted decimal integer ("-12", "340"). Anything else latches failure.
    void rawInteger(const char* digits) {
        beforeValue();
        if (!ok_) return;
        const char* p = digits;
        if (*p == '-') ++p;
        if (*p == '\0') {
            ok_ = false;
            return;
        }
        for (const char* q = p; *q; ++q) {
            if (*q < '0' || *q > '9') {
                ok_ = false;
                return;
            }
        }
        while (*digits) put(*digits++);
    }

    void null() {
        beforeValue();
        const char* t = "null";
        while (*t) put(*t++);
    }

    // Pushes buffered bytes to the sink. Returns ok().
    bool flush() {
        if (len_ > 0u && ok_) {
            if (!sink_(ctx_, buf_, len_)) ok_ = false;
        }
        len_ = 0u;
        return ok_;
    }

    // Finishes the document: fails if containers are still open or a key has no value.
    bool finish() {
        if (depth_ != 0u || afterKey_) ok_ = false;
        return flush();
    }

private:
    void put(char c) {
        if (!ok_) return;
        if (len_ == N) flush();
        if (!ok_) return;
        buf_[len_++] = c;
    }

    void comma() {
        if ((hasItem_ >> depth_) & 1u) put(',');
        hasItem_ |= (1u << depth_);
    }

    void beforeValue() {
        if (!ok_) return;
        if (afterKey_) {
            afterKey_ = false;
        } else if (depth_ > 0u) {
            comma();
        } else if (hasItem_ & 1u) {
            ok_ = false;  // only one top-level value
        } else {
            hasItem_ |= 1u;
        }
    }

    void open(char c) {
        beforeValue();
        if (!ok_) return;
        if (depth_ >= kMaxDepth) {
            ok_ = false;
            return;
        }
        put(c);
        ++depth_;
        hasItem_ &= ~(1u << depth_);
    }

    void close(char c) {
        if (!ok_ || depth_ == 0u || afterKey_) {
            ok_ = false;
            return;
        }
        --depth_;
        put(c);
    }

    // Length of the valid UTF-8 sequence at s, or 0 if invalid/truncated.
    static size_t utf8Len(const unsigned char* s) {
        const unsigned char c = s[0];
        if (c < 0x80u) return 1u;
        auto cont = [](unsigned char b) { return (b & 0xC0u) == 0x80u; };
        if (c >= 0xC2u && c <= 0xDFu) return cont(s[1]) ? 2u : 0u;
        if (c >= 0xE0u && c <= 0xEFu) {
            if (!cont(s[1]) || !cont(s[2])) return 0u;
            if (c == 0xE0u && s[1] < 0xA0u) return 0u;
            if (c == 0xEDu && s[1] > 0x9Fu) return 0u;
            return 3u;
        }
        if (c >= 0xF0u && c <= 0xF4u) {
            if (!cont(s[1]) || !cont(s[2]) || !cont(s[3])) return 0u;
            if (c == 0xF0u && s[1] < 0x90u) return 0u;
            if (c == 0xF4u && s[1] > 0x8Fu) return 0u;
            return 4u;
        }
        return 0u;
    }

    void hex4(unsigned v) {
        static const char kHex[] = "0123456789abcdef";
        put('\\');
        put('u');
        put(kHex[(v >> 12u) & 0xFu]);
        put(kHex[(v >> 8u) & 0xFu]);
        put(kHex[(v >> 4u) & 0xFu]);
        put(kHex[v & 0xFu]);
    }

    void string(const char* s) {
        put('"');
        if (s) {
            const unsigned char* p = reinterpret_cast<const unsigned char*>(s);
            while (*p != 0u && ok_) {
                const unsigned char c = *p;
                if (c == '"' || c == '\\') {
                    put('\\');
                    put(static_cast<char>(c));
                    ++p;
                } else if (c == '\n') {
                    put('\\'); put('n'); ++p;
                } else if (c == '\r') {
                    put('\\'); put('r'); ++p;
                } else if (c == '\t') {
                    put('\\'); put('t'); ++p;
                } else if (c == '\b') {
                    put('\\'); put('b'); ++p;
                } else if (c == '\f') {
                    put('\\'); put('f'); ++p;
                } else if (c < 0x20u || c == 0x7Fu) {
                    hex4(c);
                    ++p;
                } else if (c < 0x80u) {
                    put(static_cast<char>(c));
                    ++p;
                } else {
                    const size_t n = utf8Len(p);
                    if (n == 0u) {
                        hex4(0xFFFDu);  // replacement character for invalid bytes
                        ++p;
                    } else {
                        for (size_t i = 0; i < n; ++i) put(static_cast<char>(p[i]));
                        p += n;
                    }
                }
            }
        }
        put('"');
    }

    SinkFn sink_ = nullptr;
    void* ctx_ = nullptr;
    size_t len_ = 0u;
    uint32_t hasItem_ = 0u;
    uint8_t depth_ = 0u;
    bool afterKey_ = false;
    bool ok_ = false;
    char buf_[N];
};

}  // namespace services

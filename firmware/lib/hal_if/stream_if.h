#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace hal {

// Platform-independent random-access read-only byte stream (SD / LittleFS / PC FILE / Memory).
class IReadStream {
public:
    virtual ~IReadStream() = default;
    virtual uint32_t size() const = 0;
    virtual size_t readAt(uint32_t offset, uint8_t* dst, size_t len) const = 0;

    // Positive short reads are allowed. Stop on zero rather than spinning
    // or treating a storage failure as the end of a character.
    bool readExact(uint32_t offset, uint8_t* dst, size_t len) const {
        const uint32_t total = size();
        if (!dst || offset > total || len > total - offset) return false;
        while (len) {
            const size_t n = readAt(offset, dst, len);
            if (!n || n > len) return false;
            offset += static_cast<uint32_t>(n);
            dst += n;
            len -= n;
        }
        return true;
    }
};

// Platform-independent random-access read/write byte store for binary index (.ridx).
class IIndexStore {
public:
    virtual ~IIndexStore() = default;
    virtual uint32_t size() const = 0;
    virtual size_t readAt(uint32_t offset, uint8_t* dst, size_t len) const = 0;
    virtual bool writeAt(uint32_t offset, const uint8_t* src, size_t len) = 0;
    virtual bool truncate(uint32_t newSize) = 0;

    // Small, self-contained records. Flash adapters stage and verify before replacing.
    virtual bool replace(const uint8_t* src, size_t len) {
        return writeAt(0, src, len) && truncate(static_cast<uint32_t>(len));
    }
    virtual size_t previous(uint8_t*, size_t) const { return 0; }
};

struct Fnv1a32 {
    static constexpr uint32_t kOffsetBasis = 2166136261u;
    static constexpr uint32_t kPrime = 16777619u;

    uint32_t h = kOffsetBasis;

    void updateByte(uint8_t b) { h = (h ^ b) * kPrime; }
    void update(const void* data, size_t len) {
        const auto* bytes = static_cast<const uint8_t*>(data);
        while (len--) h = (h ^ *bytes++) * kPrime;
    }
    void updateStr(const char* s, uint8_t sep = 0x1Fu) {
        if (s) {
            while (*s) updateByte(static_cast<uint8_t>(*s++));
        }
        updateByte(sep);
    }
    uint32_t value() const { return h; }
};

inline uint32_t checksum32(const void* data, size_t len) {
    Fnv1a32 hasher;
    hasher.update(data, len);
    return hasher.value();
}

// Load a durable dual-copy record from primary storage, falling back to previous() backup.
template <typename DecodeFn>
inline bool loadWithBackup(const IIndexStore& store, uint8_t* buf, size_t cap, DecodeFn&& decode) {
    const size_t n1 = store.readAt(0, buf, cap);
    if (n1 > 0 && decode(n1)) return true;
    const size_t n2 = store.previous(buf, cap);
    return n2 > 0 && decode(n2);
}

// Zero-dependency in-memory read stream (ideal for unit tests and built-in sample texts).
class MemoryReadStream : public IReadStream {
public:
    MemoryReadStream() = default;
    MemoryReadStream(const char* data, size_t len)
        : data_(reinterpret_cast<const uint8_t*>(data)), size_(static_cast<uint32_t>(len)) {}
    explicit MemoryReadStream(const char* cstr)
        : data_(reinterpret_cast<const uint8_t*>(cstr)),
          size_(cstr ? static_cast<uint32_t>(std::strlen(cstr)) : 0u) {}

    uint32_t size() const override { return size_; }
    size_t readAt(uint32_t offset, uint8_t* dst, size_t len) const override {
        if (!data_ || !dst || offset >= size_ || len == 0) return 0;
        const uint32_t avail = size_ - offset;
        const size_t n = (len < avail) ? len : static_cast<size_t>(avail);
        std::memcpy(dst, data_ + offset, n);
        return n;
    }

private:
    const uint8_t* data_ = nullptr;
    uint32_t size_ = 0;
};

}  // namespace hal

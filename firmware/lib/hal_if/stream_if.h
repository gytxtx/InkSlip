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

inline uint32_t checksum32(const void* data, size_t len) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    uint32_t h = 2166136261u;
    while (len--) h = (h ^ *bytes++) * 16777619u;
    return h;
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

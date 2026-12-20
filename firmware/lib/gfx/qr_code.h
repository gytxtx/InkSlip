#pragma once

#include <cstddef>
#include <cstdint>

namespace gfx {

// Compact zero-heap ISO/IEC 18004 QR Code encoder (Versions 1..5, Byte mode, ECC-L).
// Supports payloads up to 106 bytes (covers Wi-Fi WPA credentials and IPv4 URLs).
class QrCode {
public:
    static constexpr uint8_t kMaxVersion = 5;
    static constexpr uint8_t kMaxSize = 4 * kMaxVersion + 17;  // 37x37
    static constexpr size_t kMaxBytes = 106;
    static constexpr size_t kGridBytes = (static_cast<size_t>(kMaxSize) * kMaxSize + 7u) / 8u;

    // Encode UTF-8/ASCII payload into a QR symbol. Returns false if empty or > kMaxBytes.
    bool encode(const char* text);
    bool encode(const uint8_t* data, size_t len);

    bool valid() const { return size_ >= 21 && size_ <= kMaxSize; }
    uint8_t size() const { return size_; }
    uint8_t version() const { return version_; }

    // Returns true if module (x, y) is dark (black ink).
    bool module(uint8_t x, uint8_t y) const;

    // Format standard WIFI:T:WPA;S:<ssid>;P:<pass>;; payload with proper escaping.
    // Returns false if ssid is empty or output buffer is too small.
    static bool formatWifiPayload(const char* ssid, const char* pass,
                                  char* out, size_t outCap);

private:
    void clearGrid();
    void setModule(uint8_t x, uint8_t y, bool dark);
    bool isFunction(uint8_t x, uint8_t y) const;
    void setFunction(uint8_t x, uint8_t y, bool dark);
    void drawFinder(uint8_t cx, uint8_t cy);
    void drawAlignment(uint8_t cx, uint8_t cy);
    void drawFormatBits(uint8_t mask);
    void applyMask(uint8_t mask);
    uint32_t penaltyScore() const;

    uint8_t version_ = 0;
    uint8_t size_ = 0;
    uint8_t modules_[kGridBytes]{};
    uint8_t functionMask_[kGridBytes]{};
};

}  // namespace gfx

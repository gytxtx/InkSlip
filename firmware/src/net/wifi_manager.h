#pragma once

#include <cstddef>
#include <cstddef>
#include <cstdint>

namespace net {

// Non-blocking Wi-Fi bring-up for TransferMode: try STA with the configured network, fall
// back to a WPA2 SoftAP (random SSID suffix and password) on timeout or when no network is
// configured. Heap-owned by the transfer session; no globals.
class WifiManager {
public:
    enum class Mode : uint8_t { kOff, kStaConnecting, kSta, kAp };

    static constexpr uint32_t kStaTimeoutMs = 15000u;
    static constexpr size_t kMaxScanNetworks = 12u;

    struct ScanNetwork {
        char ssid[33]{};
        int32_t rssi = 0;
        uint8_t channel = 0;
        bool encrypted = false;
    };

    void start(const char* ssid, const char* pass, uint32_t nowMs);
    // Returns true when mode() changed.
    bool tick(uint32_t nowMs);
    void stop();
    size_t scan(ScanNetwork* out, size_t maxNetworks) const;

    Mode mode() const { return mode_; }
    const char* apSsid() const { return apSsid_; }
    const char* apPass() const { return apPass_; }
    const char* staSsid() const { return staSsid_; }
    const char* ip() const { return ip_; }

private:
    void startAp();

    Mode mode_ = Mode::kOff;
    uint32_t deadlineMs_ = 0u;
    char apSsid_[20] = {};
    char staSsid_[33] = {};
    char apPass_[12] = {};
    char ip_[16] = {};
};

}  // namespace net

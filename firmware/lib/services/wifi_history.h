#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "interfaces.h"
#include "record_store.h"

namespace services {

struct WifiSavedNetwork {
    char ssid[33];
    char pass[65];
};

// Bounded Wi-Fi credential history stored atomically at /var/state/wifi.bin.
// The object itself is the serialized record so embedded callers can keep it in
// their session storage without a second stack copy (ESP8266 4 KB stack bound).
class WifiHistory {
public:
    static constexpr uint32_t kMagic = 0x57494649u;  // "WIFI"
    static constexpr uint16_t kVersion = 1u;
    static constexpr uint8_t kMaxSavedNetworks = 4u;
    static constexpr uint8_t kNoActive = 0xFFu;

    uint32_t magic;
    uint16_t version;
    uint8_t count;
    uint8_t activeIndex;
    WifiSavedNetwork entries[kMaxSavedNetworks];
    uint32_t checksum;

    void reset() {
        std::memset(this, 0, sizeof(*this));
        magic = kMagic;
        version = kVersion;
        activeIndex = kNoActive;
    }

    static bool validSsid(const char* ssid) {
        if (!ssid) return false;
        const size_t len = std::strlen(ssid);
        if (len == 0u || len >= sizeof(WifiSavedNetwork::ssid)) return false;
        for (size_t i = 0; i < len; ++i) {
            const unsigned char c = static_cast<unsigned char>(ssid[i]);
            if (c < 0x20u || c == 0x7Fu) return false;
        }
        return true;
    }

    static bool validPass(const char* pass) {
        if (!pass) return true;
        const size_t len = std::strlen(pass);
        if (len >= sizeof(WifiSavedNetwork::pass)) return false;
        for (size_t i = 0; i < len; ++i) {
            const unsigned char c = static_cast<unsigned char>(pass[i]);
            if (c < 0x20u || c == 0x7Fu) return false;
        }
        return true;
    }

    // Structure-only validation (checksum is owned by WifiHistoryStore).
    bool structureValid() const {
        if (magic != kMagic || version != kVersion || count > kMaxSavedNetworks) return false;
        if (activeIndex != kNoActive && activeIndex >= count) return false;
        for (uint8_t i = 0; i < count; ++i) {
            const WifiSavedNetwork& e = entries[i];
            if (e.ssid[sizeof(e.ssid) - 1u] != '\0') return false;
            if (e.pass[sizeof(e.pass) - 1u] != '\0') return false;
            if (!validSsid(e.ssid) || !validPass(e.pass)) return false;
            for (uint8_t j = 0; j < i; ++j) {
                if (std::strcmp(entries[j].ssid, e.ssid) == 0) return false;
            }
        }
        return true;
    }

    int find(const char* ssid) const {
        if (!ssid || !ssid[0]) return -1;
        for (uint8_t i = 0; i < count && i < kMaxSavedNetworks; ++i) {
            if (std::strcmp(entries[i].ssid, ssid) == 0) return static_cast<int>(i);
        }
        return -1;
    }

    const WifiSavedNetwork* active() const {
        return activeIndex < count ? &entries[activeIndex] : nullptr;
    }

    const WifiSavedNetwork* at(uint8_t index) const {
        return index < count ? &entries[index] : nullptr;
    }

    // Adds or updates a credential pair. When the bounded list is full the oldest
    // non-active entry is evicted so the selected network is never silently lost.
    bool remember(const char* ssid, const char* pass) {
        if (!validSsid(ssid)) return false;
        const char* safePass = pass ? pass : "";
        if (!validPass(safePass)) return false;

        const int existing = find(ssid);
        if (existing >= 0) {
            WifiSavedNetwork& e = entries[existing];
            std::memset(e.pass, 0, sizeof(e.pass));
            std::memcpy(e.pass, safePass, std::strlen(safePass) + 1u);
            return true;
        }

        if (count >= kMaxSavedNetworks) {
            uint8_t victim = 0u;
            if (activeIndex == 0u) {
                victim = 1u;
            } else {
                for (uint8_t i = 0; i < count; ++i) {
                    if (i != activeIndex) {
                        victim = i;
                        break;
                    }
                }
            }
            for (uint8_t i = victim; i + 1u < count; ++i) {
                entries[i] = entries[i + 1u];
            }
            if (activeIndex != kNoActive && activeIndex > victim) --activeIndex;
            --count;
        }

        WifiSavedNetwork& e = entries[count++];
        std::memset(&e, 0, sizeof(e));
        std::memcpy(e.ssid, ssid, std::strlen(ssid) + 1u);
        std::memcpy(e.pass, safePass, std::strlen(safePass) + 1u);
        return true;
    }

    // Selects a saved network. An empty/null SSID clears the active selection.
    bool select(const char* ssid) {
        if (!ssid || !ssid[0]) {
            activeIndex = kNoActive;
            return true;
        }
        const int idx = find(ssid);
        if (idx < 0) return false;
        activeIndex = static_cast<uint8_t>(idx);
        return true;
    }

    bool forget(const char* ssid) {
        const int idx = find(ssid);
        if (idx < 0) return false;
        const uint8_t pos = static_cast<uint8_t>(idx);
        for (uint8_t i = pos; i + 1u < count; ++i) {
            entries[i] = entries[i + 1u];
        }
        --count;
        std::memset(&entries[count], 0, sizeof(entries[count]));
        if (activeIndex == pos) {
            activeIndex = kNoActive;
        } else if (activeIndex != kNoActive && activeIndex > pos) {
            --activeIndex;
        }
        return true;
    }

    // Reconciles the legacy/selected config fields (wifiSsid/wifiPass) with the
    // saved list. Returns true when the stored history needs to be rewritten.
    bool syncWithConfig(const char* ssid, const char* pass) {
        if (!ssid || !ssid[0]) {
            if (activeIndex == kNoActive) return false;
            activeIndex = kNoActive;
            return true;
        }
        if (!validSsid(ssid)) return false;

        bool changed = false;
        int idx = find(ssid);
        if (idx < 0) {
            if (!remember(ssid, pass)) return false;
            idx = find(ssid);
            changed = true;
        } else if (pass && validPass(pass) && std::strcmp(entries[idx].pass, pass) != 0) {
            std::memset(entries[idx].pass, 0, sizeof(entries[idx].pass));
            std::memcpy(entries[idx].pass, pass, std::strlen(pass) + 1u);
            changed = true;
        }
        if (idx < 0) return changed;
        if (activeIndex != static_cast<uint8_t>(idx)) {
            activeIndex = static_cast<uint8_t>(idx);
            changed = true;
        }
        return changed;
    }
};

inline bool shouldStartWifiSta(bool autoConnect, const char* ssid) {
    return autoConnect && ssid && ssid[0] != '\0';
}

class WifiHistoryStore {
public:
    static uint32_t computeChecksum(const WifiHistory& history) {
        return core::checksum32(reinterpret_cast<const uint8_t*>(&history),
                                sizeof(WifiHistory) - sizeof(history.checksum));
    }

    static bool load(const core::IRecordStore& store, WifiHistory& out) {
        auto decode = [&](size_t got) -> bool {
            return got == sizeof(WifiHistory) && out.structureValid() &&
                   out.checksum == computeChecksum(out);
        };
        if (!vfs::loadWithBackup(store, reinterpret_cast<uint8_t*>(&out), sizeof(out), decode)) {
            out.reset();
            return false;
        }
        return true;
    }

    static bool save(core::IRecordStore& store, WifiHistory& history) {
        if (!history.structureValid()) return false;
        history.checksum = computeChecksum(history);
        return store.replace(reinterpret_cast<const uint8_t*>(&history), sizeof(history));
    }
};

}  // namespace services

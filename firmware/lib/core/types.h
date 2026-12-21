#pragma once

#include <cstddef>
#include <cstdint>

namespace core {

struct Rect {
    int16_t x = 0;
    int16_t y = 0;
    int16_t w = 0;
    int16_t h = 0;

    constexpr bool empty() const { return w <= 0 || h <= 0; }
    constexpr int16_t right() const { return static_cast<int16_t>(x + w); }
    constexpr int16_t bottom() const { return static_cast<int16_t>(y + h); }

    constexpr bool intersects(Rect other) const {
        if (empty() || other.empty()) return false;
        return x < other.right() && right() > other.x &&
               y < other.bottom() && bottom() > other.y;
    }

    constexpr Rect intersect(Rect other) const {
        if (!intersects(other)) return {};
        const int16_t nx = x > other.x ? x : other.x;
        const int16_t ny = y > other.y ? y : other.y;
        const int16_t nr = right() < other.right() ? right() : other.right();
        const int16_t nb = bottom() < other.bottom() ? bottom() : other.bottom();
        return {nx, ny, static_cast<int16_t>(nr - nx), static_cast<int16_t>(nb - ny)};
    }

    constexpr Rect unite(Rect other) const {
        if (empty()) return other;
        if (other.empty()) return *this;
        const int16_t nx = x < other.x ? x : other.x;
        const int16_t ny = y < other.y ? y : other.y;
        const int16_t nr = right() > other.right() ? right() : other.right();
        const int16_t nb = bottom() > other.bottom() ? bottom() : other.bottom();
        return {nx, ny, static_cast<int16_t>(nr - nx), static_cast<int16_t>(nb - ny)};
    }

    constexpr Rect inset(int16_t pad) const {
        const int16_t nw = static_cast<int16_t>(w - 2 * pad);
        const int16_t nh = static_cast<int16_t>(h - 2 * pad);
        if (nw <= 0 || nh <= 0) return {};
        return {static_cast<int16_t>(x + pad), static_cast<int16_t>(y + pad), nw, nh};
    }

    constexpr Rect clampTo(int16_t maxW, int16_t maxH) const {
        return intersect({0, 0, maxW, maxH});
    }

    constexpr bool operator==(Rect other) const {
        return x == other.x && y == other.y && w == other.w && h == other.h;
    }
    constexpr bool operator!=(Rect other) const { return !(*this == other); }
};

enum class RefreshMode : uint8_t {
    kNone = 0,
    kPartialRect = 1,
    kPartialFull = 2,
    kFullClean = 3,
};

enum class AppId : uint8_t {
    kLauncher = 0,
    kReader = 1,
    kFiles = 2,
    kClock = 3,
    kWeather = 4,
    kTransfer = 5,
    kSettings = 6,
};

enum class SleepPolicy : uint8_t {
    kNever = 0,
    kDesk = 1,      // Clock / Weather: no auto-sleep, deeper idle polling
    kReader = 2,    // Uses full configured autoSleepMinutes
    kFiles = 3,     // Capped at min(autoSleepMinutes, 5)
    kMenu = 4,      // Capped at min(autoSleepMinutes, 3)
    kTransfer = 5,  // Driven by authenticated HTTP session expiry, not button idle
};

enum class SleepReason : uint8_t {
    kManual = 0,
    kIdleTimeout = 1,
    kLowBattery = 2,
};

// Compile-time / board capability flags for AppRegistry filtering (ADR-0001 / ADR-0010).
using BoardCaps = uint32_t;
inline constexpr BoardCaps kCapNone = 0u;
inline constexpr BoardCaps kCapSd = 1u << 0;
inline constexpr BoardCaps kCapRtc = 1u << 1;
inline constexpr BoardCaps kCapTempHumi = 1u << 2;
inline constexpr BoardCaps kCapWifi = 1u << 3;
inline constexpr BoardCaps kCapLargeDisplay = 1u << 4;
inline constexpr BoardCaps kCapTouch = 1u << 5;

// FNV-1a 32-bit checksum for RecordStore integrity and VFS path hashing.
inline uint32_t checksum32Update(uint32_t hash, const uint8_t* data, size_t len) {
    if (!data) return hash;
    for (size_t i = 0; i < len; ++i) {
        hash ^= data[i];
        hash *= 16777619u;
    }
    return hash;
}

inline uint32_t checksum32(const uint8_t* data, size_t len) {
    return checksum32Update(2166136261u, data, len);
}

inline uint32_t fnv1a32(const char* str) {
    uint32_t hash = 2166136261u;
    if (!str) return hash;
    for (const auto* p = reinterpret_cast<const uint8_t*>(str); *p != 0u; ++p) {
        hash ^= *p;
        hash *= 16777619u;
    }
    return hash;
}

}  // namespace core

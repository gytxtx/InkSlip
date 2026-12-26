#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "progmem.h"
#include "types.h"

namespace vfs {

//精简 Linux FHS 路径规范 (ADR-0009)
inline constexpr char kConfigPath[] = "/etc/config.cfg";
inline constexpr char kConfigTmpPath[] = "/etc/config.cfg.tmp";
inline constexpr char kConfigBackupPath[] = "/etc/config.cfg.bak";
inline constexpr char kSystemFontsDir[] = "/usr/fonts";
inline constexpr char kSystemDefaultFont[] = "/usr/fonts/fusion12.rfnt";
inline constexpr char kSystemDefaultFontTmp[] = "/usr/fonts/.fusion12.tmp";
inline constexpr char kStateDir[] = "/var/state";
inline constexpr char kBookStateDir[] = "/var/state/books";
inline constexpr char kWeatherStatePath[] = "/var/state/weather.bin";
inline constexpr char kMemoSlipStatePath[] = "/var/state/memo.bin";
inline constexpr char kWallpaperStatePath[] = "/var/state/wallpaper.bin";
inline constexpr char kWifiHistoryStatePath[] = "/var/state/wifi.bin";
inline constexpr char kCacheDir[] = "/var/cache";
inline constexpr char kPageIndexDir[] = "/var/cache/idx";
inline constexpr char kBooksDir[] = "/books";
inline constexpr char kFontsDir[] = "/fonts";
inline constexpr char kFontsDefaultFont[] = "/fonts/fusion12.rfnt";
inline constexpr char kSdMountPrefix[] = "/mnt/mmcblk0p";
inline constexpr uint8_t kMaxSdPartitions = 4u;

inline bool formatSdPartitionPath(uint8_t number, char* out, size_t cap) {
    if (!out || cap == 0u || number == 0u) return false;
    const int written = std::snprintf(out, cap, "%s%u", kSdMountPrefix, static_cast<unsigned>(number));
    return written > 0 && static_cast<size_t>(written) < cap;
}

// Parses "/mnt/mmcblk0pN[/...]" strictly; returns false for /mnt itself, /mnt/sd and forged suffixes.
inline bool parseSdPartitionPath(const char* normalizedPath, uint8_t* numberOut = nullptr) {
    if (!normalizedPath) return false;
    const size_t prefixLen = sizeof(kSdMountPrefix) - 1u;
    if (std::strncmp(normalizedPath, kSdMountPrefix, prefixLen) != 0) return false;
    const char* p = normalizedPath + prefixLen;
    if (*p < '1' || *p > '9') return false;
    uint16_t value = 0u;
    while (*p >= '0' && *p <= '9') {
        value = static_cast<uint16_t>(value * 10u + static_cast<uint16_t>(*p - '0'));
        if (value > 255u) return false;
        ++p;
    }
    if (*p != '\0' && *p != '/') return false;
    if (numberOut) *numberOut = static_cast<uint8_t>(value);
    return value > 0u;
}

inline bool isSdPartitionRoot(const char* normalizedPath) {
    if (!normalizedPath) return false;
    const size_t prefixLen = sizeof(kSdMountPrefix) - 1u;
    if (std::strncmp(normalizedPath, kSdMountPrefix, prefixLen) != 0) return false;
    const char* p = normalizedPath + prefixLen;
    if (*p < '1' || *p > '9') return false;
    uint16_t value = 0u;
    while (*p >= '0' && *p <= '9') {
        value = static_cast<uint16_t>(value * 10u + static_cast<uint16_t>(*p - '0'));
        if (value > 255u) return false;
        ++p;
    }
    return value > 0u && *p == '\0';
}

// Normalize a VFS path into canonical form:
// - Must start with '/' (or relative is rejected)
// - Collapses repeated '/' and removes '.' segments
// - Rejects '..', backslashes, control characters, and overflow
// - No trailing '/' except for root "/"
inline bool normalizePath(const char* raw, char* out, size_t cap) {
    if (!raw || !out || cap < 2u) return false;
    if (raw[0] != '/') return false;

    size_t outLen = 0;
    const char* p = raw;
    while (*p != '\0') {
        while (*p == '/') ++p;
        if (*p == '\0') break;

        const char* segStart = p;
        while (*p != '\0' && *p != '/') {
            const unsigned char c = static_cast<unsigned char>(*p);
            if (c < 0x20u || c == '\\') return false;
            ++p;
        }
        const size_t segLen = static_cast<size_t>(p - segStart);
        if (segLen == 1u && segStart[0] == '.') continue;
        if (segLen == 2u && segStart[0] == '.' && segStart[1] == '.') return false;

        if (outLen + 1u + segLen >= cap) return false;
        out[outLen++] = '/';
        std::memcpy(out + outLen, segStart, segLen);
        outLen += segLen;
    }

    if (outLen == 0u) {
        out[0] = '/';
        out[1] = '\0';
    } else {
        out[outLen] = '\0';
    }
    return true;
}

inline bool pathHasPrefix(const char* normalizedPath, const char* prefix) {
    if (!normalizedPath || !prefix) return false;
    const size_t plen = std::strlen(prefix);
    if (plen == 1u && prefix[0] == '/') return normalizedPath[0] == '/';
    if (std::strncmp(normalizedPath, prefix, plen) != 0) return false;
    return normalizedPath[plen] == '\0' || normalizedPath[plen] == '/';
}

// User-visible roots exposed to FileBrowser and generic /api/fs endpoints (ADR-0009).
inline bool isUserVisiblePath(const char* normalizedPath) {
    return pathHasPrefix(normalizedPath, kBooksDir) ||
           pathHasPrefix(normalizedPath, kFontsDir) ||
           parseSdPartitionPath(normalizedPath);
}

// System-internal directories isolated from FileBrowser and generic /api/fs writes.
inline bool isProtectedSystemPath(const char* normalizedPath) {
    return pathHasPrefix(normalizedPath, "/etc") ||
           pathHasPrefix(normalizedPath, "/usr") ||
           pathHasPrefix(normalizedPath, "/var");
}

inline const char* baseName(const char* normalizedPath) {
    if (!normalizedPath || !normalizedPath[0]) return "";
    const char* slash = std::strrchr(normalizedPath, '/');
    return slash ? (slash + 1) : normalizedPath;
}

inline bool parentDir(const char* normalizedPath, char* out, size_t cap) {
    if (!normalizedPath || !out || cap < 2u || normalizedPath[0] != '/') return false;
    const char* slash = std::strrchr(normalizedPath, '/');
    if (!slash || slash == normalizedPath) {
        out[0] = '/';
        out[1] = '\0';
        return true;
    }
    const size_t len = static_cast<size_t>(slash - normalizedPath);
    if (len + 1u > cap) return false;
    std::memcpy(out, normalizedPath, len);
    out[len] = '\0';
    return true;
}

inline bool joinPath(const char* dir, const char* name, char* out, size_t cap) {
    if (!dir || !name || !name[0] || !out || cap < 2u) return false;
    char raw[192];
    if (std::strcmp(dir, "/") == 0) {
        const int n = std::snprintf(raw, sizeof(raw), "/%s", name);
        if (n <= 0 || static_cast<size_t>(n) >= sizeof(raw)) return false;
    } else {
        const int n = std::snprintf(raw, sizeof(raw), "%s/%s", dir, name);
        if (n <= 0 || static_cast<size_t>(n) >= sizeof(raw)) return false;
    }
    return normalizePath(raw, out, cap);
}

inline bool bookStatePath(const char* bookVfsPath, char* out, size_t cap) {
    if (!bookVfsPath || !bookVfsPath[0] || !out) return false;
    const uint32_t h = core::fnv1a32(bookVfsPath);
    const int n = INKSLIP_SNPRINTF_P(out, cap, INKSLIP_PSTR("%s/%08lx.state"), kBookStateDir, static_cast<unsigned long>(h));
    return n > 0 && static_cast<size_t>(n) < cap;
}

inline bool bookStatePathByIdentity(uint32_t contentKey, uint32_t fileSize, char* out, size_t cap) {
    if (!out) return false;
    const int n = INKSLIP_SNPRINTF_P(out, cap, INKSLIP_PSTR("%s/c%08lx_%08lx.state"), kBookStateDir,
                                     static_cast<unsigned long>(contentKey),
                                     static_cast<unsigned long>(fileSize));
    return n > 0 && static_cast<size_t>(n) < cap;
}

inline bool pageIndexPath(const char* bookVfsPath, char* out, size_t cap) {
    if (!bookVfsPath || !bookVfsPath[0] || !out) return false;
    const uint32_t h = core::fnv1a32(bookVfsPath);
    const int n = INKSLIP_SNPRINTF_P(out, cap, INKSLIP_PSTR("%s/%08lx.ridx"), kPageIndexDir, static_cast<unsigned long>(h));
    return n > 0 && static_cast<size_t>(n) < cap;
}

inline bool pageIndexPathByIdentity(uint32_t contentKey, uint32_t fileSize, char* out, size_t cap) {
    if (!out) return false;
    const int n = INKSLIP_SNPRINTF_P(out, cap, INKSLIP_PSTR("%s/c%08lx_%08lx.ridx"), kPageIndexDir,
                                     static_cast<unsigned long>(contentKey),
                                     static_cast<unsigned long>(fileSize));
    return n > 0 && static_cast<size_t>(n) < cap;
}

inline bool hasExtensionIgnoreCase(const char* path, const char* ext) {
    if (!path || !ext) return false;
    const size_t plen = std::strlen(path);
    const size_t elen = std::strlen(ext);
    if (plen < elen) return false;
    const char* tail = path + (plen - elen);
    for (size_t i = 0; i < elen; ++i) {
        char a = tail[i];
        char b = ext[i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

}  // namespace vfs

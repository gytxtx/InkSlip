#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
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
inline constexpr char kCacheDir[] = "/var/cache";
inline constexpr char kPageIndexDir[] = "/var/cache/idx";
inline constexpr char kBooksDir[] = "/books";
inline constexpr char kFontsDir[] = "/fonts";
inline constexpr char kFontsDefaultFont[] = "/fonts/fusion12.rfnt";
inline constexpr char kSdMountPoint[] = "/mnt/sd";
inline constexpr char kSdBooksDir[] = "/mnt/sd/books";
inline constexpr char kSdFontsDir[] = "/mnt/sd/fonts";
inline constexpr char kSdDefaultFont[] = "/mnt/sd/fonts/fusion12.rfnt";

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
           pathHasPrefix(normalizedPath, kSdMountPoint);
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
    const int n = std::snprintf(out, cap, "%s/%08lx.state", kBookStateDir, static_cast<unsigned long>(h));
    return n > 0 && static_cast<size_t>(n) < cap;
}

inline bool bookStatePathByIdentity(uint32_t contentKey, uint32_t fileSize, char* out, size_t cap) {
    if (!out) return false;
    const int n = std::snprintf(out, cap, "%s/c%08lx_%08lx.state", kBookStateDir,
                                static_cast<unsigned long>(contentKey),
                                static_cast<unsigned long>(fileSize));
    return n > 0 && static_cast<size_t>(n) < cap;
}

inline bool pageIndexPath(const char* bookVfsPath, char* out, size_t cap) {
    if (!bookVfsPath || !bookVfsPath[0] || !out) return false;
    const uint32_t h = core::fnv1a32(bookVfsPath);
    const int n = std::snprintf(out, cap, "%s/%08lx.ridx", kPageIndexDir, static_cast<unsigned long>(h));
    return n > 0 && static_cast<size_t>(n) < cap;
}

inline bool pageIndexPathByIdentity(uint32_t contentKey, uint32_t fileSize, char* out, size_t cap) {
    if (!out) return false;
    const int n = std::snprintf(out, cap, "%s/c%08lx_%08lx.ridx", kPageIndexDir,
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

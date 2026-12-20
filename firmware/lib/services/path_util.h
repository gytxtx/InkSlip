#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace services {

// Platform-free ASCII case-folding, path safety, extension, and system-directory policy.
struct PathUtil {
    static char toLowerAscii(char c) {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    }

    static bool equalsIgnoreCase(const char* a, const char* b) {
        if (!a || !b) return false;
        while (*a && *b) {
            if (toLowerAscii(*a++) != toLowerAscii(*b++)) return false;
        }
        return *a == '\0' && *b == '\0';
    }

    static bool startsWithIgnoreCase(const char* s, const char* prefix) {
        if (!s || !prefix) return false;
        while (*prefix) {
            if (*s == '\0' || toLowerAscii(*s++) != toLowerAscii(*prefix++)) return false;
        }
        return true;
    }

    static bool hasExtIgnoreCase(const char* name, const char* ext) {
        if (!name || !ext) return false;
        const size_t nLen = std::strlen(name);
        const size_t eLen = std::strlen(ext);
        if (nLen <= eLen) return false;
        const char* tail = name + (nLen - eLen);
        for (size_t i = 0; i < eLen; ++i) {
            if (toLowerAscii(tail[i]) != toLowerAscii(ext[i])) return false;
        }
        return true;
    }

    static const char* baseName(const char* path) {
        if (!path) return "";
        const char* slash = std::strrchr(path, '/');
        return slash ? (slash + 1) : path;
    }

    static bool isSafeFileName(const char* name, size_t maxLen = 60u) {
        if (!name || name[0] == '\0' || name[0] == '.' || std::strstr(name, "..") ||
            std::strpbrk(name, "/\\:*?\"<>|")) {
            return false;
        }
        const size_t len = std::strlen(name);
        if (len == 0 || len >= maxLen) return false;
        for (size_t i = 0; i < len; ++i) {
            if (static_cast<unsigned char>(name[i]) < 32u) return false;
        }
        // Reject internal transient / soft-delete extensions as user filenames.
        if (hasExtIgnoreCase(name, ".part") || hasExtIgnoreCase(name, ".tmp") ||
            hasExtIgnoreCase(name, ".del")) {
            return false;
        }
        return true;
    }

    // Validates normalized absolute path (e.g. "/", "/books", "/books/foo.txt").
    static bool isSafeAbsolutePath(const char* path, size_t maxLen = 96u, bool allowRoot = true) {
        if (!path || path[0] != '/') return false;
        const size_t len = std::strlen(path);
        if (len >= maxLen) return false;
        if (len == 1) return allowRoot;
        if (path[len - 1] == '/') return false;
        if (std::strstr(path, "//") || std::strstr(path, "/.") || std::strstr(path, "..")) {
            return false;
        }
        for (size_t i = 0; i < len; ++i) {
            const unsigned char c = static_cast<unsigned char>(path[i]);
            if (c < 32u || c == '\\' || c == ':' || c == '*' || c == '?' ||
                c == '"' || c == '<' || c == '>' || c == '|') {
                return false;
            }
        }
        return true;
    }

    // Protected internal/system paths (case-insensitive to cover FAT32 SD variants like /System).
    static bool isProtectedPath(const char* path) {
        if (!path) return true;
        return equalsIgnoreCase(path, "/config") || startsWithIgnoreCase(path, "/config/") ||
               equalsIgnoreCase(path, "/idx") || startsWithIgnoreCase(path, "/idx/") ||
               equalsIgnoreCase(path, "/system") || startsWithIgnoreCase(path, "/system/");
    }

    // Hidden / system directory names skipped during library/file browsing.
    static bool isHiddenOrSystemDirName(const char* name) {
        if (!name || name[0] == '\0' || name[0] == '.') return true;
        return equalsIgnoreCase(name, "System Volume Information") ||
               equalsIgnoreCase(name, "FOUND.000") ||
               equalsIgnoreCase(name, "idx") ||
               equalsIgnoreCase(name, "config") ||
               equalsIgnoreCase(name, "system");
    }
};

}  // namespace services

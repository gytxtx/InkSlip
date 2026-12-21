#include "file_browser.h"
#include "fhs_paths.h"

#include <cstdio>
#include <cstring>

namespace vfs {

namespace {

int strCaseCmp(const char* a, const char* b) {
    while (*a && *b) {
        char ca = *a++;
        char cb = *b++;
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
        if (ca != cb) return static_cast<unsigned char>(ca) - static_cast<unsigned char>(cb);
    }
    return static_cast<unsigned char>(*a) - static_cast<unsigned char>(*b);
}

bool entryLess(const core::VfsDirEntry& a, const core::VfsDirEntry& b) {
    if (a.isDir != b.isDir) return a.isDir;
    return strCaseCmp(a.name, b.name) < 0;
}

}  // namespace

bool FileBrowser::isProtectedRootItself(const char* norm) {
    return std::strcmp(norm, kBooksDir) == 0 ||
           std::strcmp(norm, kFontsDir) == 0 ||
           std::strcmp(norm, kSdMountPoint) == 0;
}

void FileBrowser::sortEntries(core::VfsDirEntry* entries, size_t count) {
    // Insertion sort: zero extra memory, optimal for small embedded directory slices.
    for (size_t i = 1; i < count; ++i) {
        const core::VfsDirEntry key = entries[i];
        size_t j = i;
        while (j > 0 && entryLess(key, entries[j - 1])) {
            entries[j] = entries[j - 1];
            --j;
        }
        entries[j] = key;
    }
}

size_t FileBrowser::list(const char* vfsPath, core::VfsDirEntry* out, size_t maxEntries,
                         const char* extFilter) const {
    if (!out || maxEntries == 0u) return 0u;
    char norm[MountTable::kMaxPathLen];
    if (!normalizePath(vfsPath, norm, sizeof(norm))) return 0u;

    // Virtual root exposes only allowed user roots (never /etc, /usr, /var).
    if (std::strcmp(norm, "/") == 0) {
        size_t n = 0;
        const char* roots[] = {"books", "fonts"};
        for (const char* name : roots) {
            if (n >= maxEntries) break;
            out[n] = {};
            std::snprintf(out[n].name, sizeof(out[n].name), "%s", name);
            out[n].isDir = true;
            ++n;
        }
        if (n < maxEntries && vfs_.isMounted(kSdMountPoint)) {
            out[n] = {};
            std::snprintf(out[n].name, sizeof(out[n].name), "%s", "mnt/sd");
            out[n].isDir = true;
            ++n;
        }
        return n;
    }

    if (!isUserVisiblePath(norm)) return 0u;

    const size_t rawCount = vfs_.listDir(norm, out, maxEntries);
    size_t kept = 0;
    for (size_t i = 0; i < rawCount; ++i) {
        // Hide dotfiles and temp/backup artifacts from user file browsing.
        if (out[i].name[0] == '\0' || out[i].name[0] == '.') continue;
        if (!out[i].isDir && extFilter && extFilter[0] != '\0') {
            if (!hasExtensionIgnoreCase(out[i].name, extFilter)) continue;
        }
        if (kept != i) out[kept] = out[i];
        ++kept;
    }
    sortEntries(out, kept);
    return kept;
}

bool FileBrowser::mkdir(const char* vfsPath) {
    char norm[MountTable::kMaxPathLen];
    if (!normalizePath(vfsPath, norm, sizeof(norm))) return false;
    if (!isUserVisiblePath(norm) || isProtectedRootItself(norm)) return false;
    return vfs_.mkdir(norm);
}

bool FileBrowser::rename(const char* oldVfsPath, const char* newVfsPath) {
    char oldNorm[MountTable::kMaxPathLen];
    char newNorm[MountTable::kMaxPathLen];
    if (!normalizePath(oldVfsPath, oldNorm, sizeof(oldNorm)) ||
        !normalizePath(newVfsPath, newNorm, sizeof(newNorm))) {
        return false;
    }
    if (!isUserVisiblePath(oldNorm) || !isUserVisiblePath(newNorm)) return false;
    if (isProtectedRootItself(oldNorm) || isProtectedRootItself(newNorm)) return false;
    return vfs_.rename(oldNorm, newNorm);
}

bool FileBrowser::remove(const char* vfsPath) {
    char norm[MountTable::kMaxPathLen];
    if (!normalizePath(vfsPath, norm, sizeof(norm))) return false;
    if (!isUserVisiblePath(norm) || isProtectedRootItself(norm)) return false;
    return vfs_.remove(norm);
}

}  // namespace vfs

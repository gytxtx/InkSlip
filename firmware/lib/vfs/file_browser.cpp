#include "file_browser.h"
#include "fhs_paths.h"
#include "progmem.h"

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

bool isFoundRecoveryDir(const char* name) {
    // Windows CHKDSK recovery folders: FOUND.000 .. FOUND.999
    if (!name) return false;
    static constexpr char kPrefix[] = "found.";
    for (size_t i = 0u; i < 6u; ++i) {
        char c = name[i];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if (c != kPrefix[i]) return false;
    }
    return name[6] >= '0' && name[6] <= '9' &&
           name[7] >= '0' && name[7] <= '9' &&
           name[8] >= '0' && name[8] <= '9' &&
           name[9] == '\0';
}

int strCaseCmpPgm(const char* ram, const char* pgm) {
    while (*ram) {
        char ca = *ram++;
        char cb = static_cast<char>(INKSLIP_PGM_READ_U8(pgm++));
        if (!cb) return static_cast<unsigned char>(ca);
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
        if (ca != cb) return static_cast<unsigned char>(ca) - static_cast<unsigned char>(cb);
    }
    return -static_cast<int>(INKSLIP_PGM_READ_U8(pgm));
}

bool isHiddenSystemEntry(const core::VfsDirEntry& entry) {
    if (entry.isHidden) return true;
    const char* name = entry.name;
    if (!name || name[0] == '\0' || name[0] == '.') return true;
    if (entry.isDir) {
        if (strCaseCmpPgm(name, INKSLIP_PSTR("System Volume Information")) == 0 ||
            strCaseCmpPgm(name, INKSLIP_PSTR("$RECYCLE.BIN")) == 0 ||
            strCaseCmpPgm(name, INKSLIP_PSTR("RECYCLER")) == 0 ||
            strCaseCmpPgm(name, INKSLIP_PSTR("Recycled")) == 0 ||
            strCaseCmpPgm(name, INKSLIP_PSTR("LOST.DIR")) == 0 ||
            strCaseCmpPgm(name, INKSLIP_PSTR("lost+found")) == 0 ||
            strCaseCmpPgm(name, INKSLIP_PSTR("__MACOSX")) == 0) {
            return true;
        }
        return isFoundRecoveryDir(name);
    }
    return strCaseCmpPgm(name, INKSLIP_PSTR("Thumbs.db")) == 0 ||
           strCaseCmpPgm(name, INKSLIP_PSTR("ehthumbs.db")) == 0 ||
           strCaseCmpPgm(name, INKSLIP_PSTR("ehthumbs_vista.db")) == 0 ||
           strCaseCmpPgm(name, INKSLIP_PSTR("desktop.ini")) == 0 ||
           strCaseCmpPgm(name, INKSLIP_PSTR("pagefile.sys")) == 0 ||
           strCaseCmpPgm(name, INKSLIP_PSTR("hiberfil.sys")) == 0 ||
           strCaseCmpPgm(name, INKSLIP_PSTR("swapfile.sys")) == 0;
}

}  // namespace

bool FileBrowser::isProtectedRootItself(const char* norm) {
    return std::strcmp(norm, kBooksDir) == 0 ||
           std::strcmp(norm, kFontsDir) == 0 ||
           isSdPartitionRoot(norm);
}

size_t FileBrowser::appendMountedSdRoots(core::VfsDirEntry* out, size_t count,
                                         size_t maxEntries) const {
    struct SdRoot {
        char path[32]{};
        uint32_t lba = 0u;
        uint8_t number = 0u;
    };
    SdRoot roots[kMaxSdPartitions]{};
    size_t n = 0u;
    if (sd_) {
        const uint8_t total = sd_->partitionCount();
        for (uint8_t i = 0u; i < total && n < kMaxSdPartitions; ++i) {
            core::PartitionInfo info{};
            if (!sd_->partitionAt(i, info) || info.state != core::PartitionState::kMounted) continue;
            roots[n].number = info.number;
            roots[n].lba = info.startLba;
            std::snprintf(roots[n].path, sizeof(roots[n].path), "%s", info.path);
            ++n;
        }
    } else {
        const size_t mounts = vfs_.mountCount();
        for (size_t i = 0u; i < mounts && n < kMaxSdPartitions; ++i) {
            const char* prefix = vfs_.mountPrefixAt(i);
            uint8_t num = 0u;
            if (prefix && isSdPartitionRoot(prefix) && parseSdPartitionPath(prefix, &num)) {
                std::snprintf(roots[n].path, sizeof(roots[n].path), "%s", prefix);
                roots[n].number = num;
                roots[n].lba = num;
                ++n;
            }
        }
    }
    // Sort by start LBA ascending (fallback ordering uses partition number in lba).
    for (size_t i = 1u; i < n; ++i) {
        SdRoot key = roots[i];
        size_t j = i;
        while (j > 0u && (key.lba < roots[j - 1u].lba ||
                          (key.lba == roots[j - 1u].lba && key.number < roots[j - 1u].number))) {
            roots[j] = roots[j - 1u];
            --j;
        }
        roots[j] = key;
    }
    for (size_t i = 0u; i < n && count < maxEntries; ++i) {
        if (!vfs_.isMounted(roots[i].path)) continue;
        out[count] = {};
        // Directory-mode virtual names mirror existing "mnt/sd": no leading slash.
        std::snprintf(out[count].name, sizeof(out[count].name), "%s", roots[i].path + 1);
        out[count].isDir = true;
        ++count;
    }
    return count;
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
                         const char* extFilter, bool showSystemFiles) const {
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
        n = appendMountedSdRoots(out, n, maxEntries);
        return n;
    }

    if (!isUserVisiblePath(norm)) return 0u;

    const size_t rawCount = vfs_.listDir(norm, out, maxEntries);
    size_t kept = 0;
    for (size_t i = 0; i < rawCount; ++i) {
        const char* name = out[i].name;
        if (name[0] == '\0' || std::strcmp(name, ".") == 0 || std::strcmp(name, "..") == 0) continue;
        // Hide dotfiles, FAT hidden/system entries, and OS system dirs/files unless opted in.
        if (!showSystemFiles && isHiddenSystemEntry(out[i])) continue;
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

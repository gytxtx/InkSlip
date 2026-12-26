#pragma once

#include <cstddef>
#include <cstdint>
#include "mount_table.h"

namespace vfs {

// User-facing file browser strictly restricted to /books, /fonts, and mounted
// /mnt/mmcblk0pN partitions (ADR-0009). System directories (/etc, /usr, /var) are hidden.
class FileBrowser {
public:
    explicit FileBrowser(MountTable& vfs, const core::ISdStorage* sd = nullptr)
        : vfs_(vfs), sd_(sd) {}

    // List directory entries into caller-owned buffer (WorkArena-friendly, zero heap).
    // At "/", returns virtual user roots (/books, /fonts, and mounted SD partitions by start LBA).
    // Optional extFilter (e.g. ".txt" or ".rfnt") keeps directories + matching files.
    // When showSystemFiles is false, hides dotfiles, FAT hidden/system entries, and OS system folders/files.
    size_t list(const char* vfsPath, core::VfsDirEntry* out, size_t maxEntries,
                const char* extFilter = nullptr, bool showSystemFiles = false) const;

    bool mkdir(const char* vfsPath);
    bool rename(const char* oldVfsPath, const char* newVfsPath);
    bool remove(const char* vfsPath);

private:
    static bool isProtectedRootItself(const char* norm);
    static void sortEntries(core::VfsDirEntry* entries, size_t count);
    size_t appendMountedSdRoots(core::VfsDirEntry* out, size_t count, size_t maxEntries) const;

    MountTable& vfs_;
    const core::ISdStorage* sd_ = nullptr;
};

}  // namespace vfs

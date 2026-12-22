#pragma once

#include <cstddef>
#include <cstdint>
#include "interfaces.h"

namespace vfs {

// Unified virtual filesystem routing normalized VFS paths across mounted backends
// (e.g., internal LittleFS at "/" and MicroSD partitions at "/mnt/mmcblk0pN") via longest-prefix match.
class MountTable {
public:
    static constexpr size_t kMaxMounts = 5;  // internal root + up to 4 SD partitions
    static constexpr size_t kMaxPathLen = 160;

    bool mount(const char* prefix, core::IVfsBackend* backend, bool forceReadOnly = false);
    bool unmount(const char* prefix);
    bool setReadOnly(const char* prefix, bool readOnly);
    bool isReadOnly(const char* prefix) const;
    bool isMounted(const char* prefix) const;
    size_t mountCount() const;
    const char* mountPrefixAt(size_t index) const;

    core::VfsStat stat(const char* vfsPath) const;
    bool exists(const char* vfsPath) const;
    size_t readAt(const char* vfsPath, uint32_t offset, uint8_t* dst, size_t len) const;
    bool writeAll(const char* vfsPath, const uint8_t* data, size_t len);
    core::IStreamWriter* openWriteStream(const char* vfsPath);
    bool mkdir(const char* vfsPath);
    bool remove(const char* vfsPath);
    bool rename(const char* oldVfsPath, const char* newVfsPath);
    size_t listDir(const char* vfsPath, core::VfsDirEntry* out, size_t maxEntries) const;
    core::StorageStats storageStats(const char* prefix) const;

    // Remove all files inside a directory (non-recursive or 1-level cache clear).
    size_t clearDirectoryFiles(const char* dirVfsPath);

private:
    struct MountEntry {
        char prefix[18];
        uint8_t prefixLen;
        bool forceReadOnly;
        core::IVfsBackend* backend;
    };

    const MountEntry* resolve(const char* vfsPath, char* relOut, size_t relCap) const;
    MountEntry* resolveMutable(const char* vfsPath, char* relOut, size_t relCap);

    MountEntry mounts_[kMaxMounts]{};
};

// Lightweight IReadStream adapter bound to a file path on a MountTable.
class VfsReadStream final : public core::IReadStream {
public:
    VfsReadStream() = default;
    bool open(const MountTable& vfs, const char* vfsPath);
    void close();
    bool isOpen() const { return vfs_ != nullptr; }
    const char* path() const { return path_; }

    uint32_t size() const override { return size_; }
    size_t readAt(uint32_t offset, uint8_t* dst, size_t len) const override;

private:
    const MountTable* vfs_ = nullptr;
    char path_[MountTable::kMaxPathLen]{};
    uint32_t size_ = 0;
};

}  // namespace vfs

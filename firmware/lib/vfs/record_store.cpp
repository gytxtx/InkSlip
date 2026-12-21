#include "record_store.h"
#include "fhs_paths.h"

#include <cstdio>

namespace vfs {

VfsRecordStore::VfsRecordStore(MountTable& vfs, const char* primaryPath) {
    bind(vfs, primaryPath);
}

bool VfsRecordStore::bind(MountTable& vfs, const char* primaryPath) {
    vfs_ = nullptr;
    primary_[0] = '\0';
    if (!normalizePath(primaryPath, primary_, sizeof(primary_))) return false;
    vfs_ = &vfs;
    return true;
}

bool VfsRecordStore::readPath(const char* path, uint8_t* dst, size_t cap, size_t& outLen) const {
    outLen = 0;
    if (!vfs_ || !path[0] || !dst || cap == 0u) return false;
    const core::VfsStat st = vfs_->stat(path);
    if (!st.exists || st.isDir || st.size == 0u || st.size > cap) return false;
    const size_t got = vfs_->readAt(path, 0u, dst, st.size);
    if (got != st.size) return false;
    outLen = got;
    return true;
}

bool VfsRecordStore::readPrimary(uint8_t* dst, size_t cap, size_t& outLen) const {
    if (readPath(primary_, dst, cap, outLen)) return true;
    // Interrupted between moving the primary aside and publishing its replacement.
    char path[sizeof(primary_) + 4];
    std::snprintf(path, sizeof(path), "%s.old", primary_);
    return readPath(path, dst, cap, outLen);
}

bool VfsRecordStore::readBackup(uint8_t* dst, size_t cap, size_t& outLen) const {
    char path[sizeof(primary_) + 4];
    std::snprintf(path, sizeof(path), "%s.bak", primary_);
    return readPath(path, dst, cap, outLen);
}

bool VfsRecordStore::replace(const uint8_t* data, size_t len) {
    if (!vfs_ || !primary_[0] || !data || len == 0u) return false;
    char path[sizeof(primary_) + 4];
    std::snprintf(path, sizeof(path), "%s.tmp", primary_);
    if (!vfs_->writeAll(path, data, len)) return false;
    // The primary may be corrupt. Keep .bak intact until publication succeeds.
    char old[sizeof(primary_) + 4];
    std::snprintf(old, sizeof(old), "%s.old", primary_);
    if ((vfs_->exists(primary_) && !vfs_->rename(primary_, old)) ||
        !vfs_->rename(path, primary_)) {
        vfs_->remove(path);
        return false;
    }
    if (vfs_->exists(old)) {
        std::snprintf(path, sizeof(path), "%s.bak", primary_);
        if (!vfs_->rename(old, path)) return false;
    }
    return true;
}

bool VfsRecordStore::remove() {
    if (!vfs_ || !primary_[0]) return false;
    const bool a = vfs_->remove(primary_);
    char path[sizeof(primary_) + 4];
    std::snprintf(path, sizeof(path), "%s.bak", primary_);
    const bool b = vfs_->remove(path);
    std::snprintf(path, sizeof(path), "%s.tmp", primary_);
    vfs_->remove(path);
    std::snprintf(path, sizeof(path), "%s.old", primary_);
    const bool c = vfs_->remove(path);
    return a || b || c;
}

}  // namespace vfs

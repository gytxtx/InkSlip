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
    backup_[0] = '\0';
    temp_[0] = '\0';

    if (!normalizePath(primaryPath, primary_, sizeof(primary_))) return false;
    const int nb = std::snprintf(backup_, sizeof(backup_), "%s.bak", primary_);
    const int nt = std::snprintf(temp_, sizeof(temp_), "%s.tmp", primary_);
    if (nb <= 0 || static_cast<size_t>(nb) >= sizeof(backup_) ||
        nt <= 0 || static_cast<size_t>(nt) >= sizeof(temp_)) {
        primary_[0] = '\0';
        return false;
    }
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
    return readPath(primary_, dst, cap, outLen);
}

bool VfsRecordStore::readBackup(uint8_t* dst, size_t cap, size_t& outLen) const {
    return readPath(backup_, dst, cap, outLen);
}

bool VfsRecordStore::replace(const uint8_t* data, size_t len) {
    if (!vfs_ || !primary_[0] || !data || len == 0u) return false;
    if (!vfs_->writeAll(temp_, data, len)) return false;

    if (vfs_->exists(primary_)) {
        vfs_->remove(backup_);
        vfs_->rename(primary_, backup_);
    }
    if (!vfs_->rename(temp_, primary_)) {
        vfs_->remove(temp_);
        return false;
    }
    return true;
}

bool VfsRecordStore::remove() {
    if (!vfs_ || !primary_[0]) return false;
    const bool a = vfs_->remove(primary_);
    const bool b = vfs_->remove(backup_);
    vfs_->remove(temp_);
    return a || b;
}

}  // namespace vfs

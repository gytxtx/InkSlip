#include "mount_table.h"
#include "fhs_paths.h"

#include <cstring>

namespace vfs {

bool MountTable::mount(const char* prefix, core::IVfsBackend* backend, bool forceReadOnly) {
    if (!prefix || !backend) return false;
    char norm[32];
    if (!normalizePath(prefix, norm, sizeof(norm))) return false;
    const size_t len = std::strlen(norm);
    if (len >= sizeof(mounts_[0].prefix)) return false;

    // Replace existing mount with the same prefix if present.
    for (size_t i = 0; i < kMaxMounts; ++i) {
        if (mounts_[i].backend && std::strcmp(mounts_[i].prefix, norm) == 0) {
            mounts_[i].backend = backend;
            mounts_[i].forceReadOnly = forceReadOnly;
            return true;
        }
    }
    for (size_t i = 0; i < kMaxMounts; ++i) {
        if (!mounts_[i].backend) {
            std::memcpy(mounts_[i].prefix, norm, len + 1u);
            mounts_[i].prefixLen = static_cast<uint8_t>(len);
            mounts_[i].forceReadOnly = forceReadOnly;
            mounts_[i].backend = backend;
            return true;
        }
    }
    return false;
}

bool MountTable::unmount(const char* prefix) {
    if (!prefix) return false;
    char norm[32];
    if (!normalizePath(prefix, norm, sizeof(norm))) return false;
    for (size_t i = 0; i < kMaxMounts; ++i) {
        if (mounts_[i].backend && std::strcmp(mounts_[i].prefix, norm) == 0) {
            mounts_[i] = {};
            return true;
        }
    }
    return false;
}

bool MountTable::setReadOnly(const char* prefix, bool readOnly) {
    if (!prefix) return false;
    char norm[32];
    if (!normalizePath(prefix, norm, sizeof(norm))) return false;
    for (size_t i = 0; i < kMaxMounts; ++i) {
        if (mounts_[i].backend && std::strcmp(mounts_[i].prefix, norm) == 0) {
            mounts_[i].forceReadOnly = readOnly;
            return true;
        }
    }
    return false;
}

bool MountTable::isReadOnly(const char* prefix) const {
    if (!prefix) return true;
    char norm[32];
    if (!normalizePath(prefix, norm, sizeof(norm))) return true;
    for (size_t i = 0; i < kMaxMounts; ++i) {
        if (mounts_[i].backend && std::strcmp(mounts_[i].prefix, norm) == 0) {
            return !mounts_[i].backend->isMounted() || mounts_[i].forceReadOnly ||
                   mounts_[i].backend->isReadOnly();
        }
    }
    return true;
}

bool MountTable::isMounted(const char* prefix) const {
    if (!prefix) return false;
    char norm[32];
    if (!normalizePath(prefix, norm, sizeof(norm))) return false;
    for (size_t i = 0; i < kMaxMounts; ++i) {
        if (mounts_[i].backend && std::strcmp(mounts_[i].prefix, norm) == 0) {
            return mounts_[i].backend->isMounted();
        }
    }
    return false;
}

size_t MountTable::mountCount() const {
    size_t n = 0u;
    for (size_t i = 0; i < kMaxMounts; ++i) {
        if (mounts_[i].backend) ++n;
    }
    return n;
}

const char* MountTable::mountPrefixAt(size_t index) const {
    size_t n = 0u;
    for (size_t i = 0; i < kMaxMounts; ++i) {
        if (!mounts_[i].backend) continue;
        if (n == index) return mounts_[i].prefix;
        ++n;
    }
    return nullptr;
}

const MountTable::MountEntry* MountTable::resolve(const char* vfsPath, char* relOut, size_t relCap) const {
    if (!relOut || relCap == 0u) return nullptr;
    if (!normalizePath(vfsPath, relOut, relCap)) return nullptr;

    const MountEntry* best = nullptr;
    for (size_t i = 0; i < kMaxMounts; ++i) {
        const auto& m = mounts_[i];
        if (!m.backend) continue;
        if (!pathHasPrefix(relOut, m.prefix)) continue;
        if (!best || m.prefixLen > best->prefixLen) {
            best = &m;
        }
    }
    // An absent/removed partition must not redirect SD paths to the internal root filesystem.
    if (!best || !best->backend->isMounted()) return nullptr;
    if (best->prefixLen == 1u && pathHasPrefix(relOut, "/mnt")) return nullptr;

    if (best->prefixLen == 1u && best->prefix[0] == '/') {
        return best;
    }
    const char* rel = relOut + best->prefixLen;
    if (rel[0] == '\0') {
        if (relCap < 2u) return nullptr;
        relOut[0] = '/';
        relOut[1] = '\0';
        return best;
    }
    const size_t rlen = std::strlen(rel);
    std::memmove(relOut, rel, rlen + 1u);
    return best;
}

MountTable::MountEntry* MountTable::resolveMutable(const char* vfsPath, char* relOut, size_t relCap) {
    return const_cast<MountEntry*>(resolve(vfsPath, relOut, relCap));
}

core::VfsStat MountTable::stat(const char* vfsPath) const {
    char rel[kMaxPathLen];
    const MountEntry* m = resolve(vfsPath, rel, sizeof(rel));
    if (!m) return {};
    core::VfsStat st = m->backend->stat(rel);
    if (m->forceReadOnly) st.readOnly = true;
    return st;
}

bool MountTable::exists(const char* vfsPath) const {
    return stat(vfsPath).exists;
}

size_t MountTable::readAt(const char* vfsPath, uint32_t offset, uint8_t* dst, size_t len) const {
    char rel[kMaxPathLen];
    const MountEntry* m = resolve(vfsPath, rel, sizeof(rel));
    if (!m) return 0u;
    return m->backend->readAt(rel, offset, dst, len);
}

bool MountTable::writeAll(const char* vfsPath, const uint8_t* data, size_t len) {
    char rel[kMaxPathLen];
    MountEntry* m = resolveMutable(vfsPath, rel, sizeof(rel));
    if (!m || m->forceReadOnly || m->backend->isReadOnly()) return false;
    return m->backend->writeAll(rel, data, len);
}

core::IStreamWriter* MountTable::openWriteStream(const char* vfsPath) {
    char rel[kMaxPathLen];
    MountEntry* m = resolveMutable(vfsPath, rel, sizeof(rel));
    if (!m || m->forceReadOnly || m->backend->isReadOnly()) return nullptr;
    return m->backend->openWriteStream(rel);
}

bool MountTable::mkdir(const char* vfsPath) {
    char rel[kMaxPathLen];
    MountEntry* m = resolveMutable(vfsPath, rel, sizeof(rel));
    if (!m || m->forceReadOnly || m->backend->isReadOnly()) return false;
    return m->backend->mkdir(rel);
}

bool MountTable::remove(const char* vfsPath) {
    char rel[kMaxPathLen];
    MountEntry* m = resolveMutable(vfsPath, rel, sizeof(rel));
    if (!m || m->forceReadOnly || m->backend->isReadOnly()) return false;
    return m->backend->remove(rel);
}

bool MountTable::rename(const char* oldVfsPath, const char* newVfsPath) {
    char oldRel[kMaxPathLen];
    char newRel[kMaxPathLen];
    MountEntry* mOld = resolveMutable(oldVfsPath, oldRel, sizeof(oldRel));
    MountEntry* mNew = resolveMutable(newVfsPath, newRel, sizeof(newRel));
    if (!mOld || mOld != mNew) return false;  // Cross-mount rename disallowed
    if (mOld->forceReadOnly || mOld->backend->isReadOnly()) return false;
    return mOld->backend->rename(oldRel, newRel);
}

size_t MountTable::listDir(const char* vfsPath, core::VfsDirEntry* out, size_t maxEntries) const {
    char rel[kMaxPathLen];
    const MountEntry* m = resolve(vfsPath, rel, sizeof(rel));
    if (!m) return 0u;
    return m->backend->listDir(rel, out, maxEntries);
}

core::StorageStats MountTable::storageStats(const char* prefix) const {
    char rel[kMaxPathLen];
    const MountEntry* m = resolve(prefix, rel, sizeof(rel));
    if (!m) return {};
    core::StorageStats st = m->backend->storageStats();
    if (m->forceReadOnly) st.readOnly = true;
    return st;
}

namespace {
#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
bool removeChildInDir(MountTable& vfs, const char* dir, const char* name) {
    char child[MountTable::kMaxPathLen];
    return joinPath(dir, name, child, sizeof(child)) && vfs.remove(child);
}
}  // namespace

size_t MountTable::clearDirectoryFiles(const char* dirVfsPath) {
    char norm[kMaxPathLen];
    if (!normalizePath(dirVfsPath, norm, sizeof(norm))) return 0u;

    core::VfsDirEntry batch[3];
    static_assert(sizeof(batch) <= 256u);
    size_t removed = 0;
    for (int pass = 0; pass < 128; ++pass) {
        const size_t n = listDir(norm, batch, 3);
        size_t passRemoved = 0;
        for (size_t i = 0; i < n; ++i) {
            if (batch[i].isDir) continue;
            if (removeChildInDir(*this, norm, batch[i].name)) {
                ++removed;
                ++passRemoved;
            }
        }
        if (passRemoved == 0u) break;
    }
    return removed;
}

bool VfsReadStream::open(const MountTable& vfs, const char* vfsPath) {
    close();
    char norm[MountTable::kMaxPathLen];
    if (!normalizePath(vfsPath, norm, sizeof(norm))) return false;
    const core::VfsStat st = vfs.stat(norm);
    if (!st.exists || st.isDir) return false;
    vfs_ = &vfs;
    std::memcpy(path_, norm, std::strlen(norm) + 1u);
    size_ = st.size;
    return true;
}

void VfsReadStream::close() {
    vfs_ = nullptr;
    path_[0] = '\0';
    size_ = 0;
}

size_t VfsReadStream::readAt(uint32_t offset, uint8_t* dst, size_t len) const {
    if (!vfs_ || !dst || len == 0u || offset >= size_) return 0u;
    return vfs_->readAt(path_, offset, dst, len);
}

}  // namespace vfs

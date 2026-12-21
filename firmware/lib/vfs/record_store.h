#pragma once

#include <cstddef>
#include <cstdint>
#include "interfaces.h"
#include "mount_table.h"

namespace vfs {

// Dual-copy atomic record store over MountTable (primary + .bak fallback via .tmp rename).
class VfsRecordStore final : public core::IRecordStore {
public:
    VfsRecordStore() = default;
    VfsRecordStore(MountTable& vfs, const char* primaryPath);

    bool bind(MountTable& vfs, const char* primaryPath);

    bool readPrimary(uint8_t* dst, size_t cap, size_t& outLen) const override;
    bool readBackup(uint8_t* dst, size_t cap, size_t& outLen) const override;
    bool replace(const uint8_t* data, size_t len) override;
    bool remove() override;

private:
    bool readPath(const char* path, uint8_t* dst, size_t cap, size_t& outLen) const;

    MountTable* vfs_ = nullptr;
    char primary_[128]{};
    char backup_[136]{};
    char temp_[136]{};
};

// Try loading and validating from primary copy, falling back to backup copy automatically.
template <typename Validator>
bool loadWithBackup(const core::IRecordStore& store, uint8_t* dst, size_t cap, Validator&& validate) {
    size_t got = 0;
    if (store.readPrimary(dst, cap, got) && validate(got)) {
        return true;
    }
    got = 0;
    return store.readBackup(dst, cap, got) && validate(got);
}

}  // namespace vfs

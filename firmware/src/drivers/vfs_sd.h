#pragma once

#include "drivers/bus_manager.h"
#include "interfaces.h"

namespace drivers {

// External MicroSD IVfsBackend mounted at "/mnt/sd" (read-only during reading, ADR-0009).
// Every SPI access is guarded by RAII BusGuard(bus_, BusMode::kSpiSd) (ADR-0011).
class VfsSd final : public core::IVfsBackend {
public:
    explicit VfsSd(BusManager& bus) : bus_(bus) {}

    bool begin();
    void end();

    uint32_t maxReadUs() const { return maxReadUs_; }
    uint32_t mountHz() const { return mountHz_; }
    bool isMounted() const override { return mounted_; }
    bool isReadOnly() const override { return readOnly_; }
    void setReadOnly(bool ro) { readOnly_ = ro; }

    core::VfsStat stat(const char* relPath) const override;
    size_t readAt(const char* relPath, uint32_t offset, uint8_t* dst, size_t len) const override;
    bool writeAll(const char* relPath, const uint8_t* data, size_t len) override;
    core::IStreamWriter* openWriteStream(const char* relPath) override;
    bool mkdir(const char* relPath) override;
    bool remove(const char* relPath) override;
    bool rename(const char* oldRelPath, const char* newRelPath) override;
    size_t listDir(const char* relPath, core::VfsDirEntry* out, size_t maxEntries) const override;
    core::StorageStats storageStats() const override;

private:
    void checkCardAliveLocked() const;

    BusManager& bus_;
    mutable uint32_t maxReadUs_ = 0;
    mutable uint32_t mountHz_ = 0;
    mutable bool mounted_ = false;
    bool readOnly_ = true;
};

}  // namespace drivers

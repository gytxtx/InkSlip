#pragma once

#include <cstdint>
#include "bus_manager.h"
#include "platform/platform_hal.h"
#include "platform_types.h"
#include "stream_if.h"

namespace drivers {

#if INKSLIP_TARGET_EMBEDDED

// Safe LittleFS / SD mount manager (never auto-formats user data).
class StorageManager {
public:
    using SpaceInfo = hal::StorageSpace;

    explicit StorageManager(BusManager& bus);

    bool mountLittleFs();
    bool mountSd();
    void unmountSd();

    bool isLittleFsReady() const { return lfsReady_; }
    bool isSdReady() const { return sdReady_; }
    const char* sdDiagText() const { return sdDiag_; }
    fs::FS& internalFs();
    fs::FS& sdFs();
    SpaceInfo littleFsSpace() const;
    SpaceInfo sdSpace();
    void invalidateLittleFsSpace() const { lfsSpaceValid_ = false; }
    void invalidateSdSpace() { sdSpaceValid_ = false; }
    void adjustSdUsedBytes(int64_t deltaBytes);

private:
    BusManager& bus_;
    bool lfsReady_ = false;
    bool sdReady_ = false;
    char sdDiag_[28] = "None";
    mutable SpaceInfo lfsSpaceCache_{};
    mutable bool lfsSpaceValid_ = false;
    SpaceInfo sdSpaceCache_{};
    bool sdSpaceValid_ = false;
};

// IReadStream adapter over Arduino FS File (works for both LittleFS and SD).
class FsReadStream : public hal::IReadStream {
public:
    bool open(fs::FS& filesystem, const char* path, BusManager* bus = nullptr, bool isSd = false);
    void close();
    uint32_t size() const override { return size_; }
    size_t readAt(uint32_t offset, uint8_t* dst, size_t len) const override;

private:
    mutable File file_{};
    BusManager* bus_ = nullptr;
    bool isSd_ = false;
    uint32_t size_ = 0;
    mutable uint32_t pos_ = 0;
};

// IIndexStore adapter over LittleFS (for isolated config, .ridx, and .rbmk persistence).
class LittleFsIndexStore : public hal::IIndexStore {
public:
    explicit LittleFsIndexStore(const char* path = nullptr);

    void setPath(const char* path);
    bool hasPath() const { return path_[0] != '\0'; }
    const char* path() const { return path_; }

    uint32_t size() const override;
    size_t readAt(uint32_t offset, uint8_t* dst, size_t len) const override;
    bool writeAt(uint32_t offset, const uint8_t* src, size_t len) override;
    bool truncate(uint32_t newSize) override;
    bool replace(const uint8_t* src, size_t len) override;
    size_t previous(uint8_t* dst, size_t len) const override;

private:
    mutable bool recovered_ = false;
    mutable bool dirEnsured_ = false;
    char path_[48] = {0};
};

#endif  // INKSLIP_TARGET_EMBEDDED

}  // namespace drivers

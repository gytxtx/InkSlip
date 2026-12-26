#pragma once

#include <cstddef>
#include <cstdint>
#include "types.h"
#include "status.h"

namespace core {

// Minimal MIT e-paper controller abstraction (ADR-0003).
// Concrete drivers encapsulate rotation, 8px window alignment, border waveforms, and dual-RAM sync.
class IPanel {
public:
    virtual ~IPanel() = default;
    virtual bool init() = 0;
    virtual bool flush(const uint8_t* framebuffer, uint16_t width, uint16_t height,
                       bool portrait, RefreshMode mode, Rect dirty) = 0;
    // Optional non-blocking completion seam separating refresh submission from hardware completion.
    // Synchronous drivers keep the defaults (isBusy() == false, pollComplete() == true).
    virtual bool isBusy() const { return false; }
    virtual bool pollComplete() { return true; }
    // Returns true once if the last asynchronous refresh failed (e.g., BUSY timeout) and clears it.
    virtual bool consumeCompleteError() { return false; }
    virtual void setInverted(bool inverted) = 0;
    virtual void powerOff() = 0;
    virtual Status hibernate() = 0;
};

// Random-access read stream for External Font streaming and Document sources.
class IReadStream {
public:
    virtual ~IReadStream() = default;
    virtual uint32_t size() const = 0;
    virtual size_t readAt(uint32_t offset, uint8_t* dst, size_t len) const = 0;

    bool readExact(uint32_t offset, uint8_t* dst, size_t len) const {
        return readAt(offset, dst, len) == len;
    }
};

// Streaming sequential writer for stack-safe config and upload persistence.
class IStreamWriter {
public:
    virtual ~IStreamWriter() = default;
    virtual bool write(const uint8_t* data, size_t len) = 0;
    virtual bool commit() = 0;
    virtual void abort() = 0;
};

struct VfsStat {
    uint32_t size = 0;
    bool exists = false;
    bool isDir = false;
    bool readOnly = false;
};

struct VfsDirEntry {
    char name[64];
    uint32_t size;
    bool isDir;
    bool isHidden = false;  // FAT hidden/system attribute (fits in existing padding)
};

struct StorageStats {
    uint64_t totalBytes = 0;
    uint64_t usedBytes = 0;
    bool mounted = false;
    bool readOnly = false;
};

enum class PartitionState : uint8_t {
    kMounted = 0,
    kUnsupportedFs,
    kMountFailed,
    kLimitExceeded,
};

struct PartitionInfo {
    uint8_t number = 0;
    PartitionState state = PartitionState::kMountFailed;
    uint32_t startLba = 0;
    uint32_t sectorCount = 0;
    char path[32]{};
    char label[16]{};
    uint64_t totalBytes = 0;
    uint64_t freeBytes = 0;
    bool readOnly = true;
};

enum class SdTableState : uint8_t {
    kDisabled = 0,
    kNoCard,
    kUnsupported,
    kReady,
};

// MicroSD partition-table owner exposed to Screens and the Transfer API.
// Implemented by the platform SD driver; native simulations may provide a lightweight stub.
class ISdStorage {
public:
    virtual ~ISdStorage() = default;
    virtual SdTableState tableState() const = 0;
    virtual uint8_t partitionCount() const = 0;
    virtual bool partitionAt(uint8_t index, PartitionInfo& out) const = 0;
    virtual bool anyMounted() const = 0;
    virtual void refresh() = 0;
    // Computes cached free-space statistics for mounted partitions on demand.
    // Call from explicit UI/API queries, never from render paths.
    virtual void refreshStorageStats() = 0;
    virtual void setReadOnly(bool readOnly) = 0;
};

// Backend adapter mounted under a VFS prefix (e.g., LittleFS at "/", MicroSD at "/mnt/mmcblk0pN").
class IVfsBackend {
public:
    virtual ~IVfsBackend() = default;
    virtual bool isMounted() const = 0;
    virtual bool isReadOnly() const = 0;
    virtual VfsStat stat(const char* relPath) const = 0;
    virtual size_t readAt(const char* relPath, uint32_t offset, uint8_t* dst, size_t len) const = 0;
    virtual bool writeAll(const char* relPath, const uint8_t* data, size_t len) = 0;
    virtual IStreamWriter* openWriteStream(const char* relPath) = 0;
    virtual bool mkdir(const char* relPath) = 0;
    virtual bool remove(const char* relPath) = 0;
    virtual bool rename(const char* oldRelPath, const char* newRelPath) = 0;
    virtual size_t listDir(const char* relPath, VfsDirEntry* out, size_t maxEntries) const = 0;
    virtual StorageStats storageStats() const = 0;
};

// Dual-copy atomic record store seam (primary + .bak fallback).
class IRecordStore {
public:
    virtual ~IRecordStore() = default;
    virtual bool readPrimary(uint8_t* dst, size_t cap, size_t& outLen) const = 0;
    virtual bool readBackup(uint8_t* dst, size_t cap, size_t& outLen) const = 0;
    virtual bool replace(const uint8_t* data, size_t len) = 0;
    virtual bool remove() = 0;
};

// UTC-only clock interface (apply utcOffsetMinutes only when formatting display strings).
class IClock {
public:
    virtual ~IClock() = default;
    virtual uint32_t nowUtcSeconds() const = 0;
    virtual uint32_t uptimeMs() const = 0;
    virtual bool isTimeValid() const = 0;
    virtual bool isRtcBacked() const = 0;
};

// Hardware telemetry sensor seam.
class ISensor {
public:
    virtual ~ISensor() = default;
    virtual bool readIndoor(float& tempC, float& humiPct) const = 0;
    virtual bool readBatteryVolts(float& volts) const = 0;
};

}  // namespace core

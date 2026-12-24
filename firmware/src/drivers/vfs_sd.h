#pragma once

#include "boards/board_select.h"
#include "drivers/bus_manager.h"
#include "interfaces.h"
#include "mount_table.h"

namespace drivers {

// MicroSD multi-partition manager mounted at /mnt/mmcblk0pN (ADR-0009).
// Parses MBR/EBR/superfloppy tables, lazily caches at most two FAT volumes, and
// guards every SPI access with RAII BusGuard(bus_, BusMode::kSpiSd).
class VfsSd final : public core::ISdStorage {
public:
    explicit VfsSd(BusManager& bus);
    ~VfsSd();

    // Configures enabled/max-frequency/read-only policy and mounts/unmounts partitions in vfs.
    bool configure(vfs::MountTable& vfs, bool enabled, uint32_t maxFreqHz, bool readOnly = true);
    bool end();

    uint32_t maxReadUs() const;
    uint32_t mountHz() const;
    bool isMounted() const;
    bool isReadOnly() const;
    void retryPendingAbort();

    // core::ISdStorage
    core::SdTableState tableState() const override;
    uint8_t partitionCount() const override;
    bool partitionAt(uint8_t index, core::PartitionInfo& out) const override;
    bool anyMounted() const override;
    void refresh() override;
    void refreshStorageStats() override;
    void setReadOnly(bool readOnly) override;

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

}  // namespace drivers

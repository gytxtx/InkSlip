#pragma once

#include <cstddef>
#include <cstdint>

namespace vfs {

// Portable MBR/EBR partition-table parser and FAT boot/label inspector (ADR-0009).
// Zero heap, no platform headers; the caller owns the single 512 B sector scratch buffer.
class ISectorReader {
public:
    virtual ~ISectorReader() = default;
    virtual uint32_t sectorCount() const = 0;
    virtual bool readSector(uint32_t lba, uint8_t* dst512) const = 0;
};

enum class PartitionTableKind : uint8_t {
    kNone = 0,
    kSuperfloppy,
    kMbr,
    kGptUnsupported,
};

enum class PartitionFsKind : uint8_t {
    kUnknown = 0,
    kFat12,
    kFat16,
    kFat32,
    kExFat,
};

struct PartitionDescriptor {
    uint8_t number = 0;       // Linux mmcblk0pN number (gaps preserved)
    uint8_t mbrType = 0;
    bool logical = false;
    uint32_t startLba = 0;
    uint32_t sectorCount = 0;
    PartitionFsKind fs = PartitionFsKind::kUnknown;
    char label[16]{};
};

// Four supported data partitions plus the first over-limit descriptor for UI/API reporting.
inline constexpr uint8_t kMaxSupportedPartitions = 4u;
inline constexpr uint8_t kMaxPartitionDescriptors = 5u;

struct PartitionScan {
    PartitionTableKind table = PartitionTableKind::kNone;
    uint8_t count = 0u;
    bool moreBeyondLimit = false;  // additional data partitions exist past the reported entries
    PartitionDescriptor parts[kMaxPartitionDescriptors]{};
};

// Parses MBR primary + extended/EBR logical partitions, or a superfloppy FAT boot sector.
// Only the first four data partitions are FAT-inspected; the fifth is kept as limit-exceeded metadata.
// Returns false on I/O failure; table==kGptUnsupported reports protective-MBR GPT explicitly.
bool scanPartitionTable(const ISectorReader& reader, uint8_t* scratch512, PartitionScan& out);

}  // namespace vfs

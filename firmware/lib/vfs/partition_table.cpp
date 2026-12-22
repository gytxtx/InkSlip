#include "partition_table.h"

#include <cstring>

namespace vfs {

namespace {

constexpr uint16_t u16le(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8u);
}

constexpr uint32_t u32le(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8u) |
           (static_cast<uint32_t>(p[2]) << 16u) | (static_cast<uint32_t>(p[3]) << 24u);
}

bool isPowerOfTwo(uint8_t v) { return v != 0u && (v & static_cast<uint8_t>(v - 1u)) == 0u; }

bool hasMbrSignature(const uint8_t* s) { return s[510] == 0x55u && s[511] == 0xAAu; }

bool isExtendedType(uint8_t t) { return t == 0x05u || t == 0x0Fu || t == 0x85u; }

bool isExFatBoot(const uint8_t* s) {
    return hasMbrSignature(s) && std::memcmp(s + 3, "EXFAT   ", 8) == 0;
}

struct FatBpb {
    uint16_t bytesPerSector = 0;
    uint8_t sectorsPerCluster = 0;
    uint16_t reservedSectors = 0;
    uint8_t numFats = 0;
    uint16_t rootEntryCount = 0;
    uint32_t totalSectors = 0;
    uint32_t fatSize = 0;
    uint32_t rootCluster = 0;
    uint32_t rootDirSectors = 0;
    uint32_t dataStartSector = 0;
    uint32_t clusterCount = 0;
    PartitionFsKind fs = PartitionFsKind::kUnknown;
};

bool parseFatBpb(const uint8_t* s, FatBpb& out) {
    out = {};
    if (!hasMbrSignature(s)) return false;
    const uint16_t bps = u16le(s + 11);
    const uint8_t spc = s[13];
    const uint16_t reserved = u16le(s + 14);
    const uint8_t numFats = s[16];
    const uint16_t rootEntries = u16le(s + 17);
    const uint32_t total16 = u16le(s + 19);
    const uint32_t total32 = u32le(s + 32);
    const uint32_t fat16 = u16le(s + 22);
    const uint32_t fat32 = u32le(s + 36);
    const uint8_t media = s[21];
    if (bps != 512u || !isPowerOfTwo(spc) || spc > 128u || reserved == 0u ||
        (numFats != 1u && numFats != 2u) || (media != 0xF0u && media < 0xF8u)) {
        return false;
    }
    const uint32_t total = total16 != 0u ? total16 : total32;
    const uint32_t fatSize = fat16 != 0u ? fat16 : fat32;
    if (total == 0u || fatSize == 0u) return false;
    const uint32_t rootDirSectors =
        (static_cast<uint32_t>(rootEntries) * 32u + 511u) / 512u;
    const uint32_t fatsBytes = static_cast<uint32_t>(numFats) * fatSize;
    if (reserved + fatsBytes + rootDirSectors >= total) return false;
    const uint32_t dataStart = reserved + fatsBytes + rootDirSectors;
    const uint32_t dataSectors = total - dataStart;
    const uint32_t clusters = dataSectors / spc;
    if (clusters == 0u) return false;

    out.bytesPerSector = bps;
    out.sectorsPerCluster = spc;
    out.reservedSectors = reserved;
    out.numFats = numFats;
    out.rootEntryCount = rootEntries;
    out.totalSectors = total;
    out.fatSize = fatSize;
    out.rootDirSectors = rootDirSectors;
    out.dataStartSector = dataStart;
    out.clusterCount = clusters;
    out.rootCluster = u32le(s + 44) & 0x0FFFFFFFu;
    if (clusters < 4085u) out.fs = PartitionFsKind::kFat12;
    else if (clusters < 65525u) out.fs = PartitionFsKind::kFat16;
    else out.fs = PartitionFsKind::kFat32;
    if (out.fs == PartitionFsKind::kFat32 && out.rootCluster < 2u) return false;
    return true;
}

// Scans bounded root-directory entries for the 11-byte FAT volume label.
bool readFatVolumeLabel(const ISectorReader& reader, uint8_t* sector, const PartitionDescriptor& part,
                        const FatBpb& bpb, char* labelOut, size_t labelCap) {
    if (!labelOut || labelCap < 2u) return false;
    labelOut[0] = '\0';
    uint32_t rootSector = 0u;
    uint32_t rootEntries = 0u;
    uint32_t maxSectors = 1u;
    if (bpb.fs == PartitionFsKind::kFat32) {
        const uint32_t fatStart = part.startLba + bpb.reservedSectors;
        const uint64_t entryByte = static_cast<uint64_t>(bpb.rootCluster) * 4u;
        const uint32_t fatSector = fatStart + static_cast<uint32_t>(entryByte / 512u);
        if (!reader.readSector(fatSector, sector)) return false;
        const uint32_t off = static_cast<uint32_t>(entryByte % 512u);
        if (off + 4u > 512u) return false;
        const uint32_t next = u32le(sector + off) & 0x0FFFFFFFu;
        if (next < 2u || next > bpb.clusterCount + 1u) return false;
        rootSector = part.startLba + bpb.reservedSectors +
                     static_cast<uint32_t>(bpb.numFats) * bpb.fatSize +
                     (next - 2u) * bpb.sectorsPerCluster;
        rootEntries = 512u;
        maxSectors = bpb.sectorsPerCluster;
    } else {
        rootSector = part.startLba + bpb.reservedSectors +
                     static_cast<uint32_t>(bpb.numFats) * bpb.fatSize;
        rootEntries = bpb.rootEntryCount;
    }
    if (rootEntries == 0u) return true;
    if (rootEntries > 64u) rootEntries = 64u;
    uint32_t entriesLeft = rootEntries;
    for (uint32_t sec = 0u; sec < maxSectors && entriesLeft > 0u; ++sec) {
        if (!reader.readSector(rootSector + sec, sector)) return false;
        for (uint32_t i = 0u; i < 16u && entriesLeft > 0u; ++i, --entriesLeft) {
            const uint8_t* e = sector + i * 32u;
            if (e[0] == 0x00u) return true;
            if (e[0] == 0xE5u) continue;
            const uint8_t attr = e[11];
            if ((attr & 0x08u) == 0u || (attr & 0x10u) != 0u) continue;
            char clean[12]{};
            bool printable = true;
            size_t n = 11u;
            while (n > 0u && e[n - 1u] == ' ') --n;
            if (n == 0u) continue;
            for (size_t j = 0u; j < n; ++j) {
                const uint8_t c = e[j];
                if (c < 0x20u || c > 0x7Eu) {
                    printable = false;
                    break;
                }
                clean[j] = static_cast<char>(c);
            }
            if (!printable) continue;
            if (n >= labelCap) n = labelCap - 1u;
            clean[n] = '\0';
            std::memcpy(labelOut, clean, n + 1u);
            return true;
        }
    }
    return true;
}

bool inspectFatPartition(const ISectorReader& reader, uint8_t* sector, PartitionDescriptor& part) {
    if (!reader.readSector(part.startLba, sector)) return false;
    if (isExFatBoot(sector)) {
        part.fs = PartitionFsKind::kExFat;
        return true;
    }
    FatBpb bpb{};
    if (!parseFatBpb(sector, bpb)) {
        part.fs = PartitionFsKind::kUnknown;
        return true;
    }
    part.fs = bpb.fs;
    (void)readFatVolumeLabel(reader, sector, part, bpb, part.label, sizeof(part.label));
    return true;
}

bool addPartition(PartitionScan& out, uint8_t number, uint8_t mbrType, bool logical,
                  uint32_t startLba, uint32_t count) {
    if (number == 0u || count == 0u) return true;
    if (out.count >= kMaxPartitionDescriptors) {
        out.moreBeyondLimit = true;
        return true;
    }
    PartitionDescriptor& d = out.parts[out.count];
    d = {};
    d.number = number;
    d.mbrType = mbrType;
    d.logical = logical;
    d.startLba = startLba;
    d.sectorCount = count;
    ++out.count;
    if (out.count > kMaxSupportedPartitions) out.moreBeyondLimit = true;
    return true;
}

}  // namespace

bool scanPartitionTable(const ISectorReader& reader, uint8_t* scratch512, PartitionScan& out) {
    out = {};
    if (!scratch512 || reader.sectorCount() == 0u) return false;
    if (!reader.readSector(0u, scratch512)) return false;

    // Superfloppy: no valid MBR entries, but a plausible FAT boot sector at LBA 0.
    uint8_t mbr[64];
    std::memcpy(mbr, scratch512 + 446, 64u);
    bool anyEntry = false;
    bool protectiveGpt = false;
    for (uint8_t i = 0u; i < 4u; ++i) {
        const uint8_t* e = mbr + i * 16u;
        const uint8_t type = e[4];
        const uint32_t start = u32le(e + 8);
        const uint32_t count = u32le(e + 12);
        if (type == 0u || start == 0u || count == 0u) continue;
        anyEntry = true;
        if (type == 0xEEu) protectiveGpt = true;
    }
    if (protectiveGpt) {
        out.table = PartitionTableKind::kGptUnsupported;
        return true;
    }
    if (!anyEntry) {
        FatBpb bpb{};
        if (isExFatBoot(scratch512) || parseFatBpb(scratch512, bpb)) {
            out.table = PartitionTableKind::kSuperfloppy;
            addPartition(out, 1u, 0u, false, 0u, reader.sectorCount());
            if (out.count > 0u) {
                out.parts[0].fs = isExFatBoot(scratch512) ? PartitionFsKind::kExFat : bpb.fs;
                if (out.parts[0].fs != PartitionFsKind::kExFat) {
                    (void)readFatVolumeLabel(reader, scratch512, out.parts[0], bpb,
                                             out.parts[0].label, sizeof(out.parts[0].label));
                }
            }
            return true;
        }
        if (!hasMbrSignature(scratch512)) return false;
        out.table = PartitionTableKind::kNone;
        return true;
    }

    if (!hasMbrSignature(scratch512)) return false;
    out.table = PartitionTableKind::kMbr;
    uint32_t extendedBase = 0u;
    for (uint8_t i = 0u; i < 4u; ++i) {
        const uint8_t* e = mbr + i * 16u;
        const uint8_t type = e[4];
        const uint32_t start = u32le(e + 8);
        const uint32_t count = u32le(e + 12);
        if (type == 0u || start == 0u || count == 0u) continue;
        if (isExtendedType(type)) {
            if (extendedBase == 0u) extendedBase = start;
            continue;
        }
        addPartition(out, static_cast<uint8_t>(i + 1u), type, false, start, count);
    }

    // Extended/EBR chain: logical partitions use Linux numbers p5, p6, ...
    if (extendedBase != 0u && !out.moreBeyondLimit) {
        uint32_t ebrLba = extendedBase;
        uint8_t nextNumber = 5u;
        for (uint8_t depth = 0u; depth < 32u; ++depth) {
            if (!reader.readSector(ebrLba, scratch512) || !hasMbrSignature(scratch512)) break;
            const uint8_t* e0 = scratch512 + 446;
            const uint8_t t0 = e0[4];
            const uint32_t rel0 = u32le(e0 + 8);
            const uint32_t cnt0 = u32le(e0 + 12);
            if (t0 != 0u && !isExtendedType(t0) && cnt0 != 0u) {
                const uint32_t logicalStart = ebrLba + rel0;
                if (nextNumber != 0u) {
                    addPartition(out, nextNumber, t0, true, logicalStart, cnt0);
                    if (nextNumber < 255u) ++nextNumber;
                }
            }
            const uint8_t* e1 = scratch512 + 462;
            const uint8_t t1 = e1[4];
            const uint32_t rel1 = u32le(e1 + 8);
            if (t1 == 0u || !isExtendedType(t1) || rel1 == 0u) break;
            const uint32_t next = extendedBase + rel1;
            if (next == ebrLba) break;
            ebrLba = next;
        }
    }

    for (uint8_t i = 0u; i < out.count && i < kMaxSupportedPartitions; ++i) {
        if (!inspectFatPartition(reader, scratch512, out.parts[i])) return false;
    }
    return true;
}

}  // namespace vfs

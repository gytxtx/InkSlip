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

bool isNoNameLabel(const uint8_t* raw, size_t len) {
    static constexpr char kNoName[] = "NO NAME";
    if (len != 7u) return false;
    for (size_t i = 0u; i < 7u; ++i) {
        uint8_t c = raw[i];
        if (c >= 'a' && c <= 'z') c = static_cast<uint8_t>(c - ('a' - 'A'));
        if (c != static_cast<uint8_t>(kNoName[i])) return false;
    }
    return true;
}

bool isValidPrintableUtf8(const uint8_t* raw, size_t len) {
    size_t i = 0u;
    while (i < len) {
        const uint8_t b0 = raw[i];
        if (b0 < 0x80u) {
            if (b0 < 0x20u || b0 == 0x7Fu) return false;
            ++i;
        } else if (b0 >= 0xC2u && b0 <= 0xDFu) {
            if (i + 1u >= len) return false;
            const uint8_t b1 = raw[i + 1u];
            if ((b1 & 0xC0u) != 0x80u) return false;
            if (b0 == 0xC2u && b1 < 0xA0u) return false;  // C1 control characters
            i += 2u;
        } else if (b0 >= 0xE0u && b0 <= 0xEFu) {
            if (i + 2u >= len) return false;
            const uint8_t b1 = raw[i + 1u];
            const uint8_t b2 = raw[i + 2u];
            if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u) return false;
            if (b0 == 0xE0u && b1 < 0xA0u) return false;   // overlong
            if (b0 == 0xEDu && b1 >= 0xA0u) return false;  // UTF-16 surrogates
            i += 3u;
        } else if (b0 >= 0xF0u && b0 <= 0xF4u) {
            if (i + 3u >= len) return false;
            const uint8_t b1 = raw[i + 1u];
            const uint8_t b2 = raw[i + 2u];
            const uint8_t b3 = raw[i + 3u];
            if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u || (b3 & 0xC0u) != 0x80u) {
                return false;
            }
            if (b0 == 0xF0u && b1 < 0x90u) return false;   // overlong
            if (b0 == 0xF4u && b1 >= 0x90u) return false;  // > U+10FFFF
            i += 4u;
        } else {
            return false;
        }
    }
    return true;
}

bool formatFatLabel11(const uint8_t* raw11, char* out, size_t cap, bool ignoreNoName) {
    if (!raw11 || !out || cap < 2u) return false;
    size_t n = 11u;
    while (n > 0u && raw11[n - 1u] == ' ') --n;
    if (n == 0u) return false;
    if (!isValidPrintableUtf8(raw11, n)) return false;
    if (ignoreNoName && isNoNameLabel(raw11, n)) return false;
    if (n >= cap) return false;
    std::memcpy(out, raw11, n);
    out[n] = '\0';
    return true;
}

// Scans bounded root-directory entries for the 11-byte FAT volume label,
// falling back to the boot sector's BS_VolLab when no root-directory label exists.
// On entry, `sector` must hold the partition's boot sector at `part.startLba`.
bool readFatVolumeLabel(const ISectorReader& reader, uint8_t* sector, const PartitionDescriptor& part,
                        const FatBpb& bpb, char* labelOut, size_t labelCap) {
    if (!labelOut || labelCap < 2u) return false;
    labelOut[0] = '\0';

    char bpbFallback[12]{};
    if (bpb.fs == PartitionFsKind::kFat32) {
        if (sector[66] == 0x29u) {
            (void)formatFatLabel11(sector + 71, bpbFallback, sizeof(bpbFallback), true);
        }
    } else {
        if (sector[38] == 0x29u) {
            (void)formatFatLabel11(sector + 43, bpbFallback, sizeof(bpbFallback), true);
        }
    }

    constexpr uint32_t kMaxLabelScanSectors = 16u;
    bool foundInRoot = false;
    if (bpb.fs == PartitionFsKind::kFat32) {
        uint32_t cluster = bpb.rootCluster;
        uint32_t sectorsScanned = 0u;
        bool reachedEnd = false;
        while (cluster >= 2u && cluster <= bpb.clusterCount + 1u &&
               sectorsScanned < kMaxLabelScanSectors && !foundInRoot && !reachedEnd) {
            const uint32_t clusterStart =
                part.startLba + bpb.dataStartSector +
                (cluster - 2u) * bpb.sectorsPerCluster;
            for (uint32_t sec = 0u;
                 sec < bpb.sectorsPerCluster && sectorsScanned < kMaxLabelScanSectors;
                 ++sec, ++sectorsScanned) {
                if (!reader.readSector(clusterStart + sec, sector)) return false;
                for (uint32_t i = 0u; i < 16u; ++i) {
                    const uint8_t* e = sector + i * 32u;
                    if (e[0] == 0x00u) {
                        reachedEnd = true;
                        break;
                    }
                    if (e[0] == 0xE5u) continue;
                    const uint8_t attr = e[11];
                    if ((attr & 0x0Fu) == 0x0Fu) continue;  // skip LFN entry
                    if ((attr & 0x18u) != 0x08u) continue;  // require VOLUME_ID, not DIRECTORY
                    if (formatFatLabel11(e, labelOut, labelCap, false)) {
                        foundInRoot = true;
                        break;
                    }
                }
                if (foundInRoot || reachedEnd) break;
            }
            if (foundInRoot || reachedEnd || sectorsScanned >= kMaxLabelScanSectors) break;
            const uint32_t fatStart = part.startLba + bpb.reservedSectors;
            const uint64_t entryByte = static_cast<uint64_t>(cluster) * 4u;
            const uint32_t fatSector = fatStart + static_cast<uint32_t>(entryByte / 512u);
            const uint32_t off = static_cast<uint32_t>(entryByte % 512u);
            if (off + 4u > 512u || !reader.readSector(fatSector, sector)) break;
            const uint32_t next = u32le(sector + off) & 0x0FFFFFFFu;
            if (next < 2u || next > bpb.clusterCount + 1u || next == cluster) break;
            cluster = next;
        }
    } else {
        const uint32_t rootSector = part.startLba + bpb.reservedSectors +
                                    static_cast<uint32_t>(bpb.numFats) * bpb.fatSize;
        const uint32_t maxSectors =
            bpb.rootDirSectors < kMaxLabelScanSectors ? bpb.rootDirSectors : kMaxLabelScanSectors;
        uint32_t entriesLeft = bpb.rootEntryCount;
        bool reachedEnd = false;
        for (uint32_t sec = 0u; sec < maxSectors && entriesLeft > 0u && !foundInRoot && !reachedEnd;
             ++sec) {
            if (!reader.readSector(rootSector + sec, sector)) return false;
            for (uint32_t i = 0u; i < 16u && entriesLeft > 0u; ++i, --entriesLeft) {
                const uint8_t* e = sector + i * 32u;
                if (e[0] == 0x00u) {
                    reachedEnd = true;
                    break;
                }
                if (e[0] == 0xE5u) continue;
                const uint8_t attr = e[11];
                if ((attr & 0x0Fu) == 0x0Fu) continue;  // skip LFN entry
                if ((attr & 0x18u) != 0x08u) continue;  // require VOLUME_ID, not DIRECTORY
                if (formatFatLabel11(e, labelOut, labelCap, false)) {
                    foundInRoot = true;
                    break;
                }
            }
        }
    }

    if (!foundInRoot && bpbFallback[0] != '\0') {
        const size_t len = std::strlen(bpbFallback);
        if (len < labelCap) {
            std::memcpy(labelOut, bpbFallback, len + 1u);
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

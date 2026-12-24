#pragma once
#include "FS.h"
#include "SDFS.h"
#include <cstdint>
#include <cstring>

enum {
    O_RDONLY = 0,
    O_WRONLY = 1,
    O_CREAT = 0x10,
    O_EXCL = 0x40,
};
enum { SHARED_SPI = 1 };

struct SdSpiConfig {
    static inline uint32_t lastFrequencyHz = 0u;
    SdSpiConfig(int, int, uint32_t frequencyHz) { lastFrequencyHz = frequencyHz; }
};

struct cid_t {
    uint8_t raw[16]{};
};

struct BlockDeviceInterface {
    virtual ~BlockDeviceInterface() {}
    virtual bool isBusy() = 0;
    virtual bool readSector(uint32_t sector, uint8_t* dst) = 0;
    virtual bool readSectors(uint32_t sector, uint8_t* dst, size_t ns) = 0;
    virtual uint32_t sectorCount() = 0;
    virtual bool syncDevice() = 0;
    virtual bool writeSector(uint32_t sector, const uint8_t* src) = 0;
    virtual bool writeSectors(uint32_t sector, const uint8_t* src, size_t ns) = 0;
};

inline void putLe32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
    p[2] = static_cast<uint8_t>(v >> 16);
    p[3] = static_cast<uint8_t>(v >> 24);
}

struct SdSpiCard {
    bool begin(SdSpiConfig) { return SPI.present; }
    bool readSector(uint32_t sector, uint8_t* dst) {
        if (!SPI.present) return false;
        std::memset(dst, 0, 512);
        if (sector == 0) {
            // MBR primary partition 1: type 0x0B, start LBA 2048, 20000 sectors.
            dst[446 + 4] = 0x0B;
            putLe32(dst + 446 + 8, 2048u);
            putLe32(dst + 446 + 12, 20000u);
            dst[510] = 0x55;
            dst[511] = 0xAA;
        } else if (sector == 2048u) {
            dst[0] = 0xEB;
            dst[11] = 0x00; dst[12] = 0x02;  // 512 bytes/sector
            dst[13] = 1;                     // sectors/cluster
            dst[14] = 1; dst[15] = 0;        // reserved
            dst[16] = 1;                     // FAT count
            dst[17] = 0x00; dst[18] = 0x02;  // 512 root entries
            dst[21] = 0xF8;
            dst[22] = 20; dst[23] = 0;        // FAT size (16-bit)
            putLe32(dst + 32, 20000u);        // total sectors
            dst[510] = 0x55;
            dst[511] = 0xAA;
        } else if (sector == 2069u) {
            std::memcpy(dst, "TESTVOL    ", 11);
            dst[11] = 0x08;
        }
        return true;
    }
    bool readSectors(uint32_t sector, uint8_t* dst, size_t ns) {
        for (size_t i = 0; i < ns; ++i) {
            if (!readSector(sector + i, dst + i * 512)) return false;
        }
        return true;
    }
    uint32_t sectorCount() { return SPI.present ? 20000u : 0u; }
    bool writeSector(uint32_t, const uint8_t*) { return SPI.present; }
    bool writeSectors(uint32_t, const uint8_t*, size_t ns) { return SPI.present && ns > 0; }
    bool syncDevice() { return SPI.present; }
    bool isBusy() { return !SPI.present; }
    bool readCID(cid_t* cid) {
        if (!SPI.present || !cid) return false;
        std::memset(cid, 0x42, sizeof(*cid));
        return true;
    }
};

struct FatVolume;
struct FatFile {
    static inline bool full = false, failSync = false, failClose = false;
    static inline int handles = 0;
    String name;
    explicit operator bool() const { return !name.empty(); }
    bool open(FatVolume* vol, const char* path, int flags);
    bool open(FatFile*, uint16_t, int) { return false; }
    bool openNext(FatFile*, int) { return false; }
    bool isDir() const { return false; }
    uint32_t fileSize() const { return files.count(name) ? static_cast<uint32_t>(files.at(name).size()) : 0u; }
    bool seekSet(uint32_t) { return true; }
    int read(void* dst, size_t n) {
        if (!SPI.present || !files.count(name)) return -1;
        const String& data = files.at(name);
        const size_t len = n < data.size() ? n : data.size();
        if (len > 0) std::memcpy(dst, data.data(), len);
        return static_cast<int>(len);
    }
    size_t write(const uint8_t* data, size_t n) {
        if (full || !SPI.present) return 0;
        files.at(name).append(reinterpret_cast<const char*>(data), n);
        return n;
    }
    bool sync() { return !failSync; }
    bool close() {
        if (name.empty()) return true;
        --handles;
        name.clear();
        return !failClose;
    }
    size_t getName(char* out, size_t cap) const {
        const size_t len = name.size();
        if (out && cap > 0) {
            const size_t copy = len < cap - 1 ? len : cap - 1;
            std::memcpy(out, name.data(), copy);
            out[copy] = '\0';
        }
        return len;
    }
};

struct FatVolume {
    static inline uint32_t beginCalls = 0u;
    bool begin(BlockDeviceInterface*, bool = true, uint8_t = 1) {
        ++beginCalls;
        return SPI.present;
    }
    bool exists(const char* path) { return files.count(path) != 0; }
    bool mkdir(const char*) { return false; }
    bool rmdir(const char*) { return false; }
    bool remove(const char* path) {
        if (SDFS.failRemove) return false;
        return files.erase(path) != 0;
    }
    bool rename(const char* from, const char* to) {
        if (!exists(from) || exists(to)) return false;
        if (SDFS.failPublish && String(from).find(".part") != String::npos) return false;
        if (SDFS.failRollback && String(from).find(".old") != String::npos) return false;
        files[to] = files.at(from);
        const bool savedFail = SDFS.failRemove;
        SDFS.failRemove = false;
        const bool ok = remove(from);
        SDFS.failRemove = savedFail;
        return ok;
    }
    static inline uint32_t freeClusterCountCalls = 0u;
    uint32_t bytesPerCluster() const { return 512u; }
    uint32_t clusterCount() const { return 1000u; }
    int32_t freeClusterCount() {
        ++freeClusterCountCalls;
        return 500;
    }
};

inline bool FatFile::open(FatVolume*, const char* path, int flags) {
    if (!SPI.present || !path) return false;
    if (flags & O_CREAT) {
        if (!(flags & O_EXCL)) return false;
        if (!files.emplace(path, "").second) return false;
        name = path;
        ++handles;
        return true;
    }
    if (!files.count(path)) return false;
    name = path;
    ++handles;
    return true;
}

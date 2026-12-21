#include "vfs_sd.h"

#include "boards/board_select.h"
#include "fhs_paths.h"

#if INKSLIP_TARGET_EMBEDDED
#include <Arduino.h>
#include <SPI.h>
#if defined(FIRMWARE_TARGET_ESP8266)
#include <SDFS.h>
#else
#include <SD.h>
#endif
#include <cstdio>

namespace drivers {

namespace {
#if defined(FIRMWARE_TARGET_ESP8266)
uint8_t probeSdCmd0(int8_t csPin) {
    if (csPin < 0) return 0xFFu;
    SPI.beginTransaction(SPISettings(400000, MSBFIRST, SPI_MODE0));
    for (uint8_t i = 0; i < 10; ++i) {
        SPI.transfer(0xFF);
    }
    uint8_t r1 = 0xFF;
    for (uint8_t attempt = 0; attempt < 8; ++attempt) {
        digitalWrite(csPin, LOW);
        SPI.transfer(0xFF);
        SPI.transfer(0x40);  // CMD0: GO_IDLE_STATE
        SPI.transfer(0x00);
        SPI.transfer(0x00);
        SPI.transfer(0x00);
        SPI.transfer(0x00);
        SPI.transfer(0x95);  // Valid CRC7 for CMD0
        r1 = 0xFF;
        for (uint8_t i = 0; i < 16; ++i) {
            r1 = SPI.transfer(0xFF);
            if ((r1 & 0x80u) == 0u) break;
        }
        digitalWrite(csPin, HIGH);
        SPI.transfer(0xFF);
        if (r1 == 0x01u) break;
        delay(5);
    }
    SPI.endTransaction();
    return r1;
}

void sendCmd16BlockLen512(uint8_t csPin) {
    SPI.beginTransaction(SPISettings(400000u, MSBFIRST, SPI_MODE0));
    digitalWrite(csPin, LOW);
    SPI.transfer(0xFFu);
    SPI.transfer(0x40u | 16u);
    SPI.transfer(0x00u);
    SPI.transfer(0x00u);
    SPI.transfer(0x02u);
    SPI.transfer(0x00u);
    SPI.transfer(0xFFu);
    for (uint8_t i = 0; i < 16u; ++i) {
        if ((SPI.transfer(0xFFu) & 0x80u) == 0u) break;
    }
    digitalWrite(csPin, HIGH);
    SPI.transfer(0xFFu);
    SPI.endTransaction();
}
#endif
}  // namespace

bool VfsSd::begin() {
    mounted_ = false;
    if constexpr (!board::kHasSdSlot || board::kPinSdCs < 0) {
        return false;
    } else {
        BusGuard guard(bus_, BusMode::kSpiSd);
        if (!guard.acquired()) return false;
#if defined(FIRMWARE_TARGET_ESP8266)
        // v0.1 presence check: avoid three 3-second SDFS timeouts on an empty slot.
        if (probeSdCmd0(board::kPinSdCs) != 0x01u) return false;
#endif
        const uint32_t freqs[3] = {board::kSdFreqHighHz, board::kSdFreqMidHz, board::kSdFreqLowHz};
        for (uint32_t hz : freqs) {
#if defined(FIRMWARE_TARGET_ESP8266)
            SDFSConfig cfg(board::kPinSdCs, hz);
            cfg.setAutoFormat(false);
            if (!SDFS.setConfig(cfg)) return false;
            if (SDFS.begin()) {
                mounted_ = true;
                return true;
            }
            sendCmd16BlockLen512(static_cast<uint8_t>(board::kPinSdCs));
#else
            if (SD.begin(board::kPinSdCs, SPI, hz)) {
                mounted_ = true;
                return true;
            }
#endif
        }
        return false;
    }
}

void VfsSd::end() {
    if (!mounted_) return;
    BusGuard guard(bus_, BusMode::kSpiSd);
    if (!guard.acquired()) return;
#if defined(FIRMWARE_TARGET_ESP8266)
    SDFS.end();
#else
    SD.end();
#endif
    mounted_ = false;
}

core::VfsStat VfsSd::stat(const char* relPath) const {
    if (!mounted_ || !relPath) return {};
    BusGuard guard(bus_, BusMode::kSpiSd);
    if (!guard.acquired()) return {};
#if defined(FIRMWARE_TARGET_ESP8266)
    if (!SDFS.exists(relPath)) return {};
    File f = SDFS.open(relPath, "r");
#else
    if (!SD.exists(relPath)) return {};
    File f = SD.open(relPath, "r");
#endif
    if (!f) return {};
    const bool isDir = f.isDirectory();
    const uint32_t sz = isDir ? 0u : static_cast<uint32_t>(f.size());
    f.close();
    return {sz, true, isDir, readOnly_};
}

size_t VfsSd::readAt(const char* relPath, uint32_t offset, uint8_t* dst, size_t len) const {
    const uint32_t start = micros();
    if (!mounted_ || !relPath || !dst || len == 0u) return 0u;
    BusGuard guard(bus_, BusMode::kSpiSd);
    if (!guard.acquired()) return 0u;
#if defined(FIRMWARE_TARGET_ESP8266)
    File f = SDFS.open(relPath, "r");
#else
    File f = SD.open(relPath, "r");
#endif
    if (!f || f.isDirectory()) return 0u;
    if (offset > 0u && !f.seek(offset, SeekSet)) {
        f.close();
        return 0u;
    }
    const size_t got = f.read(dst, len);
    f.close();
    const uint32_t elapsed = micros() - start;
    if (elapsed > maxReadUs_) maxReadUs_ = elapsed;
    return got;
}

bool VfsSd::writeAll(const char* relPath, const uint8_t* data, size_t len) {
    if (!mounted_ || readOnly_ || !relPath) return false;
    BusGuard guard(bus_, BusMode::kSpiSd);
    if (!guard.acquired()) return false;
#if defined(FIRMWARE_TARGET_ESP8266)
    File f = SDFS.open(relPath, "w");
#else
    File f = SD.open(relPath, "w");
#endif
    if (!f) return false;
    const size_t wrote = len > 0u ? f.write(data, len) : 0u;
    f.close();
    return wrote == len;
}

core::IStreamWriter* VfsSd::openWriteStream(const char* /*relPath*/) {
    // SD card writes use chunked TransferMode uploads in M3 rather than ConfigStore streaming.
    return nullptr;
}

bool VfsSd::mkdir(const char* relPath) {
    if (!mounted_ || readOnly_ || !relPath) return false;
    BusGuard guard(bus_, BusMode::kSpiSd);
    if (!guard.acquired()) return false;
#if defined(FIRMWARE_TARGET_ESP8266)
    return SDFS.exists(relPath) || SDFS.mkdir(relPath);
#else
    return SD.exists(relPath) || SD.mkdir(relPath);
#endif
}

bool VfsSd::remove(const char* relPath) {
    if (!mounted_ || readOnly_ || !relPath) return false;
    BusGuard guard(bus_, BusMode::kSpiSd);
    if (!guard.acquired()) return false;
#if defined(FIRMWARE_TARGET_ESP8266)
    return SDFS.remove(relPath) || SDFS.rmdir(relPath);
#else
    return SD.remove(relPath) || SD.rmdir(relPath);
#endif
}

bool VfsSd::rename(const char* oldRelPath, const char* newRelPath) {
    if (!mounted_ || readOnly_ || !oldRelPath || !newRelPath) return false;
    BusGuard guard(bus_, BusMode::kSpiSd);
    if (!guard.acquired()) return false;
#if defined(FIRMWARE_TARGET_ESP8266)
    return SDFS.rename(oldRelPath, newRelPath);
#else
    return SD.rename(oldRelPath, newRelPath);
#endif
}

size_t VfsSd::listDir(const char* relPath, core::VfsDirEntry* out, size_t maxEntries) const {
    if (!mounted_ || !relPath || !out || maxEntries == 0u) return 0u;
    BusGuard guard(bus_, BusMode::kSpiSd);
    if (!guard.acquired()) return 0u;
    size_t count = 0;
#if defined(FIRMWARE_TARGET_ESP8266)
    Dir d = SDFS.openDir(relPath);
    while (count < maxEntries && d.next()) {
        out[count] = {};
        const String nm = d.fileName();
        std::snprintf(out[count].name, sizeof(out[count].name), "%s", vfs::baseName(nm.c_str()));
        out[count].isDir = d.isDirectory();
        out[count].size = out[count].isDir ? 0u : static_cast<uint32_t>(d.fileSize());
        ++count;
    }
#else
    File dir = SD.open(relPath);
    if (!dir || !dir.isDirectory()) return 0u;
    File ent = dir.openNextFile();
    while (ent && count < maxEntries) {
        out[count] = {};
        std::snprintf(out[count].name, sizeof(out[count].name), "%s", vfs::baseName(ent.name()));
        out[count].isDir = ent.isDirectory();
        out[count].size = out[count].isDir ? 0u : static_cast<uint32_t>(ent.size());
        ++count;
        ent.close();
        ent = dir.openNextFile();
    }
    dir.close();
#endif
    return count;
}

core::StorageStats VfsSd::storageStats() const {
    if (!mounted_) return {};
    BusGuard guard(bus_, BusMode::kSpiSd);
    if (!guard.acquired()) return {};
#if defined(FIRMWARE_TARGET_ESP8266)
    fs::FSInfo64 info{};
    if (!SDFS.info64(info)) return {0u, 0u, true, readOnly_};
    return {info.totalBytes, info.usedBytes, true, readOnly_};
#else
    return {SD.totalBytes(), SD.usedBytes(), true, readOnly_};
#endif
}

}  // namespace drivers
#endif

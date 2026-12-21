#include "vfs_sd.h"

#include "boards/board_select.h"
#include "fhs_paths.h"
#include "platform/platform_hal.h"

#if INKSLIP_TARGET_EMBEDDED
#include <Arduino.h>
#include <SPI.h>
#if defined(FIRMWARE_TARGET_ESP8266)
#include <SDFS.h>
#else
#include <SD.h>
#endif
#include <cstdio>
#include <cstring>

namespace drivers {

namespace {
#if defined(FIRMWARE_TARGET_ESP8266)
auto& cardFs = SDFS;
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

// Non-destructive SPI presence check (CMD13 SEND_STATUS) for an already-mounted card.
// Does not reset the card to IDLE; returns false when MISO floats 0xFF (card removed).
bool probeSdCmd13(int8_t csPin) {
    if (csPin < 0) return false;
    SPI.beginTransaction(SPISettings(400000u, MSBFIRST, SPI_MODE0));
    digitalWrite(csPin, LOW);
    SPI.transfer(0xFFu);
    SPI.transfer(0x40u | 13u);  // CMD13: SEND_STATUS
    SPI.transfer(0x00u);
    SPI.transfer(0x00u);
    SPI.transfer(0x00u);
    SPI.transfer(0x00u);
    SPI.transfer(0xFFu);
    uint8_t r1 = 0xFFu;
    for (uint8_t i = 0; i < 16u; ++i) {
        r1 = SPI.transfer(0xFFu);
        if ((r1 & 0x80u) == 0u) break;
    }
    if ((r1 & 0x80u) == 0u) {
        (void)SPI.transfer(0xFFu);  // Second byte of R2 response
    }
    digitalWrite(csPin, HIGH);
    SPI.transfer(0xFFu);
    SPI.endTransaction();
    return (r1 & 0x80u) == 0u;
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
#else
auto& cardFs = SD;
#endif
}  // namespace

void VfsSd::checkCardAliveLocked() const {
#if defined(FIRMWARE_TARGET_ESP8266)
    if (!mounted_) return;
    if (!probeSdCmd13(board::kPinSdCs)) {
        SDFS.end();
        mounted_ = false;
        mountHz_ = 0u;
    }
#endif
}

bool VfsSd::begin() {
    mounted_ = false;
    mountHz_ = 0u;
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
                mountHz_ = hz;
                return true;
            }
            sendCmd16BlockLen512(static_cast<uint8_t>(board::kPinSdCs));
#else
            if (SD.begin(board::kPinSdCs, SPI, hz)) {
                mounted_ = true;
                mountHz_ = hz;
                return true;
            }
#endif
        }
        return false;
    }
}

void VfsSd::setReadOnly(bool ro) {
    if (ro && !readOnly_) {
        writer_.abort();
        // Finish a cancelled upload before reading resumes. Never drive GPIO5
        // against a held key. A longer hold defers cleanup to the next writable
        // session or shutdown, never to a read operation.
        if (writer_.pendingAbort() && bus_.waitSharedKeysReleased(1500u)) writer_.abort();
    }
    readOnly_ = ro;
}

void VfsSd::retryPendingAbort() {
    if (!readOnly_ && writer_.pendingAbort()) writer_.abort();
}

bool VfsSd::end() {
    writer_.abort();
    if (writer_.pendingAbort()) return false;
    if (!mounted_) return true;
    BusGuard guard(bus_, BusMode::kSpiSd);
    if (!guard.acquired()) return false;
    cardFs.end();
    mounted_ = false;
    mountHz_ = 0u;
    return true;
}

core::VfsStat VfsSd::stat(const char* relPath) const {
    if (!mounted_ || !relPath) return {};
    BusGuard guard(bus_, BusMode::kSpiSd);
    if (!guard.acquired()) return {};
#if defined(FIRMWARE_TARGET_ESP8266)
    if (!SDFS.exists(relPath)) {
        if (relPath[0] == '/' && relPath[1] == '\0') checkCardAliveLocked();
        return {};
    }
    File f = SDFS.open(relPath, "r");
#else
    if (!SD.exists(relPath)) return {};
    File f = SD.open(relPath, "r");
#endif
    if (!f) {
        checkCardAliveLocked();
        return {};
    }
    const bool isDir = f.isDirectory();
    const uint32_t sz = isDir ? 0u : static_cast<uint32_t>(f.size());
    f.close();
    platform::yieldCpu();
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
    if (!f || f.isDirectory()) {
        if (f) f.close();
        checkCardAliveLocked();
        return 0u;
    }
    const uint32_t fileSize = static_cast<uint32_t>(f.size());
    if (offset > 0u && !f.seek(offset, SeekSet)) {
        f.close();
        checkCardAliveLocked();
        return 0u;
    }
    // ESP8266 File::read returns int (-1 on I/O error), ESP32 returns size_t.
    const auto result = f.read(dst, len);
    f.close();
    const size_t got = result > 0 && static_cast<size_t>(result) <= len
                           ? static_cast<size_t>(result) : 0u;
    if (got == 0u && offset < fileSize) {
        checkCardAliveLocked();
    }
    platform::yieldCpu();
    const uint32_t elapsed = micros() - start;
    if (elapsed > maxReadUs_) maxReadUs_ = elapsed;
    return got;
}

bool VfsSd::writeAll(const char* relPath, const uint8_t* data, size_t len) {
    auto* writer = openWriteStream(relPath);
    if (!writer) return false;
    if (!writer->write(data, len)) {
        writer->abort();
        return false;
    }
    return writer->commit();
}

bool VfsSd::StreamWriter::open(VfsSd* owner, const char* relPath) {
    if (pendingAbort()) abort();
    if (state_ != State::kIdle || !owner || !owner->mounted_ || owner->readOnly_ ||
        !relPath || !relPath[0] || std::strlen(relPath) >= sizeof(path_)) return false;
    BusGuard guard(owner->bus_, BusMode::kSpiSd);
    if (!guard.acquired()) return false;
    std::strcpy(path_, relPath);
    std::snprintf(part_, sizeof(part_), "%s.part", path_);
#if defined(FIRMWARE_TARGET_ESP8266)
    // SDFS mounts the only FatVolume as the current working volume.
    const bool opened = file_.open(part_, O_WRONLY | O_CREAT | O_EXCL);
#else
    if (cardFs.exists(part_)) return false;
    file_ = cardFs.open(part_, "w");
    const bool opened = static_cast<bool>(file_);
#endif
    if (!opened) {
        owner->checkCardAliveLocked();
        return false;
    }
    owner_ = owner;
    bytes_ = 0;
    removeRetries_ = 2;
    state_ = State::kWriting;
    return true;
}

bool VfsSd::StreamWriter::write(const uint8_t* data, size_t len) {
    if (state_ != State::kWriting) return false;
    if (!owner_->mounted_ || owner_->readOnly_ || (!data && len) || len > UINT32_MAX - bytes_) {
        abort();
        return false;
    }
    if (!len) return true;
    BusGuard guard(owner_->bus_, BusMode::kSpiSd);
    if (!guard.acquired()) {
        state_ = State::kAborting;
        return false;
    }
    if (file_.write(data, len) != len) {
        discardLocked();
        return false;
    }
    bytes_ += static_cast<uint32_t>(len);
    platform::yieldCpu();
    return true;
}

bool VfsSd::StreamWriter::publishLocked() {
    // Check the closed file before touching the old name, including on targets
    // where the FS API does not expose a fallible close.
    File check = cardFs.open(part_, "r");
    if (!check) return false;
    const bool complete = !check.isDirectory() && check.size() == bytes_;
    check.close();
    if (!complete) return false;

    char backup[sizeof(path_) + 4];
    std::snprintf(backup, sizeof(backup), "%s.old", path_);
    if (cardFs.exists(backup)) return false;
    const bool replace = cardFs.exists(path_);
    if (replace) {
        File old = cardFs.open(path_, "r");
        if (!old || old.isDirectory()) return false;
        old.close();
        if (!cardFs.rename(path_, backup)) return false;
    }
    if (!cardFs.rename(part_, path_)) {
        // If rollback itself fails, leave the user's copy at .old.
        if (replace) (void)cardFs.rename(backup, path_);
        return false;
    }
    // A failed backup removal leaves a recoverable copy, never delete the new file.
    return !replace || cardFs.remove(backup);
}

bool VfsSd::StreamWriter::commit() {
    if (state_ != State::kWriting || !owner_->mounted_ || owner_->readOnly_) {
        abort();
        return false;
    }
    BusGuard guard(owner_->bus_, BusMode::kSpiSd);
    if (!guard.acquired()) {
        state_ = State::kAborting;
        return false;
    }
#if defined(FIRMWARE_TARGET_ESP8266)
    const bool synced = file_.sync();
    const bool closed = file_.close();
#else
    file_.flush();
    const bool synced = file_.getWriteError() == 0;
    file_.close();
    const bool closed = true;
#endif
    if (!synced || !closed || !publishLocked()) {
        discardLocked();
        return false;
    }
    state_ = State::kIdle;
    platform::yieldCpu();
    return true;
}

void VfsSd::StreamWriter::discardLocked() {
    if (file_) file_.close();
    if (owner_->mounted_ && !cardFs.remove(part_)) {
        owner_->checkCardAliveLocked();
        // Bound retries on a write-protected card. An orphaned .part is
        // preserved and blocks same-name uploads until explicitly removed.
        if (owner_->mounted_ && removeRetries_ && cardFs.exists(part_)) {
            --removeRetries_;
            state_ = State::kAborting;
            return;
        }
    }
    state_ = State::kIdle;
}

void VfsSd::StreamWriter::abort() {
    if (state_ == State::kIdle) return;
    state_ = State::kAborting;
    BusGuard guard(owner_->bus_, BusMode::kSpiSd);
    if (guard.acquired()) discardLocked();
}

core::IStreamWriter* VfsSd::openWriteStream(const char* relPath) {
    if (!mounted_ || readOnly_ || !relPath) return nullptr;
    return writer_.open(this, relPath) ? &writer_ : nullptr;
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
    if (count == 0u) {
        checkCardAliveLocked();
    }
    platform::yieldCpu();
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

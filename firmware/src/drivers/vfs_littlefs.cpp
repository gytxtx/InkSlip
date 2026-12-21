#include "vfs_littlefs.h"

#include "boards/board_select.h"
#include "fhs_paths.h"
#include "progmem.h"

#if INKSLIP_TARGET_EMBEDDED
#include <LittleFS.h>
#include <cstdio>
#include <cstring>

namespace drivers {

bool VfsLittleFs::begin() {
#if INKSLIP_TARGET_ESP32_FAMILY
    mounted_ = LittleFS.begin(false);
#else
    // The Core also defaults to auto-format. Only explicit provisioning may erase.
    mounted_ = LittleFS.setConfig(LittleFSConfig(false)) && LittleFS.begin();
#endif
    if (mounted_) {
        // Ensure canonical Linux FHS directories exist (ADR-0009).
        static const char kFhsDirs[10][17] INKSLIP_PROGMEM = {
            "/etc", "/usr", "/usr/fonts", "/var", "/var/state",
            "/var/state/books", "/var/cache", "/var/cache/idx", "/books", "/fonts"
        };
        char dirBuf[17]{};
        for (size_t i = 0; i < sizeof(kFhsDirs) / sizeof(kFhsDirs[0]); ++i) {
            INKSLIP_PGM_STRNCPY(dirBuf, kFhsDirs[i], sizeof(dirBuf) - 1u);
            dirBuf[sizeof(dirBuf) - 1u] = '\0';
            if (!LittleFS.exists(dirBuf) && !LittleFS.mkdir(dirBuf)) {
                LittleFS.end();
                mounted_ = false;
                break;
            }
        }
    }
    return mounted_;
}

core::VfsStat VfsLittleFs::stat(const char* relPath) const {
    if (!mounted_ || !relPath || !LittleFS.exists(relPath)) return {};
    File f = LittleFS.open(relPath, "r");
    if (!f) return {};
    const bool isDir = f.isDirectory();
    const uint32_t sz = isDir ? 0u : static_cast<uint32_t>(f.size());
    f.close();
    return {sz, true, isDir, false};
}

size_t VfsLittleFs::readAt(const char* relPath, uint32_t offset, uint8_t* dst, size_t len) const {
    if (!mounted_ || !relPath || !dst || len == 0u) return 0u;
    if (std::strcmp(relPath, vfs::kSystemDefaultFont) == 0) {
        // RFNT binary searches perform many tiny seeks. Reuse the read handle
        // only for this immutable resource and only within a single loop.
        if (!systemFont_) systemFont_ = LittleFS.open(relPath, "r");
        if (!systemFont_ || !systemFont_.seek(offset, SeekSet)) return 0u;
        return systemFont_.read(dst, len);
    }
    File f = LittleFS.open(relPath, "r");
    if (!f || f.isDirectory()) return 0u;
    if (offset > 0u && !f.seek(offset, SeekSet)) {
        f.close();
        return 0u;
    }
    const size_t got = f.read(dst, len);
    f.close();
    return got;
}

bool VfsLittleFs::writeAll(const char* relPath, const uint8_t* data, size_t len) {
    if (!mounted_ || !relPath) return false;
    File f = LittleFS.open(relPath, "w");
    if (!f) return false;
    const size_t wrote = len > 0u ? f.write(data, len) : 0u;
    f.close();
    return wrote == len;
}

bool VfsLittleFs::StreamWriter::open(const char* path) {
    abort();
    if (!path || !path[0] || std::strlen(path) >= sizeof(path_)) return false;
    std::snprintf(path_, sizeof(path_), "%s", path);
    file_ = LittleFS.open(path_, "w");
    open_ = static_cast<bool>(file_);
    return open_;
}

bool VfsLittleFs::StreamWriter::write(const uint8_t* data, size_t len) {
    if (!open_) return false;
    return len == 0u || file_.write(data, len) == len;
}

bool VfsLittleFs::StreamWriter::commit() {
    if (!open_) return false;
    file_.flush();
    file_.close();
    open_ = false;
    return true;
}

void VfsLittleFs::StreamWriter::abort() {
    if (open_) {
        file_.close();
        open_ = false;
        if (path_[0]) LittleFS.remove(path_);
    }
}

core::IStreamWriter* VfsLittleFs::openWriteStream(const char* relPath) {
    if (!mounted_ || !relPath) return nullptr;
    return writer_.open(relPath) ? &writer_ : nullptr;
}

bool VfsLittleFs::mkdir(const char* relPath) {
    return mounted_ && relPath && (LittleFS.exists(relPath) || LittleFS.mkdir(relPath));
}

bool VfsLittleFs::remove(const char* relPath) {
    if (!mounted_ || !relPath || !LittleFS.exists(relPath)) return false;
    File f = LittleFS.open(relPath, "r");
    const bool isDir = f && f.isDirectory();
    if (f) f.close();
    return isDir ? LittleFS.rmdir(relPath) : LittleFS.remove(relPath);
}

bool VfsLittleFs::rename(const char* oldRelPath, const char* newRelPath) {
    return mounted_ && oldRelPath && newRelPath && LittleFS.rename(oldRelPath, newRelPath);
}

size_t VfsLittleFs::listDir(const char* relPath, core::VfsDirEntry* out, size_t maxEntries) const {
    if (!mounted_ || !relPath || !out || maxEntries == 0u) return 0u;
    size_t count = 0;
#if defined(FIRMWARE_TARGET_ESP8266)
    Dir d = LittleFS.openDir(relPath);
    while (count < maxEntries && d.next()) {
        out[count] = {};
        const String nm = d.fileName();
        const char* base = vfs::baseName(nm.c_str());
        std::snprintf(out[count].name, sizeof(out[count].name), "%s", base);
        out[count].isDir = d.isDirectory();
        out[count].size = out[count].isDir ? 0u : static_cast<uint32_t>(d.fileSize());
        ++count;
    }
#else
    File dir = LittleFS.open(relPath);
    if (!dir || !dir.isDirectory()) return 0u;
    File ent = dir.openNextFile();
    while (ent && count < maxEntries) {
        out[count] = {};
        const char* base = vfs::baseName(ent.name());
        std::snprintf(out[count].name, sizeof(out[count].name), "%s", base);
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

core::StorageStats VfsLittleFs::storageStats() const {
    if (!mounted_) return {};
#if defined(FIRMWARE_TARGET_ESP8266)
    FSInfo64 info{};
    if (!LittleFS.info64(info)) return {0u, 0u, true, false};
    return {info.totalBytes, info.usedBytes, true, false};
#else
    return {static_cast<uint64_t>(LittleFS.totalBytes()),
            static_cast<uint64_t>(LittleFS.usedBytes()), true, false};
#endif
}

}  // namespace drivers
#endif

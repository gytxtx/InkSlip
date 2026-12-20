#include "sd_library.h"

#if INKSLIP_TARGET_EMBEDDED
#include <Arduino.h>
#include <cstdio>
#include <cstring>
#include <strings.h>

namespace drivers {

FsBookLibrary::FsBookLibrary(BusManager& bus, StorageManager& storage)
    : bus_(bus), storage_(storage) {}

bool FsBookLibrary::hasTxtExt(const char* name) {
    if (!name) return false;
    const size_t len = std::strlen(name);
    if (len < 5) return false;
    const char* ext = name + (len - 4);
    return (ext[0] == '.') &&
           (ext[1] == 't' || ext[1] == 'T') &&
           (ext[2] == 'x' || ext[2] == 'X') &&
           (ext[3] == 't' || ext[3] == 'T');
}

bool FsBookLibrary::isSkippedFlatDirName(const char* name) {
    if (!name || name[0] == '\0' || name[0] == '.') return true;
    return (std::strcmp(name, "System Volume Information") == 0) ||
           (std::strcmp(name, "FOUND.000") == 0) ||
           (std::strcmp(name, "fonts") == 0) ||
           (std::strcmp(name, "FONTS") == 0) ||
           (std::strcmp(name, "system") == 0) ||
           (std::strcmp(name, "SYSTEM") == 0) ||
           (std::strcmp(name, "config") == 0) ||
           (std::strcmp(name, "idx") == 0);
}

uint32_t FsBookLibrary::hashBookKey(bool fromSd, const char* path) {
    uint32_t h = 2166136261u;
    h ^= static_cast<uint8_t>(fromSd ? 'S' : 'F');
    h *= 16777619u;
    if (path) {
        for (const char* p = path; *p != '\0'; ++p) {
            h ^= static_cast<uint8_t>(*p);
            h *= 16777619u;
        }
    }
    return h;
}

void FsBookLibrary::bookmarkStorePath(bool fromSd, const char* path, char* out, size_t cap) {
    if (!out || cap == 0) return;
    const uint32_t key = hashBookKey(fromSd, path);
    std::snprintf(out, cap, "/idx/%08x.rbmk", static_cast<unsigned>(key));
}

void FsBookLibrary::scanFlatDir(fs::FS& fs, const char* dirPath, bool isSd, uint8_t depth) {
    if (count_ >= kMaxFlatBooks) return;

    platform::DirIterator dir;
    if (!dir.open(fs, dirPath)) return;
    char fname[sizeof(CompactEntry::name) + 1]{};
    bool isDir = false;
    uint32_t fsize = 0u;
    while (count_ < kMaxFlatBooks && dir.next(fname, sizeof(fname), isDir, fsize)) {
        const size_t fnameLen = std::strlen(fname);
        if (fnameLen == 0u || fnameLen >= sizeof(CompactEntry::name)) continue;

        char fullPath[96];
        if (std::strlen(dirPath) + (dirPath[1] ? 1u : 0u) + fnameLen >= sizeof(fullPath)) continue;
        if (std::strcmp(dirPath, "/") == 0) {
            std::snprintf(fullPath, sizeof(fullPath), "/%s", fname);
        } else {
            std::snprintf(fullPath, sizeof(fullPath), "%s/%s", dirPath, fname);
        }

        if (isDir) {
            if (depth < kMaxScanDepth && !isSkippedFlatDirName(fname)) {
                scanFlatDir(fs, fullPath, isSd, static_cast<uint8_t>(depth + 1));
            }
            continue;
        }

        if (!hasTxtExt(fname)) continue;

        // Deduplicate by (fromSd, path)
        bool dup = false;
        for (uint16_t i = 0; i < count_; ++i) {
            const bool eSd = (storageBuf_.flat.entries[i].flags & kFlagSd) != 0;
            if (eSd == isSd && std::strcmp(storageBuf_.flat.paths[i], fullPath) == 0) {
                dup = true;
                break;
            }
        }
        if (dup) continue;

        CompactEntry& e = storageBuf_.flat.entries[count_];
        std::snprintf(e.name, sizeof(e.name), "%.*s",
                      static_cast<int>(sizeof(e.name) - 1), fname);
        e.fileSize = fsize;
        e.flags = isSd ? kFlagSd : 0u;
        std::snprintf(storageBuf_.flat.paths[count_], sizeof(storageBuf_.flat.paths[count_]), "%s", fullPath);
        ++count_;
    }
}

uint16_t FsBookLibrary::refresh() {
    count_ = 0;
    viewMode_ = ViewMode::kFlatBooks;
    std::snprintf(locationLabel_, sizeof(locationLabel_), "/");

    if (storage_.isSdReady()) {
        bus_.acquire(BusMode::kSpiSd);
        fs::FS& sd = storage_.sdFs();
        if (sd.exists("/books")) {
            scanFlatDir(sd, "/books", true, 0);
        }
        scanFlatDir(sd, "/", true, 0);
        bus_.release();
    }
    if (storage_.isLittleFsReady()) {
        fs::FS& lfs = storage_.internalFs();
        if (lfs.exists("/books")) {
            scanFlatDir(lfs, "/books", false, 0);
        }
        scanFlatDir(lfs, "/", false, 0);
    }
    return count_;
}

void FsBookLibrary::updateLocationLabel() {
    if (viewMode_ == ViewMode::kStorageRoot) {
        std::snprintf(locationLabel_, sizeof(locationLabel_), "STORAGE");
        return;
    }
    const char* prefix = browseSd_ ? "SD:" : "FS:";
    std::snprintf(locationLabel_, sizeof(locationLabel_), "%s%.*s",
                  prefix, static_cast<int>(sizeof(locationLabel_) - 4), currentDir_);
}

bool FsBookLibrary::browseRoot() {
    count_ = 0;
    viewMode_ = ViewMode::kStorageRoot;
    currentDir_[0] = '/';
    currentDir_[1] = '\0';

    if (storage_.isSdReady()) {
        CompactEntry& e = storageBuf_.dir[count_++];
        std::snprintf(e.name, sizeof(e.name), "SD");
        e.fileSize = 0;
        e.flags = kFlagSd | kFlagDir;
    }
    if (storage_.isLittleFsReady()) {
        CompactEntry& e = storageBuf_.dir[count_++];
        std::snprintf(e.name, sizeof(e.name), "Flash");
        e.fileSize = 0;
        e.flags = kFlagDir;
    }
    updateLocationLabel();
    return count_ > 0;
}

void FsBookLibrary::sortDirectoryEntries() {
    // Keep index 0 ("[..]") pinned; sort remaining entries: directories first, then A-Z.
    if (count_ <= 2) return;
    for (uint16_t i = 1; i < count_; ++i) {
        CompactEntry key = storageBuf_.dir[i];
        const bool keyDir = (key.flags & kFlagDir) != 0;
        uint16_t j = i;
        while (j > 1) {
            const CompactEntry& prev = storageBuf_.dir[j - 1];
            const bool prevDir = (prev.flags & kFlagDir) != 0;
            bool shouldSwap = false;
            if (keyDir != prevDir) {
                shouldSwap = keyDir && !prevDir;
            } else {
                shouldSwap = (std::strcmp(key.name, prev.name) < 0);
            }
            if (!shouldSwap) break;
            storageBuf_.dir[j] = prev;
            --j;
        }
        storageBuf_.dir[j] = key;
    }
}

bool FsBookLibrary::browseDirectory(bool isSd, const char* dirPath) {
    if (isSd && !storage_.isSdReady()) return false;
    if (!isSd && !storage_.isLittleFsReady()) return false;

    count_ = 0;
    viewMode_ = ViewMode::kDirectory;
    browseSd_ = isSd;
    if (dirPath != currentDir_)
        std::snprintf(currentDir_, sizeof(currentDir_), "%s", (dirPath && dirPath[0]) ? dirPath : "/");

    // Entry 0: always parent directory link ".."
    {
        CompactEntry& up = storageBuf_.dir[count_++];
        std::snprintf(up.name, sizeof(up.name), "..");
        up.fileSize = 0;
        up.flags = static_cast<uint8_t>((isSd ? kFlagSd : 0u) | kFlagDir | kFlagParent);
    }

    if (isSd) bus_.acquire(BusMode::kSpiSd);
    fs::FS& targetFs = isSd ? storage_.sdFs() : storage_.internalFs();
    platform::DirIterator dir;
    if (dir.open(targetFs, currentDir_)) {
        char fname[sizeof(CompactEntry::name) + 1]{};
        bool isDir = false;
        uint32_t fsize = 0u;
        while (count_ < kMaxEntries && dir.next(fname, sizeof(fname), isDir, fsize)) {
            const size_t fnameLen = std::strlen(fname);
            if (fnameLen == 0u) continue;
            if (fname[0] == '.' || std::strcmp(fname, "System Volume Information") == 0 ||
                (!isSd && std::strcmp(currentDir_, "/") == 0 &&
                 (std::strcmp(fname, "idx") == 0 || std::strcmp(fname, "config") == 0))) continue;

            if (fnameLen >= sizeof(CompactEntry::name) ||
                std::strlen(currentDir_) + (currentDir_[1] ? 1u : 0u) + fnameLen >= sizeof(currentDir_)) continue;
            CompactEntry& e = storageBuf_.dir[count_++];
            std::snprintf(e.name, sizeof(e.name), "%.*s",
                          static_cast<int>(sizeof(e.name) - 1), fname);
            e.fileSize = isDir ? 0u : fsize;
            e.flags = static_cast<uint8_t>((isSd ? kFlagSd : 0u) | (isDir ? kFlagDir : 0u));
        }
    }
    if (isSd) bus_.release();

    sortDirectoryEntries();
    updateLocationLabel();
    return true;
}

void FsBookLibrary::buildEntryPath(uint16_t index, char* out, size_t cap) const {
    if (index >= count_ || cap == 0) {
        if (cap > 0) out[0] = '\0';
        return;
    }
    if (viewMode_ == ViewMode::kFlatBooks) {
        std::snprintf(out, cap, "%s", storageBuf_.flat.paths[index]);
        return;
    }
    if (viewMode_ == ViewMode::kStorageRoot) {
        std::snprintf(out, cap, "/");
        return;
    }
    const CompactEntry& e = storageBuf_.dir[index];
    if ((e.flags & kFlagParent) != 0) {
        std::snprintf(out, cap, "..");
        return;
    }
    if (std::strcmp(currentDir_, "/") == 0) {
        std::snprintf(out, cap, "/%s", e.name);
    } else {
        std::snprintf(out, cap, "%s/%s", currentDir_, e.name);
    }
}

bool FsBookLibrary::enterDirectory(uint16_t index) {
    if (index >= count_ || viewMode_ == ViewMode::kFlatBooks) return false;
    const CompactEntry e = storageBuf_.dir[index];
    if ((e.flags & kFlagDir) == 0) return false;

    if (viewMode_ == ViewMode::kStorageRoot) {
        return browseDirectory((e.flags & kFlagSd) != 0, "/");
    }
    if ((e.flags & kFlagParent) != 0) {
        return navigateUp();
    }
    char nextDir[96];
    buildEntryPath(index, nextDir, sizeof(nextDir));
    return browseDirectory(browseSd_, nextDir);
}

bool FsBookLibrary::navigateUp() {
    if (viewMode_ != ViewMode::kDirectory) {
        return false;
    }
    if (std::strcmp(currentDir_, "/") == 0) {
        return browseRoot();
    }
    char parent[96];
    std::snprintf(parent, sizeof(parent), "%s", currentDir_);
    char* slash = std::strrchr(parent, '/');
    if (!slash || slash == parent) {
        parent[0] = '/';
        parent[1] = '\0';
    } else {
        *slash = '\0';
    }
    return browseDirectory(browseSd_, parent);
}

bool FsBookLibrary::isActiveBook(const char* path, bool fromSd) const {
    if (!hasActiveStream_ || !path || fromSd != activeSd_) return false;
    return fromSd ? (strcasecmp(path, activePath_) == 0)
                  : (std::strcmp(path, activePath_) == 0);
}

void FsBookLibrary::removeIndexCache(const char* path, bool fromSd) const {
    if (!path || !storage_.isLittleFsReady()) return;
    const uint32_t key = hashBookKey(fromSd, path);
    char cachePath[32];
    std::snprintf(cachePath, sizeof(cachePath), "/idx/%08x.ridx", static_cast<unsigned>(key));
    fs::FS& lfs = storage_.internalFs();
    if (lfs.exists(cachePath)) lfs.remove(cachePath);
}

bool FsBookLibrary::deleteBookByPath(const char* path, bool fromSd) {
    if (!path || path[0] != '/') return false;
    if (!hasTxtExt(path) || isActiveBook(path, fromSd)) return false;
    if ((fromSd && !storage_.isSdReady()) || (!fromSd && !storage_.isLittleFsReady())) return false;
    // A reversible rename, never a permanent unlink. Preserve the exact extension/case.
    const auto* name = std::strrchr(path, '/');
    if (!name || std::strlen(path) + 4 >= sizeof(currentDir_) ||
        std::strlen(name + 1) + 4 >= sizeof(CompactEntry::name)) return false;
    char archived[96];
    std::snprintf(archived, sizeof(archived), "%.91s.del", path);
    if (fromSd) bus_.acquire(BusMode::kSpiSd);
    auto& fs = fromSd ? storage_.sdFs() : storage_.internalFs();
    const bool ok = !fs.exists(archived) && fs.rename(path, archived);
    if (fromSd) bus_.release();

    if (ok && hasTxtExt(path)) {
        removeIndexCache(path, fromSd);
        // Retain bookmarks and progress for re-import. Only the page cache is disposable.
    }
    return ok;
}

bool FsBookLibrary::restoreBookByPath(const char* archivedPath, bool fromSd) {
    if (!archivedPath || archivedPath[0] != '/') return false;
    if ((fromSd && !storage_.isSdReady()) || (!fromSd && !storage_.isLittleFsReady())) return false;
    const size_t n = std::strlen(archivedPath);
    if (n < 9 || n >= sizeof(currentDir_) || std::strcmp(archivedPath + n - 4, ".del") != 0) {
        return false;
    }
    char original[96];
    std::memcpy(original, archivedPath, n - 4);
    original[n - 4] = '\0';
    if (!hasTxtExt(original)) return false;
    if (fromSd) bus_.acquire(BusMode::kSpiSd);
    auto& fs = fromSd ? storage_.sdFs() : storage_.internalFs();
    const bool ok = !fs.exists(original) && fs.rename(archivedPath, original);
    if (fromSd) bus_.release();
    return ok;
}

bool FsBookLibrary::restoreEntry(uint16_t index) {
    if (viewMode_ != ViewMode::kDirectory || index >= count_ || (storageBuf_.dir[index].flags & kFlagDir))
        return false;
    char path[96];
    buildEntryPath(index, path, sizeof(path));
    const bool ok = restoreBookByPath(path, browseSd_);
    if (ok) browseDirectory(browseSd_, currentDir_);
    return ok;
}

bool FsBookLibrary::deleteEntry(uint16_t index) {
    if (index >= count_) return false;
    const CompactEntry e = activeEntries()[index];
    if ((e.flags & kFlagDir) != 0 || (e.flags & kFlagParent) != 0) {
        return false;
    }
    char targetPath[128];
    buildEntryPath(index, targetPath, sizeof(targetPath));
    const bool isSd = (e.flags & kFlagSd) != 0;

    const bool ok = deleteBookByPath(targetPath, isSd);
    if (ok && viewMode_ == ViewMode::kDirectory) {
        browseDirectory(browseSd_, currentDir_);
    } else if (ok && viewMode_ == ViewMode::kFlatBooks) {
        refresh();
    }
    return ok;
}

bool FsBookLibrary::getEntry(uint16_t index, hal::BookEntry& out) const {
    if (index >= count_) return false;
    const CompactEntry& e = activeEntries()[index];
    std::snprintf(out.name, sizeof(out.name), "%s", e.name);
    buildEntryPath(index, out.path, sizeof(out.path));
    out.fileSize = e.fileSize;
    out.fromSd = (e.flags & kFlagSd) != 0;
    out.isDir = (e.flags & kFlagDir) != 0;
    out.isParent = (e.flags & kFlagParent) != 0;
    return true;
}

const hal::IReadStream* FsBookLibrary::openBookByPath(const char* path, bool fromSd) {
    if (!path || path[0] == '\0') return nullptr;
    if (std::strlen(path) >= sizeof(activePath_) || !hasTxtExt(path)) return nullptr;
    if (fromSd && !storage_.isSdReady()) return nullptr;
    if (!fromSd && !storage_.isLittleFsReady()) return nullptr;

    closeActiveBook();
    fs::FS& targetFs = fromSd ? storage_.sdFs() : storage_.internalFs();
    if (!activeStream_.open(targetFs, path, &bus_, fromSd)) {
        return nullptr;
    }
    hasActiveStream_ = true;
    activeSd_ = fromSd;
    std::snprintf(activePath_, sizeof(activePath_), "%s", path);
    if (storage_.isLittleFsReady()) {
        const uint32_t key = hashBookKey(fromSd, path);
        char idxPath[32];
        char bmkPath[32];
        std::snprintf(idxPath, sizeof(idxPath), "/idx/%08x.ridx", static_cast<unsigned>(key));
        std::snprintf(bmkPath, sizeof(bmkPath), "/idx/%08x.rbmk", static_cast<unsigned>(key));
        activeIndexStore_.setPath(idxPath);
        activeBookmarkStore_.setPath(bmkPath);
    }
    return &activeStream_;
}

const hal::IReadStream* FsBookLibrary::openBook(uint16_t index) {
    if (index >= count_) return nullptr;
    const CompactEntry& e = activeEntries()[index];
    if ((e.flags & kFlagDir) != 0) return nullptr;
    char targetPath[128];
    buildEntryPath(index, targetPath, sizeof(targetPath));
    return openBookByPath(targetPath, (e.flags & kFlagSd) != 0);
}

void FsBookLibrary::closeActiveBook() {
    activeStream_.close();
    hasActiveStream_ = false;
    activeIndexStore_.setPath(nullptr);
    activeBookmarkStore_.setPath(nullptr);
}

}  // namespace drivers
#endif

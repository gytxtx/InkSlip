#pragma once

#include "fs_storage.h"
#include "library_if.h"

namespace drivers {

#if INKSLIP_TARGET_EMBEDDED

// Compact book library & full-disk file manager over MicroSD and LittleFS.
class FsBookLibrary : public hal::IBookLibrary {
public:
    static constexpr uint16_t kMaxEntries = 48;

    FsBookLibrary(BusManager& bus, StorageManager& storage);

    uint16_t refresh() override;
    uint16_t count() const override { return count_; }
    bool getEntry(uint16_t index, hal::BookEntry& out) const override;
    const hal::IReadStream* openBook(uint16_t index) override;
    void closeActiveBook() override;

    bool supportsFileManager() const override { return true; }
    bool browseRoot() override;
    bool enterDirectory(uint16_t index) override;
    bool navigateUp() override;
    bool deleteEntry(uint16_t index) override;
    bool restoreEntry(uint16_t index) override;
    bool deleteBookByPath(const char* path, bool fromSd);
    bool restoreBookByPath(const char* archivedPath, bool fromSd);
    bool isActiveBook(const char* path, bool fromSd) const;
    bool hasActiveBook() const { return hasActiveStream_; }
    const char* activeBookPath() const { return hasActiveStream_ ? activePath_ : ""; }
    bool activeBookFromSd() const { return activeSd_; }
    void removeIndexCache(const char* path, bool fromSd) const;
    static uint32_t hashBookKey(bool fromSd, const char* path);
    static void bookmarkStorePath(bool fromSd, const char* path, char* out, size_t cap);
    const char* currentLocation() const override { return locationLabel_; }
    const hal::IReadStream* openBookByPath(const char* path, bool fromSd) override;

    const hal::IReadStream* activeStream() const override {
        return hasActiveStream_ ? &activeStream_ : nullptr;
    }
    hal::IIndexStore* activeIndexStore() override {
        return activeIndexStore_.hasPath() ? &activeIndexStore_ : nullptr;
    }
    hal::IIndexStore* activeBookmarkStore() override {
        return activeBookmarkStore_.hasPath() ? &activeBookmarkStore_ : nullptr;
    }

private:
    static constexpr uint8_t kMaxScanDepth = 2;

    enum class ViewMode : uint8_t {
        kFlatBooks = 0,
        kStorageRoot,
        kDirectory,
    };

    struct CompactEntry {
        char name[64] = {0};
        uint32_t fileSize = 0;
        uint8_t flags = 0;  // bit0=fromSd, bit1=isDir, bit2=isParent
    };
    static constexpr uint8_t kFlagSd     = 0x01u;
    static constexpr uint8_t kFlagDir    = 0x02u;
    static constexpr uint8_t kFlagParent = 0x04u;

    void scanFlatDir(fs::FS& fs, const char* dirPath, bool isSd, uint8_t depth,
                     bool skipBooksChild = false);
    bool browseDirectory(bool isSd, const char* dirPath);
    void sortDirectoryEntries();
    void updateLocationLabel();
    void buildEntryPath(uint16_t index, char* out, size_t cap) const;
    static bool hasTxtExt(const char* name);
    static bool isSkippedFlatDirName(const char* name);

    CompactEntry* activeEntries() {
        return viewMode_ == ViewMode::kFlatBooks ? storageBuf_.flat.entries : storageBuf_.dir;
    }
    const CompactEntry* activeEntries() const {
        return viewMode_ == ViewMode::kFlatBooks ? storageBuf_.flat.entries : storageBuf_.dir;
    }

    BusManager& bus_;
    StorageManager& storage_;
    // Flat book mode stores up to 24 books + full paths; directory mode stores up to 48 entries.
    // Sharing the backing buffer saves ~1 KB of static DRAM while allowing 64-byte UTF-8 filenames.
    static constexpr uint16_t kMaxFlatBooks = 24;
    struct FlatView {
        CompactEntry entries[kMaxFlatBooks];
        char paths[kMaxFlatBooks][96];
    };
    union ViewStorage {
        CompactEntry dir[kMaxEntries];
        FlatView flat;
        ViewStorage() : dir{} {}
    } storageBuf_;
    uint16_t count_ = 0;
    ViewMode viewMode_ = ViewMode::kFlatBooks;
    bool browseSd_ = true;
    char currentDir_[96] = "/";
    char locationLabel_[40] = "/";
    FsReadStream activeStream_;
    char activePath_[96]{};
    bool activeSd_ = false;
    bool hasActiveStream_ = false;
    LittleFsIndexStore activeIndexStore_;
    LittleFsIndexStore activeBookmarkStore_;
};

#endif  // INKSLIP_TARGET_EMBEDDED

}  // namespace drivers

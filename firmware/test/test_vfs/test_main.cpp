#include <unity.h>

#include <cstring>

#include "fhs_paths.h"
#include "file_browser.h"
#include "mount_table.h"
#include "record_store.h"

namespace {

// In-memory IVfsBackend test adapter (zero heap, fixed slots).
class MemoryVfsBackend final : public core::IVfsBackend {
public:
    static constexpr size_t kMaxNodes = 24;
    static constexpr size_t kMaxFileBytes = 512;

    bool mounted = true;
    bool readOnly = false;
    bool failPublish = false;

    bool isMounted() const override { return mounted; }
    bool isReadOnly() const override { return readOnly; }

    core::VfsStat stat(const char* relPath) const override {
        if (!mounted) return {};
        if (std::strcmp(relPath, "/") == 0) {
            return {0u, true, true, readOnly};
        }
        const int idx = find(relPath);
        if (idx < 0) return {};
        return {nodes_[idx].size, true, nodes_[idx].isDir, readOnly};
    }

    size_t readAt(const char* relPath, uint32_t offset, uint8_t* dst, size_t len) const override {
        const int idx = find(relPath);
        if (idx < 0 || nodes_[idx].isDir || offset >= nodes_[idx].size) return 0u;
        const size_t avail = nodes_[idx].size - offset;
        const size_t toCopy = len < avail ? len : avail;
        std::memcpy(dst, nodes_[idx].data + offset, toCopy);
        return toCopy;
    }

    bool writeAll(const char* relPath, const uint8_t* data, size_t len) override {
        if (!mounted || readOnly || len > kMaxFileBytes) return false;
        int idx = find(relPath);
        if (idx < 0) {
            idx = alloc();
            if (idx < 0) return false;
            std::snprintf(nodes_[idx].path, sizeof(nodes_[idx].path), "%s", relPath);
        }
        nodes_[idx].used = true;
        nodes_[idx].isDir = false;
        nodes_[idx].size = static_cast<uint32_t>(len);
        if (len > 0u) std::memcpy(nodes_[idx].data, data, len);
        return true;
    }

    core::IStreamWriter* openWriteStream(const char* relPath) override {
        if (!mounted || readOnly) return nullptr;
        writer_.reset(this, relPath);
        return &writer_;
    }

    bool mkdir(const char* relPath) override {
        if (!mounted || readOnly) return false;
        if (find(relPath) >= 0) return true;
        const int idx = alloc();
        if (idx < 0) return false;
        nodes_[idx].used = true;
        nodes_[idx].isDir = true;
        nodes_[idx].size = 0;
        std::snprintf(nodes_[idx].path, sizeof(nodes_[idx].path), "%s", relPath);
        return true;
    }

    bool remove(const char* relPath) override {
        if (!mounted || readOnly) return false;
        const int idx = find(relPath);
        if (idx < 0) return false;
        nodes_[idx] = {};
        return true;
    }

    bool rename(const char* oldRelPath, const char* newRelPath) override {
        if (!mounted || readOnly) return false;
        if (failPublish && std::strstr(oldRelPath, ".tmp")) return false;
        const int idx = find(oldRelPath);
        if (idx < 0) return false;
        const int dstIdx = find(newRelPath);
        if (dstIdx >= 0 && dstIdx != idx) nodes_[dstIdx] = {};
        std::snprintf(nodes_[idx].path, sizeof(nodes_[idx].path), "%s", newRelPath);
        return true;
    }

    size_t listDir(const char* relPath, core::VfsDirEntry* out, size_t maxEntries) const override {
        if (!mounted || !out || maxEntries == 0u) return 0u;
        const size_t dirLen = std::strlen(relPath);
        const bool isRoot = (dirLen == 1u && relPath[0] == '/');
        size_t count = 0;
        for (size_t i = 0; i < kMaxNodes && count < maxEntries; ++i) {
            if (!nodes_[i].used) continue;
            const char* p = nodes_[i].path;
            const char* child = nullptr;
            if (isRoot) {
                if (p[0] != '/' || p[1] == '\0') continue;
                child = p + 1;
            } else {
                if (std::strncmp(p, relPath, dirLen) != 0 || p[dirLen] != '/') continue;
                child = p + dirLen + 1;
            }
            if (std::strchr(child, '/') != nullptr) continue;  // Direct children only
            out[count] = {};
            std::snprintf(out[count].name, sizeof(out[count].name), "%s", child);
            out[count].size = nodes_[i].size;
            out[count].isDir = nodes_[i].isDir;
            ++count;
        }
        return count;
    }

    core::StorageStats storageStats() const override {
        uint64_t used = 0;
        for (size_t i = 0; i < kMaxNodes; ++i) {
            if (nodes_[i].used) used += nodes_[i].size;
        }
        return {kMaxNodes * kMaxFileBytes, used, mounted, readOnly};
    }

private:
    struct Node {
        bool used = false;
        bool isDir = false;
        uint32_t size = 0;
        char path[128]{};
        uint8_t data[kMaxFileBytes]{};
    };

    class StreamWriter final : public core::IStreamWriter {
    public:
        void reset(MemoryVfsBackend* owner, const char* path) {
            owner_ = owner;
            len_ = 0;
            active_ = true;
            std::snprintf(path_, sizeof(path_), "%s", path);
        }
        bool write(const uint8_t* data, size_t len) override {
            if (!active_ || len_ + len > kMaxFileBytes) return false;
            std::memcpy(buf_ + len_, data, len);
            len_ += len;
            return true;
        }
        bool commit() override {
            if (!active_ || !owner_) return false;
            active_ = false;
            return owner_->writeAll(path_, buf_, len_);
        }
        void abort() override {
            active_ = false;
            len_ = 0;
        }
    private:
        MemoryVfsBackend* owner_ = nullptr;
        char path_[128]{};
        uint8_t buf_[kMaxFileBytes]{};
        size_t len_ = 0;
        bool active_ = false;
    };

    int find(const char* path) const {
        for (size_t i = 0; i < kMaxNodes; ++i) {
            if (nodes_[i].used && std::strcmp(nodes_[i].path, path) == 0) return static_cast<int>(i);
        }
        return -1;
    }

    int alloc() const {
        for (size_t i = 0; i < kMaxNodes; ++i) {
            if (!nodes_[i].used) return static_cast<int>(i);
        }
        return -1;
    }

    Node nodes_[kMaxNodes]{};
    StreamWriter writer_{};
};

}  // namespace

void setUp() {}
void tearDown() {}

void test_fhs_path_normalization_and_isolation() {
    char out[128] = {};
    TEST_ASSERT_TRUE(vfs::normalizePath("//books/./novel.txt/", out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("/books/novel.txt", out);
    TEST_ASSERT_TRUE(vfs::isUserVisiblePath(out));
    TEST_ASSERT_FALSE(vfs::isProtectedSystemPath(out));

    // Reject path traversal and non-rooted paths
    TEST_ASSERT_FALSE(vfs::normalizePath("/books/../etc/config.cfg", out, sizeof(out)));
    TEST_ASSERT_FALSE(vfs::normalizePath("books/a.txt", out, sizeof(out)));
    TEST_ASSERT_FALSE(vfs::normalizePath("/books\\a.txt", out, sizeof(out)));

    // Verify protected FHS boundaries
    TEST_ASSERT_TRUE(vfs::isProtectedSystemPath("/etc/config.cfg"));
    TEST_ASSERT_TRUE(vfs::isProtectedSystemPath("/usr/fonts/fusion12.rfnt"));
    TEST_ASSERT_TRUE(vfs::isProtectedSystemPath("/var/state/weather.bin"));
    TEST_ASSERT_FALSE(vfs::isUserVisiblePath("/etc/config.cfg"));
    TEST_ASSERT_FALSE(vfs::isUserVisiblePath("/usr/fonts/fusion12.rfnt"));
    TEST_ASSERT_FALSE(vfs::isUserVisiblePath("/var/cache/idx/1234.ridx"));

    // Verify deterministic hash paths for BookState & PageIndex
    char statePath[64] = {};
    char idxPath[64] = {};
    TEST_ASSERT_TRUE(vfs::bookStatePath("/mnt/sd/books/demo.txt", statePath, sizeof(statePath)));
    TEST_ASSERT_TRUE(vfs::pageIndexPath("/mnt/sd/books/demo.txt", idxPath, sizeof(idxPath)));
    TEST_ASSERT_TRUE(vfs::pathHasPrefix(statePath, vfs::kBookStateDir));
    TEST_ASSERT_TRUE(vfs::pathHasPrefix(idxPath, vfs::kPageIndexDir));
}

void test_mount_table_longest_prefix_and_readonly_sd() {
    MemoryVfsBackend flash;
    MemoryVfsBackend sd;
    vfs::MountTable vfs;

    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    TEST_ASSERT_TRUE(vfs.mount("/mnt/sd", &sd, true));  // SD strictly read-only during reading

    const uint8_t flashData[] = "hello flash";
    const uint8_t sdData[] = "hello sd";
    TEST_ASSERT_TRUE(vfs.writeAll("/books/a.txt", flashData, sizeof(flashData) - 1u));
    // Direct SD write through read-only mount fails
    TEST_ASSERT_FALSE(vfs.writeAll("/mnt/sd/books/b.txt", sdData, sizeof(sdData) - 1u));

    // Seed file directly on SD backend, then read through VFS
    TEST_ASSERT_TRUE(sd.writeAll("/books/b.txt", sdData, sizeof(sdData) - 1u));
    uint8_t buf[32] = {};
    TEST_ASSERT_EQUAL_UINT(8u, vfs.readAt("/mnt/sd/books/b.txt", 0u, buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_MEMORY(sdData, buf, 8u);

    // Cross-mount rename rejected even if SD becomes writable
    TEST_ASSERT_TRUE(vfs.setReadOnly("/mnt/sd", false));
    TEST_ASSERT_FALSE(vfs.rename("/books/a.txt", "/mnt/sd/books/a.txt"));

    sd.mounted = false;
    TEST_ASSERT_FALSE(vfs.writeAll("/mnt/sd/books/b.txt", sdData, sizeof(sdData)));
    TEST_ASSERT_FALSE(flash.stat("/mnt/sd/books/b.txt").exists);
    sd.mounted = true;
    TEST_ASSERT_EQUAL_UINT(8u, vfs.readAt("/mnt/sd/books/b.txt", 0u, buf, sizeof(buf)));

    // Cache directory clear deletes only cache files
    const uint8_t idx[] = {1, 2, 3, 4};
    TEST_ASSERT_TRUE(vfs.writeAll("/var/cache/idx/001.ridx", idx, sizeof(idx)));
    TEST_ASSERT_TRUE(vfs.writeAll("/var/cache/idx/002.ridx", idx, sizeof(idx)));
    TEST_ASSERT_EQUAL_UINT(2u, vfs.clearDirectoryFiles("/var/cache/idx"));
    TEST_ASSERT_FALSE(vfs.exists("/var/cache/idx/001.ridx"));
    TEST_ASSERT_TRUE(vfs.exists("/books/a.txt"));
}

void test_record_store_atomic_replace_and_backup_recovery() {
    MemoryVfsBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));

    vfs::VfsRecordStore store(vfs, "/var/state/test.bin");
    const uint8_t v1[] = {'V', '1', 'O', 'K'};
    const uint8_t v2[] = {'V', '2', 'O', 'K'};
    TEST_ASSERT_TRUE(store.replace(v1, sizeof(v1)));
    TEST_ASSERT_TRUE(store.replace(v2, sizeof(v2)));

    // Corrupt primary record -> loadWithBackup must transparently recover v1 from .bak
    const uint8_t corrupt[] = {'B', 'A', 'D', '!'};
    TEST_ASSERT_TRUE(vfs.writeAll("/var/state/test.bin", corrupt, sizeof(corrupt)));

    uint8_t out[16] = {};
    const bool ok = vfs::loadWithBackup(store, out, sizeof(out), [&](size_t got) {
        return got == 4u && out[0] == 'V' && out[2] == 'O' && out[3] == 'K';
    });
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_MEMORY(v1, out, 4u);

    // A torn publication must not rotate a corrupt primary over the only good copy.
    flash.failPublish = true;
    TEST_ASSERT_FALSE(store.replace(v2, sizeof(v2)));
    vfs::VfsRecordStore reboot(vfs, "/var/state/test.bin");
    auto valid = [&](size_t n) { return n == 4 && out[0] == 'V'; };
    TEST_ASSERT_TRUE(vfs::loadWithBackup(reboot, out, sizeof(out), valid));
    TEST_ASSERT_EQUAL_MEMORY(v1, out, 4u);
    flash.failPublish = false;
    TEST_ASSERT_TRUE(reboot.replace(v2, sizeof(v2)));
    flash.failPublish = true;
    TEST_ASSERT_FALSE(reboot.replace(v1, sizeof(v1)));
    TEST_ASSERT_TRUE(vfs::loadWithBackup(reboot, out, sizeof(out), valid));
    TEST_ASSERT_EQUAL_MEMORY(v2, out, 4u);
    TEST_ASSERT_TRUE(reboot.remove());
    TEST_ASSERT_FALSE(vfs::loadWithBackup(reboot, out, sizeof(out), valid));
}

void test_file_browser_hides_system_dirs_and_sorts() {
    MemoryVfsBackend flash;
    MemoryVfsBackend sd;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    TEST_ASSERT_TRUE(vfs.mount("/mnt/sd", &sd, true));

    const uint8_t body[] = "x";
    TEST_ASSERT_TRUE(vfs.writeAll("/etc/config.cfg", body, 1u));
    TEST_ASSERT_TRUE(vfs.writeAll("/usr/fonts/fusion12.rfnt", body, 1u));
    TEST_ASSERT_TRUE(vfs.writeAll("/books/zeta.txt", body, 1u));
    TEST_ASSERT_TRUE(vfs.writeAll("/books/alpha.txt", body, 1u));
    TEST_ASSERT_TRUE(vfs.writeAll("/books/readme.md", body, 1u));
    TEST_ASSERT_TRUE(vfs.writeAll("/books/.hidden.txt", body, 1u));
    TEST_ASSERT_TRUE(vfs.mkdir("/books/sci-fi"));

    vfs::FileBrowser browser(vfs);
    core::VfsDirEntry entries[8]{};

    // Root lists only /books, /fonts, /mnt/sd (never /etc, /usr, /var)
    const size_t rootN = browser.list("/", entries, 8);
    TEST_ASSERT_EQUAL_UINT(3u, rootN);
    TEST_ASSERT_EQUAL_STRING("books", entries[0].name);
    TEST_ASSERT_EQUAL_STRING("fonts", entries[1].name);
    TEST_ASSERT_EQUAL_STRING("mnt/sd", entries[2].name);

    // Direct access or mutation on protected system paths is blocked
    TEST_ASSERT_EQUAL_UINT(0u, browser.list("/etc", entries, 8));
    TEST_ASSERT_EQUAL_UINT(0u, browser.list("/usr/fonts", entries, 8));
    TEST_ASSERT_FALSE(browser.remove("/etc/config.cfg"));
    TEST_ASSERT_FALSE(browser.remove("/books"));  // Cannot delete root itself

    // Books directory: directories first, then sorted .txt files, dotfiles hidden
    const size_t bookN = browser.list("/books", entries, 8, ".txt");
    TEST_ASSERT_EQUAL_UINT(3u, bookN);
    TEST_ASSERT_TRUE(entries[0].isDir);
    TEST_ASSERT_EQUAL_STRING("sci-fi", entries[0].name);
    TEST_ASSERT_EQUAL_STRING("alpha.txt", entries[1].name);
    TEST_ASSERT_EQUAL_STRING("zeta.txt", entries[2].name);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_fhs_path_normalization_and_isolation);
    RUN_TEST(test_mount_table_longest_prefix_and_readonly_sd);
    RUN_TEST(test_record_store_atomic_replace_and_backup_recovery);
    RUN_TEST(test_file_browser_hides_system_dirs_and_sorts);
    return UNITY_END();
}

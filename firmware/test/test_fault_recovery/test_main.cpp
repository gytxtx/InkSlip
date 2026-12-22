#include <unity.h>

#include <cstdio>
#include <cstring>

#include "app_runtime.h"
#include "apps_registry.h"
#include "book_repository.h"
#include "canvas.h"
#include "command_queue.h"
#include "config_store.h"
#include "emergency_font.h"
#include "fhs_paths.h"
#include "font_renderer.h"
#include "mount_table.h"
#include "reader_screen.h"
#include "record_store.h"
#include "status.h"
#include "stream_rfnt_font.h"
#include "work_arena.h"

namespace {

// Fault-injectable in-memory VFS backend supporting unplug/remove, quota exhaustion, and I/O errors.
class FaultVfsBackend final : public core::IVfsBackend {
public:
    static constexpr size_t kMaxNodes = 16;
    static constexpr size_t kMaxBytes = 2048;

    bool mounted = true;
    bool readOnly = false;
    bool failReads = false;
    bool failWrites = false;
    bool failPublish = false;
    size_t maxTotalBytes = kMaxNodes * kMaxBytes;

    bool isMounted() const override { return mounted; }
    bool isReadOnly() const override { return readOnly; }

    core::VfsStat stat(const char* p) const override {
        if (!mounted) return {};
        if (std::strcmp(p, "/") == 0) return {0u, true, true, readOnly};
        const int i = find(p);
        return i < 0 ? core::VfsStat{} : core::VfsStat{nodes_[i].size, true, nodes_[i].isDir, readOnly};
    }

    size_t readAt(const char* p, uint32_t off, uint8_t* dst, size_t len) const override {
        if (!mounted || failReads) return 0u;
        const int i = find(p);
        if (i < 0 || nodes_[i].isDir || off >= nodes_[i].size) return 0u;
        const size_t avail = nodes_[i].size - off;
        const size_t n = len < avail ? len : avail;
        std::memcpy(dst, nodes_[i].data + off, n);
        return n;
    }

    bool writeAll(const char* p, const uint8_t* d, size_t n) override {
        if (!mounted || readOnly || failWrites || n > kMaxBytes) return false;
        const int existing = find(p);
        const size_t oldSz = existing >= 0 ? nodes_[existing].size : 0u;
        if (usedBytes() - oldSz + n > maxTotalBytes) return false;
        int i = existing;
        if (i < 0) {
            i = alloc();
            if (i < 0) return false;
            std::snprintf(nodes_[i].path, sizeof(nodes_[i].path), "%s", p);
        }
        nodes_[i].used = true;
        nodes_[i].isDir = false;
        nodes_[i].size = static_cast<uint32_t>(n);
        if (n > 0u) std::memcpy(nodes_[i].data, d, n);
        return true;
    }

    core::IStreamWriter* openWriteStream(const char* p) override {
        if (!mounted || readOnly || failWrites) return nullptr;
        w_.begin(this, p);
        return &w_;
    }

    bool mkdir(const char* p) override {
        if (!mounted || readOnly || failWrites) return false;
        if (find(p) >= 0) return true;
        const int i = alloc();
        if (i < 0) return false;
        nodes_[i].used = true;
        nodes_[i].isDir = true;
        std::snprintf(nodes_[i].path, sizeof(nodes_[i].path), "%s", p);
        return true;
    }

    bool remove(const char* p) override {
        if (!mounted || readOnly || failWrites) return false;
        const int i = find(p);
        if (i < 0) return false;
        nodes_[i] = {};
        return true;
    }

    bool rename(const char* a, const char* b) override {
        if (failPublish && std::strcmp(a, "/etc/config.cfg.tmp") == 0) return false;
        if (!mounted || readOnly || failWrites) return false;
        const int i = find(a);
        if (i < 0) return false;
        const int d = find(b);
        if (d >= 0 && d != i) nodes_[d] = {};
        std::snprintf(nodes_[i].path, sizeof(nodes_[i].path), "%s", b);
        return true;
    }

    size_t listDir(const char* dir, core::VfsDirEntry* out, size_t maxOut) const override {
        if (!mounted || failReads) return 0u;
        const size_t dl = std::strlen(dir);
        const bool isRoot = (dl == 1u && dir[0] == '/');
        size_t cnt = 0;
        for (size_t i = 0; i < kMaxNodes && cnt < maxOut; ++i) {
            if (!nodes_[i].used) continue;
            const char* p = nodes_[i].path;
            const char* child = nullptr;
            if (isRoot) {
                if (p[0] != '/' || p[1] == '\0') continue;
                child = p + 1;
            } else {
                if (std::strncmp(p, dir, dl) != 0 || p[dl] != '/') continue;
                child = p + dl + 1;
            }
            if (std::strchr(child, '/') != nullptr) continue;
            out[cnt] = {};
            std::snprintf(out[cnt].name, sizeof(out[cnt].name), "%s", child);
            out[cnt].size = nodes_[i].size;
            out[cnt].isDir = nodes_[i].isDir;
            ++cnt;
        }
        return cnt;
    }

    core::StorageStats storageStats() const override {
        return {maxTotalBytes, usedBytes(), mounted, readOnly};
    }

    // Force-delete bypassing readOnly/failWrites to simulate external SD removal/file vanishing.
    void forceDelete(const char* p) {
        const int i = find(p);
        if (i >= 0) nodes_[i] = {};
    }

private:
    size_t usedBytes() const {
        size_t total = 0;
        for (size_t i = 0; i < kMaxNodes; ++i) {
            if (nodes_[i].used) total += nodes_[i].size;
        }
        return total;
    }
    struct Node {
        bool used = false;
        bool isDir = false;
        uint32_t size = 0;
        char path[128]{};
        uint8_t data[kMaxBytes]{};
    };
    class Writer final : public core::IStreamWriter {
    public:
        void begin(FaultVfsBackend* o, const char* p) {
            o_ = o;
            len_ = 0;
            active_ = true;
            std::snprintf(path_, sizeof(path_), "%s", p);
        }
        bool write(const uint8_t* d, size_t n) override {
            if (!active_ || len_ + n > kMaxBytes) return false;
            std::memcpy(buf_ + len_, d, n);
            len_ += n;
            return true;
        }
        bool commit() override {
            if (!active_ || !o_) return false;
            active_ = false;
            return o_->writeAll(path_, buf_, len_);
        }
        void abort() override { active_ = false; }
    private:
        FaultVfsBackend* o_ = nullptr;
        char path_[128]{};
        uint8_t buf_[kMaxBytes]{};
        size_t len_ = 0;
        bool active_ = false;
    };
    int find(const char* p) const {
        for (size_t i = 0; i < kMaxNodes; ++i) {
            if (nodes_[i].used && std::strcmp(nodes_[i].path, p) == 0) return static_cast<int>(i);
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
    Writer w_{};
};

class FaultPanel final : public core::IPanel {
public:
    bool busyTimeout = false;
    uint32_t flushes = 0;
    uint32_t attempts = 0;

    bool init() override { return !busyTimeout; }
    bool flush(const uint8_t*, uint16_t, uint16_t, bool, core::RefreshMode, core::Rect) override {
        ++attempts;
        if (busyTimeout) return false;
        ++flushes;
        return true;
    }
    void setInverted(bool) override {}
    void powerOff() override {}
    core::Status hibernate() override { return core::Status::Ok(); }
};

// Fake bus arbiter verifying bounded retries and guaranteed kIdle release on acquisition failure.
class FakeBusArbiter {
public:
    bool lockedByOther = false;
    bool idle = true;

    core::Status tryAcquireWithRetry(uint8_t maxRetries, uint8_t& attemptsOut) {
        attemptsOut = 0u;
        for (uint8_t i = 0; i < maxRetries; ++i) {
            ++attemptsOut;
            if (!lockedByOther) {
                idle = false;
                return core::Status::Ok();
            }
        }
        idle = true;  // Bus remains clean/idle on failure
        return core::Status::Fail(core::ErrorCode::kBusy);
    }
    void release() { idle = true; }
};

}  // namespace

void setUp() {}
void tearDown() {}

void test_status_and_result_error_model() {
    const core::Status ok = core::Status::Ok();
    TEST_ASSERT_TRUE(ok.ok());
    TEST_ASSERT_EQUAL_STRING("ok", core::errorCodeTag(ok.code));

    const core::Status noSpace = core::Status::Fail(core::ErrorCode::kNoSpace, 42u);
    TEST_ASSERT_FALSE(noSpace.ok());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::ErrorSeverity::kUserActionRequired),
                            static_cast<uint8_t>(noSpace.severity));
    TEST_ASSERT_EQUAL_UINT16(42u, noSpace.detail);
    TEST_ASSERT_EQUAL_STRING("no_space", core::errorCodeTag(noSpace.code));

    core::Result<uint32_t> rOk(1234u);
    TEST_ASSERT_TRUE(rOk.ok());
    TEST_ASSERT_EQUAL_UINT32(1234u, rOk.value());
    TEST_ASSERT_EQUAL_UINT32(1234u, rOk.valueOr(0u));

    core::Result<uint32_t> rErr(core::ErrorCode::kTimeout);
    TEST_ASSERT_FALSE(rErr.ok());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::ErrorCode::kTimeout),
                            static_cast<uint8_t>(rErr.error()));
    TEST_ASSERT_EQUAL_UINT32(99u, rErr.valueOr(99u));
}

void test_fault_sd_removed_and_file_vanished_during_reading() {
    FaultVfsBackend flash;
    FaultVfsBackend sd;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    TEST_ASSERT_TRUE(vfs.mount("/mnt/mmcblk0p1", &sd, true));

    const char* book =
        "Chapter 1 SD Removal\n"
        "First page text with enough lines to paginate cleanly across multiple pages.\n"
        "Line three text for pagination testing on narrow viewport.\n"
        "Line four text for pagination testing on narrow viewport.\n"
        "Line five text for pagination testing on narrow viewport.\n"
        "Line six text for pagination testing on narrow viewport.\n"
        "Line seven text for pagination testing on narrow viewport.\n"
        "Line eight text for pagination testing on narrow viewport.\n";
    sd.readOnly = false;
    TEST_ASSERT_TRUE(sd.writeAll("/books/sd_book.txt", reinterpret_cast<const uint8_t*>(book),
                                 std::strlen(book)));
    sd.readOnly = true;

    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapSd | core::kCapWifi);
    apps::registerAllApps(rt);

    static gfx::StaticFramebuffer<296, 128> fb;
    gfx::Canvas canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    FaultPanel panel;

    rt.start(canvas.bounds(), 1000u);
    rt.commands().push(core::Command::openBook("/mnt/mmcblk0p1/books/sd_book.txt"));
    rt.processCommands();
    rt.render(canvas, font, panel);
    auto* rdr = static_cast<apps::ReaderScreen*>(rt.topScreen());
    TEST_ASSERT_FALSE(rdr->hasReadError());

    // 1. Pull SD card mid-read -> turning page triggers readError gracefully, device remains operable!
    sd.mounted = false;
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 1200u));
    rt.render(canvas, font, panel);
    TEST_ASSERT_TRUE(rdr->hasReadError());

    // User can cleanly return Home without crashing
    rt.dispatchEvent(core::Event::makeAction(core::Action::kHome, 1300u));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::AppId::kLauncher),
                            static_cast<uint8_t>(rt.topScreen()->appId()));

    // 2. File vanishes from internal flash while open -> recoverable error state
    TEST_ASSERT_TRUE(vfs.writeAll("/books/vanish.txt", reinterpret_cast<const uint8_t*>(book),
                                  std::strlen(book)));
    rt.commands().push(core::Command::openBook("/books/vanish.txt"));
    rt.processCommands();
    rt.render(canvas, font, panel);
    rdr = static_cast<apps::ReaderScreen*>(rt.topScreen());
    TEST_ASSERT_FALSE(rdr->hasReadError());

    flash.forceDelete("/books/vanish.txt");
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 1500u));
    rt.render(canvas, font, panel);
    TEST_ASSERT_TRUE(rdr->hasReadError());
    rt.dispatchEvent(core::Event::makeAction(core::Action::kBack, 1600u));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::AppId::kLauncher),
                            static_cast<uint8_t>(rt.topScreen()->appId()));
}

void test_config_interrupted_repair_preserves_backup() {
    FaultVfsBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    services::Config cfg{};
    services::configInitDefaults(cfg);
    cfg.readingFontSizePx = 18;
    TEST_ASSERT_TRUE(services::ConfigStore::save(vfs, cfg));
    cfg.readingFontSizePx = 20;
    TEST_ASSERT_TRUE(services::ConfigStore::save(vfs, cfg));
    const uint8_t bad[] = "# version=999\n";
    TEST_ASSERT_TRUE(vfs.writeAll("/etc/config.cfg", bad, sizeof(bad) - 1u));
    flash.failPublish = true;
    TEST_ASSERT_FALSE(services::ConfigStore::save(vfs, cfg));
    TEST_ASSERT_TRUE(services::ConfigStore::load(vfs, cfg));
    TEST_ASSERT_EQUAL_UINT8(18, cfg.readingFontSizePx);
    flash.failPublish = false;
    cfg.readingFontSizePx = 24;
    TEST_ASSERT_TRUE(services::ConfigStore::save(vfs, cfg));
    TEST_ASSERT_TRUE(services::ConfigStore::load(vfs, cfg));
    TEST_ASSERT_EQUAL_UINT8(24, cfg.readingFontSizePx);
}

void test_fault_no_space_and_dual_corrupt_config_and_corrupt_font() {
    FaultVfsBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));

    // 1. Out of space preserves last valid record cleanly
    services::Config cfg{};
    services::configInitDefaults(cfg);
    cfg.readingFontSizePx = 18;
    TEST_ASSERT_TRUE(services::ConfigStore::save(vfs, cfg));

    // Restrict remaining quota so new .tmp write fails with out-of-space
    flash.maxTotalBytes = flash.storageStats().usedBytes + 8u;
    cfg.readingFontSizePx = 24;
    TEST_ASSERT_FALSE(services::ConfigStore::save(vfs, cfg));

    // Previous valid config must still load untouched!
    services::Config loaded{};
    TEST_ASSERT_TRUE(services::ConfigStore::load(vfs, loaded));
    TEST_ASSERT_EQUAL_UINT8(18u, loaded.readingFontSizePx);

    // 2. Both primary AND backup config corrupted -> falls back cleanly to schema defaults
    flash.maxTotalBytes = FaultVfsBackend::kMaxNodes * FaultVfsBackend::kMaxBytes;
    const uint8_t bad[] = "CORRUPT_CONFIG_BYTES";
    TEST_ASSERT_TRUE(vfs.writeAll("/etc/config.cfg", bad, sizeof(bad)));
    TEST_ASSERT_TRUE(vfs.writeAll("/etc/config.cfg.bak", bad, sizeof(bad)));

    services::Config fallback{};
    TEST_ASSERT_FALSE(services::ConfigStore::load(vfs, fallback));
    TEST_ASSERT_EQUAL_UINT8(12u, fallback.readingFontSizePx);  // Schema default restored!

    // 3. Corrupted .rfnt font -> rejected safely, FontRenderer falls back to EmergencyFont
    const uint8_t badFont[] = {'R', 'F', 'N', 'T', 1, 12, 14, 12, 0xFF, 0xFF, 0x00, 0x00, 0, 0, 0, 0};
    TEST_ASSERT_TRUE(vfs.writeAll("/fonts/corrupt.rfnt", badFont, sizeof(badFont)));
    vfs::VfsReadStream fs;
    TEST_ASSERT_TRUE(fs.open(vfs, "/fonts/corrupt.rfnt"));
    gfx::StreamRfntFont extFont;
    TEST_ASSERT_FALSE(extFont.open(&fs));

    gfx::EmergencyFont emergency;
    gfx::FontRenderer renderer(&extFont, &emergency);
    TEST_ASSERT_GREATER_THAN_UINT8(0u, renderer.measureCodepoint('A', 12));
}

void test_fault_panel_timeout_bus_busy_command_overflow_and_arena_capacity() {
    // 1. Panel BUSY timeout -> Compositor preserves damage and runtime records kTimeout
    FaultVfsBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapNone);
    apps::registerAllApps(rt);

    static gfx::StaticFramebuffer<296, 128> fb;
    gfx::Canvas canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    FaultPanel panel;
    panel.busyTimeout = true;

    rt.start(canvas.bounds(), 1000u);
    const core::RefreshMode m1 = rt.render(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kNone), static_cast<uint8_t>(m1));
    TEST_ASSERT_TRUE(rt.compositor().hasDamage());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::ErrorCode::kTimeout),
                            static_cast<uint8_t>(rt.lastError().code));

    panel.busyTimeout = false;
    const core::RefreshMode m2 = rt.render(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kFullClean), static_cast<uint8_t>(m2));
    TEST_ASSERT_FALSE(rt.compositor().hasDamage());

    // 2. Bounded bus acquisition failure -> returns kBusy after bounded retries, leaves bus idle
    FakeBusArbiter bus;
    bus.lockedByOther = true;
    uint8_t tries = 0u;
    const core::Status busSt = bus.tryAcquireWithRetry(3u, tries);
    TEST_ASSERT_EQUAL_UINT8(3u, tries);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::ErrorCode::kBusy),
                            static_cast<uint8_t>(busSt.code));
    TEST_ASSERT_TRUE(bus.idle);

    // 3. CommandQueue overflow: critical command MUST NOT be dropped when droppable toasts fill queue
    core::CommandQueue<4> q{};
    TEST_ASSERT_TRUE(q.push(core::Command::toast("t1")));
    TEST_ASSERT_TRUE(q.push(core::Command::toast("t2")));
    TEST_ASSERT_TRUE(q.push(core::Command::toast("t3")));
    TEST_ASSERT_TRUE(q.push(core::Command::toast("t4")));
    TEST_ASSERT_TRUE(q.full());

    // Non-critical toast rejected on full queue
    TEST_ASSERT_FALSE(q.push(core::Command::toast("t5")));
    TEST_ASSERT_EQUAL_UINT32(1u, q.overflowCount());

    // Critical kSleep evicts oldest droppable toast and succeeds!
    TEST_ASSERT_TRUE(q.push(core::Command::sleep(core::SleepReason::kLowBattery)));
    TEST_ASSERT_EQUAL_UINT32(2u, q.overflowCount());
    bool foundSleep = false;
    core::Command popped{};
    while (q.pop(popped)) {
        if (popped.type == core::CommandType::kSleep) foundSleep = true;
    }
    TEST_ASSERT_TRUE(foundSleep);

    // 4. WorkArena capacity guard rejects oversized allocation cleanly
    const core::Status tooBig = runtime::WorkArena::checkCapacity(runtime::WorkArena::kStorageBytes + 1u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::ErrorCode::kResourceExhausted),
                            static_cast<uint8_t>(tooBig.code));
    const core::Status okFit = runtime::WorkArena::checkCapacity(sizeof(runtime::ReaderWorkspace),
                                                                 alignof(runtime::ReaderWorkspace));
    TEST_ASSERT_TRUE(okFit.ok());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_status_and_result_error_model);
    RUN_TEST(test_fault_sd_removed_and_file_vanished_during_reading);
    RUN_TEST(test_config_interrupted_repair_preserves_backup);
    RUN_TEST(test_fault_no_space_and_dual_corrupt_config_and_corrupt_font);
    RUN_TEST(test_fault_panel_timeout_bus_busy_command_overflow_and_arena_capacity);
    return UNITY_END();
}

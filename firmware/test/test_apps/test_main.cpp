#include <unity.h>

#include <cstdio>
#include <cstring>

#include "app_runtime.h"
#include "apps_registry.h"
#include "canvas.h"
#include "emergency_font.h"
#include "fhs_paths.h"
#include "font_renderer.h"
#include "memo_slip.h"
#include "record_store.h"

namespace {

class SimBackend final : public core::IVfsBackend {
public:
    static constexpr size_t kMaxNodes = 16;
    static constexpr size_t kMaxBytes = 2048;

    bool isMounted() const override { return true; }
    bool isReadOnly() const override { return false; }
    core::VfsStat stat(const char* p) const override {
        if (std::strcmp(p, "/") == 0) return {0u, true, true, false};
        const int i = find(p);
        return i < 0 ? core::VfsStat{} : core::VfsStat{nodes_[i].size, true, nodes_[i].isDir, false};
    }
    size_t readAt(const char* p, uint32_t off, uint8_t* dst, size_t len) const override {
        const int i = find(p);
        if (i < 0 || nodes_[i].isDir || off >= nodes_[i].size) return 0u;
        const size_t avail = nodes_[i].size - off;
        const size_t n = len < avail ? len : avail;
        std::memcpy(dst, nodes_[i].data + off, n);
        return n;
    }
    bool writeAll(const char* p, const uint8_t* d, size_t n) override {
        if (n > kMaxBytes) return false;
        int i = find(p);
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
        w_.begin(this, p);
        return &w_;
    }
    bool mkdir(const char* p) override {
        if (find(p) >= 0) return true;
        const int i = alloc();
        if (i < 0) return false;
        nodes_[i].used = true;
        nodes_[i].isDir = true;
        std::snprintf(nodes_[i].path, sizeof(nodes_[i].path), "%s", p);
        return true;
    }
    bool remove(const char* p) override {
        const int i = find(p);
        if (i < 0) return false;
        nodes_[i] = {};
        return true;
    }
    bool rename(const char* a, const char* b) override {
        const int i = find(a);
        if (i < 0) return false;
        const int d = find(b);
        if (d >= 0 && d != i) nodes_[d] = {};
        std::snprintf(nodes_[i].path, sizeof(nodes_[i].path), "%s", b);
        return true;
    }
    size_t listDir(const char* dir, core::VfsDirEntry* out, size_t maxOut) const override {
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
    core::StorageStats storageStats() const override { return {kMaxNodes * kMaxBytes, 0u, true, false}; }

private:
    struct Node {
        bool used = false;
        bool isDir = false;
        uint32_t size = 0;
        char path[128]{};
        uint8_t data[kMaxBytes]{};
    };
    class Writer final : public core::IStreamWriter {
    public:
        void begin(SimBackend* o, const char* p) {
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
        SimBackend* o_ = nullptr;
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

class NullPanel final : public core::IPanel {
public:
    bool init() override { return true; }
    bool flush(const uint8_t*, uint16_t, uint16_t, bool, core::RefreshMode, core::Rect) override {
        ++flushes;
        return true;
    }
    void setInverted(bool) override {}
    void powerOff() override {}
    void hibernate() override {}
    uint32_t flushes = 0;
};

}  // namespace

void setUp() {}
void tearDown() {}

void test_all_7_apps_navigation_and_standby_on_dual_viewports() {
    SimBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    const char* sampleBook =
        "Chapter 1 Beginning\n"
        "InkSlip v2 renders cleanly on both 296x128 and 400x300 viewports with zero heap.\n"
        "Each app module is registered in AppRegistry and driven exclusively by semantic Actions.\n";
    TEST_ASSERT_TRUE(vfs.writeAll("/books/hello.txt",
                                  reinterpret_cast<const uint8_t*>(sampleBook),
                                  std::strlen(sampleBook)));

    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapWifi | core::kCapRtc | core::kCapTempHumi);
    apps::registerAllApps(rt);
    TEST_ASSERT_EQUAL_UINT(7u, rt.registry().count());

    static gfx::StaticFramebuffer<400, 300> fb42;
    gfx::Canvas c42 = fb42.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    NullPanel panel;

    rt.start(c42.bounds(), 1000u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::AppId::kLauncher),
                            static_cast<uint8_t>(rt.topScreen()->appId()));
    rt.render(c42, font, panel);
    TEST_ASSERT_GREATER_THAN_UINT32(0u, panel.flushes);

    // Confirm on first tile (Files) -> open /books -> open hello.txt -> ReaderScreen
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 1100u));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::AppId::kFiles),
                            static_cast<uint8_t>(rt.topScreen()->appId()));
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 1200u));  // enter /books
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 1300u));  // open hello.txt
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::AppId::kReader),
                            static_cast<uint8_t>(rt.topScreen()->appId()));
    rt.render(c42, font, panel);

    // Home -> cycle through Clock, Weather, Transfer, Settings cleanly
    rt.dispatchEvent(core::Event::makeAction(core::Action::kHome, 1400u));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::AppId::kLauncher),
                            static_cast<uint8_t>(rt.topScreen()->appId()));

    const core::AppId visitIds[] = {
        core::AppId::kClock, core::AppId::kWeather, core::AppId::kTransfer, core::AppId::kSettings
    };
    for (core::AppId id : visitIds) {
        rt.commands().push(core::Command::pushApp(id));
        rt.processCommands();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(id), static_cast<uint8_t>(rt.topScreen()->appId()));
        rt.render(c42, font, panel);
        rt.dispatchEvent(core::Event::makeAction(core::Action::kBack, 1600u));
    }

    // StandbyScreen MemoSlip rendering on 296x128 viewport
    vfs::VfsRecordStore memoRec(vfs, vfs::kMemoSlipStatePath);
    services::MemoSlip slip{};
    std::snprintf(slip.title, sizeof(slip.title), "InkSlip");
    std::snprintf(slip.body, sizeof(slip.body), "Out for lunch");
    std::snprintf(slip.qrPayload, sizeof(slip.qrPayload), "https://inkslip.local");
    TEST_ASSERT_TRUE(services::MemoSlipStore::save(memoRec, slip));

    static gfx::StaticFramebuffer<296, 128> fb29;
    gfx::Canvas c29 = fb29.makeCanvas();
    rt.config().standbyMode = static_cast<uint8_t>(services::StandbyMode::kMemoSlip);
    apps::renderStandbyScreen(c29, font, rt.config(), rt.state(), vfs, core::SleepReason::kManual);
    int ink = 0;
    for (int y = 0; y < 128; ++y) {
        for (int x = 0; x < 296; ++x) {
            if (c29.getPixel(x, y)) ++ink;
        }
    }
    TEST_ASSERT_GREATER_THAN_INT(100, ink);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_all_7_apps_navigation_and_standby_on_dual_viewports);
    return UNITY_END();
}

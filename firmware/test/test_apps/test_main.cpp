#include <unity.h>

#include <cstdio>
#include <cstring>

#include "app_runtime.h"
#include "apps_registry.h"
#include "book_repository.h"
#include "canvas.h"
#include "config_store.h"
#include "display_time.h"
#include "emergency_font.h"
#include "fhs_paths.h"
#include "font_renderer.h"
#include "i18n_generated.h"
#include "icons.h"
#include "memo_slip.h"
#include "reader_screen.h"
#include "record_store.h"
#include "system_bar.h"
#include "widgets.h"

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
    uint64_t overrideTotalBytes = 0u;
    uint64_t overrideUsedBytes = 0u;
    core::StorageStats storageStats() const override {
        if (overrideTotalBytes > 0u) return {overrideTotalBytes, overrideUsedBytes, true, false};
        return {kMaxNodes * kMaxBytes, 0u, true, false};
    }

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

class FakeSdStorage final : public core::ISdStorage {
public:
    core::SdTableState state = core::SdTableState::kReady;
    core::PartitionInfo parts[4]{};
    uint8_t count = 0u;
    core::SdTableState tableState() const override { return state; }
    uint8_t partitionCount() const override { return count; }
    bool partitionAt(uint8_t index, core::PartitionInfo& out) const override {
        if (index >= count) return false;
        out = parts[index];
        return true;
    }
    bool anyMounted() const override {
        for (uint8_t i = 0; i < count; ++i) {
            if (parts[i].state == core::PartitionState::kMounted) return true;
        }
        return false;
    }
    void refresh() override {}
    void refreshStorageStats() override { ++refreshStorageStatsCalls; }
    uint32_t refreshStorageStatsCalls = 0u;
    void setReadOnly(bool ro) override {
        for (uint8_t i = 0; i < count; ++i) parts[i].readOnly = ro;
    }
};

class NullPanel final : public core::IPanel {
public:
    bool init() override { return true; }
    bool flush(const uint8_t*, uint16_t, uint16_t, bool, core::RefreshMode mode, core::Rect dirty) override {
        ++flushes;
        lastMode = mode;
        lastDirty = dirty;
        return true;
    }
    void setInverted(bool) override {}
    void powerOff() override {}
    core::Status hibernate() override { return core::Status::Ok(); }
    uint32_t flushes = 0;
    core::RefreshMode lastMode = core::RefreshMode::kNone;
    core::Rect lastDirty{};
};

size_t buildTestRfnt(uint8_t* out, size_t cap) {
    gfx::RfntHeader hdr{};
    std::memcpy(hdr.magic, "RFNT", 4);
    hdr.version = 1;
    hdr.pixelSize = 16;
    hdr.lineHeight = 18;
    hdr.ascent = 14;
    hdr.glyphCount = 2;
    const uint32_t baseOff = sizeof(gfx::RfntHeader) + 2u * sizeof(gfx::RfntGlyphEntry);
    const uint8_t bmpA[8] = {0x18, 0x24, 0x42, 0x7E, 0x42, 0x42, 0x42, 0x00};
    const uint8_t bmpHan[32] = {
        0xFF, 0xFF, 0x80, 0x01, 0x80, 0x01, 0x80, 0x01,
        0x80, 0x01, 0x80, 0x01, 0x80, 0x01, 0x80, 0x01,
        0x80, 0x01, 0x80, 0x01, 0x80, 0x01, 0x80, 0x01,
        0x80, 0x01, 0x80, 0x01, 0x80, 0x01, 0xFF, 0xFF,
    };
    gfx::RfntGlyphEntry entries[2]{};
    entries[0] = {0x41u, baseOff, 8, 8, 8, 2};
    entries[1] = {0x9FA0u, baseOff + 8u, 16, 16, 16, 0};
    const size_t total = baseOff + 8u + sizeof(bmpHan);
    if (total > cap) return 0u;
    std::memcpy(out, &hdr, sizeof(hdr));
    std::memcpy(out + sizeof(hdr), entries, sizeof(entries));
    std::memcpy(out + baseOff, bmpA, 8u);
    std::memcpy(out + baseOff + 8u, bmpHan, sizeof(bmpHan));
    return total;
}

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

    // Confirm on first tile (Files) -> Internal Storage -> /books -> open hello.txt -> ReaderScreen
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 1100u));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::AppId::kFiles),
                            static_cast<uint8_t>(rt.topScreen()->appId()));
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 1150u));  // enter Internal Storage
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 1200u));  // enter /books
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 1300u));  // open ActionSheet on hello.txt
    TEST_ASSERT_NOT_NULL(rt.compositor().activeOverlay());
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 1350u));  // confirm item 0 (Open)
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

void test_i18n_ui_switching_and_reader_experience_features() {
    SimBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));

    // Create a multi-page UTF-8 book (~1600 bytes -> many pages on 296x128).
    char book[1600]{};
    size_t pos = 0;
    for (int i = 1; i <= 32 && pos + 48 < sizeof(book); ++i) {
        pos += static_cast<size_t>(std::snprintf(
            book + pos, sizeof(book) - pos,
            "Line %02d: InkSlip reading test content for pagination.\n", i));
    }
    TEST_ASSERT_TRUE(vfs.writeAll("/books/long.txt",
                                  reinterpret_cast<const uint8_t*>(book), pos));

    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapWifi | core::kCapRtc | core::kCapTempHumi);
    apps::registerAllApps(rt);

    static gfx::StaticFramebuffer<296, 128> fb;
    gfx::Canvas canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    NullPanel panel;

    rt.start(canvas.bounds(), 1000u);

    // 1. Switch locale in SettingsScreen (default zh-CN -> en) via System group (group 4, item 0 = Language)
    rt.commands().push(core::Command::pushApp(core::AppId::kSettings));
    rt.processCommands();
    TEST_ASSERT_EQUAL_STRING("设置", rt.topScreen()->barTitle());
    rt.dispatchEvent(core::Event::makeAction(core::Action::kPrev, 1050u));     // wrap 0 -> 4 (System)
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 1080u));  // enter System group
    TEST_ASSERT_EQUAL_STRING("系统与硬件", rt.topScreen()->barTitle());
    // Item 0 in System group is Language -> Confirm opens OptionPicker -> Next selects English -> Confirm saves
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 1100u));
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 1200u));
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 1300u));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::LocaleId::kEn), rt.config().locale);
    TEST_ASSERT_EQUAL_STRING("System & Hardware", rt.topScreen()->barTitle());
    rt.dispatchEvent(core::Event::makeAction(core::Action::kBack, 1350u));     // back to Settings root
    TEST_ASSERT_EQUAL_STRING("Settings", rt.topScreen()->barTitle());

    // 2. Open long.txt in ReaderScreen
    rt.commands().push(core::Command::openBook("/books/long.txt"));
    rt.processCommands();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::AppId::kReader),
                            static_cast<uint8_t>(rt.topScreen()->appId()));
    auto* rdr = static_cast<apps::ReaderScreen*>(rt.topScreen());
    rt.render(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT32(0u, rdr->currentPage());

    // 3. ReadingRun timer + manual page turns
    rt.tick(61000u);  // +60s active reading
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 62000u));
    rt.render(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT32(1u, rdr->currentPage());
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(60u, rt.readingRun().activeSeconds());
    TEST_ASSERT_EQUAL_UINT32(1u, rt.readingRun().pagesTurned());
    TEST_ASSERT_EQUAL_UINT32(1u, rt.diagnosticsSnapshot().readingRunPages);

    // 4. Enable Auto Page Turn (15s) via Reader Menu -> Layout (idx 2) -> Auto Turn (idx 4, cycles Off->15s) -> Back
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 63000u));  // Menu
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 63100u));     // 1: Jump
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 63200u));     // 2: Layout
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 63400u));  // Open flat Layout view
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 63500u));     // 1: Layout Preset
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 63550u));     // 2: Orientation
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 63600u));     // 3: Status Bar
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 63650u));     // 4: Auto Turn
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 63700u));  // Cycle Off -> 15s
    rt.dispatchEvent(core::Event::makeAction(core::Action::kBack, 63800u));     // Return to body
    TEST_ASSERT_EQUAL_UINT16(15u, rt.autoTurn().intervalSeconds());
    services::Config restored{};
    TEST_ASSERT_TRUE(services::ConfigStore::load(vfs, restored));
    TEST_ASSERT_EQUAL_UINT8(15u, restored.autoTurnIntervalSeconds);

    // First tick enters auto-turn running state; tick +15s turns page automatically!
    rt.tick(64000u);
    TEST_ASSERT_TRUE(rt.autoTurn().isRunning());
    rt.tick(79000u);
    rt.render(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT32(2u, rdr->currentPage());
    TEST_ASSERT_EQUAL_UINT32(2u, rt.readingRun().pagesTurned());

    // Disable auto-turn so remaining tests are deterministic
    rt.autoTurn().setIntervalSeconds(0u, 80000u);

    // 5. Percentage Jump: Menu -> Jump (idx 1) -> Progress Slider (idx 0) -> Next (+5%) -> Confirm
    const uint32_t beforeJumpOff = rdr->currentOffset();
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 81000u));  // Menu
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 81100u));     // 1: Jump
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 81200u));  // Open Jump
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 81300u));  // 0: Progress Slider
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 81400u));     // +5%
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 81500u));     // +10%
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 81600u));     // +15%
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 81700u));     // +20%
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 81800u));  // Apply
    rt.render(canvas, font, panel);
    TEST_ASSERT_GREATER_THAN_UINT32(beforeJumpOff, rdr->currentOffset());

    // Catch up PageIndex to currentOffset so Page Jump can jump back to Page 1
    for (int t = 0; t < 20; ++t) {
        rt.tick(82000u + static_cast<uint32_t>(t) * 100u);
    }

    // 6. Page Number Jump: Menu -> Jump (idx 1) -> Jump to Page (idx 1) -> Prev back to P.1 -> Confirm
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 85000u));  // Menu
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 85100u));     // 1: Jump
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 85200u));  // Open Jump
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 85300u));     // 1: Page Number
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 85400u));  // Open Page Stepper
    for (int k = 0; k < 20; ++k) {
        rt.dispatchEvent(core::Event::makeAction(core::Action::kPrev, 85500u + static_cast<uint32_t>(k) * 10u));
    }
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 86000u));  // Jump to P.1
    rt.render(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT32(0u, rdr->currentPage());
    TEST_ASSERT_EQUAL_UINT32(0u, rdr->currentOffset());

    // 7. Manual Encoding Switch: Menu -> Layout (idx 2) -> Encoding (idx 5) -> cycle Auto->UTF-8->UTF-16LE -> Back
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 87000u));  // Menu
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 87100u));     // 1: Jump
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 87200u));     // 2: Layout
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 87400u));  // Open flat Layout view
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 87500u));     // 1: Layout Preset
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 87550u));     // 2: Orientation
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 87600u));     // 3: Status Bar
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 87650u));     // 4: Auto Turn
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 87700u));     // 5: Encoding
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 87800u));  // Auto -> UTF-8
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 87900u));  // UTF-8 -> UTF-16LE
    rt.dispatchEvent(core::Event::makeAction(core::Action::kBack, 88000u));     // Return to body
    rt.render(canvas, font, panel);

    // Verify BookState persisted the encoding preference
    reader::BookRepository repo(vfs);
    reader::TxtDocument checkDoc;
    reader::BookState checkState;
    TEST_ASSERT_TRUE(repo.openBook("/books/long.txt", checkDoc, checkState));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(reader::EncodingPreference::kUtf16LE),
                            static_cast<uint8_t>(checkState.preference()));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(reader::TextEncoding::kUtf16LE),
                            static_cast<uint8_t>(checkDoc.encoding()));
}

void test_settings_screen_exposes_all_configurable_options() {
    SimBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    TEST_ASSERT_TRUE(vfs.mkdir("/fonts"));
    const uint8_t dummyFont[16]{};
    TEST_ASSERT_TRUE(vfs.writeAll("/fonts/custom12.rfnt", dummyFont, sizeof(dummyFont)));
    TEST_ASSERT_TRUE(vfs.writeAll("/fonts/ui12.rfnt", dummyFont, sizeof(dummyFont)));

    int configChangedCalls = 0;
    runtime::RuntimeHooks hooks{};
    hooks.userData = &configChangedCalls;
    hooks.onConfigChanged = [](void* ud) { ++(*static_cast<int*>(ud)); };

    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapWifi | core::kCapRtc | core::kCapTempHumi, hooks);
    apps::registerAllApps(rt);

    static gfx::StaticFramebuffer<296, 128> fb;
    gfx::Canvas canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    NullPanel panel;

    rt.start(canvas.bounds(), 1000u);
    rt.commands().push(core::Command::pushApp(core::AppId::kSettings));
    rt.processCommands();
    rt.render(canvas, font, panel);

    uint32_t t = 1100u;
    auto act = [&](core::Action a) {
        t += 50u;
        rt.dispatchEvent(core::Event::makeAction(a, t));
        rt.render(canvas, font, panel);
    };

    // Group 0: Reading & Typography
    act(core::Action::kConfirm);  // Enter Reading group (item 0 = FontSize)
    act(core::Action::kNext);     // item 1 = Reading ExternalFont
    act(core::Action::kConfirm);  // Open OptionPicker (0=Default, 1=custom12.rfnt, 2=ui12.rfnt)
    act(core::Action::kNext);     // Select custom12.rfnt
    act(core::Action::kConfirm);  // Apply
    TEST_ASSERT_EQUAL_STRING("/fonts/custom12.rfnt", rt.config().readingFontPath);
    act(core::Action::kNext);     // item 2 = UI Font
    act(core::Action::kConfirm);  // Open OptionPicker (0=Default, 1=custom12, 2=ui12)
    act(core::Action::kNext);
    act(core::Action::kNext);     // Select ui12.rfnt
    act(core::Action::kConfirm);  // Apply
    TEST_ASSERT_EQUAL_STRING("/fonts/ui12.rfnt", rt.config().uiFontPath);
    act(core::Action::kNext);     // item 3 = Layout
    act(core::Action::kConfirm);  // Open OptionPicker
    act(core::Action::kNext);     // Compact
    act(core::Action::kConfirm);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::LayoutPreset::kCompact),
                            rt.config().readingLayout);
    act(core::Action::kNext);     // item 4 = Orientation
    act(core::Action::kConfirm);  // Open OptionPicker
    act(core::Action::kNext);     // Portrait
    act(core::Action::kConfirm);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::Orientation::kPortrait),
                            rt.config().readingOrientation);
    act(core::Action::kNext);     // item 5 = ReaderStatusBar
    act(core::Action::kConfirm);  // Toggle true -> false
    TEST_ASSERT_FALSE(rt.config().readerStatusBarEnabled);
    act(core::Action::kNext);     // item 6 = Kinsoku
    act(core::Action::kConfirm);  // Toggle kinsokuEnabled true -> false
    TEST_ASSERT_FALSE(rt.config().kinsokuEnabled);
    act(core::Action::kNext);     // item 7 = WordWrap
    act(core::Action::kConfirm);  // Toggle asciiWordWrapEnabled true -> false
    TEST_ASSERT_FALSE(rt.config().asciiWordWrapEnabled);
    act(core::Action::kNext);     // item 8 = AutoTurn
    act(core::Action::kConfirm);  // Open OptionPicker (0=Off, 15s, ...)
    act(core::Action::kNext);     // 15s
    act(core::Action::kConfirm);
    TEST_ASSERT_EQUAL_UINT8(15u, rt.config().autoTurnIntervalSeconds);
    act(core::Action::kBack);     // Back to root (selected = 0)

    // Group 1: Display & Status Bar
    act(core::Action::kNext);     // Select Display group (1)
    act(core::Action::kConfirm);  // Enter Display group (item 0 = FullCleanEvery)
    act(core::Action::kConfirm);  // Open StepperDialog (default 10, step 5)
    act(core::Action::kNext);     // 10 -> 15
    act(core::Action::kConfirm);  // Save
    TEST_ASSERT_EQUAL_UINT16(15u, rt.config().fullCleanIntervalPages);
    act(core::Action::kNext);     // item 1 = InvertDisplay
    act(core::Action::kConfirm);  // Toggle true
    TEST_ASSERT_TRUE(rt.config().invertDisplayEnabled);
    act(core::Action::kNext);     // item 2 = BatteryDisplay
    act(core::Action::kConfirm);
    act(core::Action::kPrev);     // Icon + % -> Voltage
    act(core::Action::kConfirm);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::BatteryDisplay::kVoltage),
                            rt.config().batteryDisplay);
    act(core::Action::kBack);     // Back to root (selected = 1)

    // Group 2: Time & Clock
    act(core::Action::kNext);     // Select Time group (2)
    act(core::Action::kConfirm);  // Enter Time group (item 0 = Region)
    act(core::Action::kConfirm);  // Open OptionPicker (Fixed, Shanghai, Berlin)
    act(core::Action::kNext);     // Shanghai
    act(core::Action::kConfirm);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::TimeRegion::kShanghai),
                            rt.config().timeRegion);
    act(core::Action::kNext);     // item 1 = TimeZone
    act(core::Action::kConfirm);  // Open StepperDialog (default 0, step 30, kUtcOffset)
    act(core::Action::kNext);     // 0 -> +30
    act(core::Action::kNext);     // +30 -> +60
    act(core::Action::kConfirm);  // Save UTC+01:00
    TEST_ASSERT_EQUAL_INT16(60, rt.config().utcOffsetMinutes);
    act(core::Action::kNext);     // item 2 = ClockFormat
    act(core::Action::kConfirm);  // Open OptionPicker (24h, 12h)
    act(core::Action::kNext);     // 12h
    act(core::Action::kConfirm);
    TEST_ASSERT_TRUE(rt.config().clock12HourEnabled);
    act(core::Action::kNext);     // item 3 = ClockMinimal
    act(core::Action::kConfirm);  // Toggle true
    TEST_ASSERT_TRUE(rt.config().clockMinimalEnabled);
    act(core::Action::kNext);     // item 4 = ClockClean
    act(core::Action::kConfirm);  // Stepper 10 -> 11
    act(core::Action::kNext);
    act(core::Action::kConfirm);
    TEST_ASSERT_EQUAL_UINT8(11u, rt.config().clockFullCleanMinutes);
    act(core::Action::kNext);     // item 5 = AutoSync
    act(core::Action::kConfirm);  // Toggle true
    TEST_ASSERT_TRUE(rt.config().autoTimeSyncEnabled);
    act(core::Action::kBack);     // Back to root (selected = 2)

    // Group 3: Power & Standby
    act(core::Action::kNext);     // Select Power group (3)
    act(core::Action::kConfirm);  // Enter Power group (item 0 = StandbyMode)
    act(core::Action::kConfirm);  // Open OptionPicker
    act(core::Action::kNext);     // Freeze current page
    act(core::Action::kConfirm);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::StandbyMode::kFreezePage),
                            rt.config().standbyMode);
    act(core::Action::kNext);     // item 1 = AutoSleep
    act(core::Action::kConfirm);  // Stepper 10 -> 15
    act(core::Action::kNext);
    act(core::Action::kConfirm);
    TEST_ASSERT_EQUAL_UINT16(15u, rt.config().autoSleepMinutes);
    act(core::Action::kNext);     // item 2 = LowPowerIdle
    act(core::Action::kConfirm);  // Toggle lowPowerIdleEnabled true -> false
    TEST_ASSERT_FALSE(rt.config().lowPowerIdleEnabled);
    act(core::Action::kBack);     // Back to root (selected = 3)

    // Group 4: System & Hardware
    act(core::Action::kNext);     // Select System group (4)
    act(core::Action::kConfirm);  // Enter System group (item 0 = Language)
    act(core::Action::kNext);     // item 1 = StartupScreen
    act(core::Action::kConfirm);  // Open OptionPicker
    act(core::Action::kNext);     // Reader
    act(core::Action::kConfirm);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::StartupScreen::kReader),
                            rt.config().startupScreen);
    act(core::Action::kNext);     // item 2 = FileManagerMode
    act(core::Action::kConfirm);  // Open OptionPicker (default Simple)
    act(core::Action::kPrev);     // Directory
    act(core::Action::kConfirm);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::FileManagerMode::kDirectory),
                            rt.config().fileManagerMode);
    act(core::Action::kNext);     // item 3 = ShowSystemFiles
    act(core::Action::kConfirm);  // Toggle false -> true
    TEST_ASSERT_TRUE(rt.config().showSystemFilesEnabled);
    act(core::Action::kNext);     // item 4 = QuickHold
    act(core::Action::kConfirm);  // Open OptionPicker (0=Sleep, 1=Transfer, 2=FullClean)
    act(core::Action::kNext);     // Transfer
    act(core::Action::kConfirm);  // Save
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::QuickHoldAction::kTransfer),
                            rt.config().quickHoldAction);
    act(core::Action::kNext);     // item 4 = RightKeyPin
    act(core::Action::kConfirm);  // Open OptionPicker (0=Auto, 1=GPIO3, 2=GPIO5)
    act(core::Action::kNext);     // GPIO3
    act(core::Action::kConfirm);  // Save
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::RightKeyPin::kGpio3),
                            rt.config().rightKeyPin);
    act(core::Action::kNext);     // item 5 = RtcChip
    act(core::Action::kConfirm);  // Open OptionPicker
    act(core::Action::kNext);     // RX8025T
    act(core::Action::kConfirm);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::RtcChip::kRx8025t),
                            rt.config().rtcChip);
    act(core::Action::kNext);     // item 6 = SdEnabled
    act(core::Action::kConfirm);  // Toggle true -> false
    TEST_ASSERT_FALSE(rt.config().sdEnabled);
    act(core::Action::kNext);     // item 7 = SdMaxFrequency
    act(core::Action::kConfirm);  // Open OptionPicker (4/1/0.4 MHz)
    act(core::Action::kNext);     // 1 MHz
    act(core::Action::kConfirm);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::SdMaxFrequency::k1MHz),
                            rt.config().sdMaxFrequency);
    act(core::Action::kNext);     // item 8 = BatteryCal
    act(core::Action::kConfirm);  // Open StepperDialog (default 0, step 10, kSigned)
    act(core::Action::kPrev);     // 0 -> -10
    act(core::Action::kConfirm);  // Save
    TEST_ASSERT_EQUAL_INT16(-10, rt.config().batteryCalibrationMv);
    act(core::Action::kBack);     // Back to root (selected = 4)

    TEST_ASSERT_GREATER_OR_EQUAL_INT(15, configChangedCalls);

    // Verify all changes persisted to /etc/config.cfg
    services::Config loaded{};
    services::configInitDefaults(loaded);
    TEST_ASSERT_TRUE(services::ConfigStore::load(vfs, loaded));
    TEST_ASSERT_EQUAL_STRING("/fonts/custom12.rfnt", loaded.readingFontPath);
    TEST_ASSERT_EQUAL_STRING("/fonts/ui12.rfnt", loaded.uiFontPath);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::LayoutPreset::kCompact), loaded.readingLayout);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::Orientation::kPortrait), loaded.readingOrientation);
    TEST_ASSERT_FALSE(loaded.readerStatusBarEnabled);
    TEST_ASSERT_FALSE(loaded.kinsokuEnabled);
    TEST_ASSERT_FALSE(loaded.asciiWordWrapEnabled);
    TEST_ASSERT_EQUAL_UINT8(15u, loaded.autoTurnIntervalSeconds);
    TEST_ASSERT_EQUAL_UINT16(15u, loaded.fullCleanIntervalPages);
    TEST_ASSERT_TRUE(loaded.invertDisplayEnabled);
    TEST_ASSERT_EQUAL_UINT8(rt.config().batteryDisplay, loaded.batteryDisplay);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::TimeRegion::kShanghai), loaded.timeRegion);
    TEST_ASSERT_EQUAL_INT16(60, loaded.utcOffsetMinutes);
    TEST_ASSERT_TRUE(loaded.clock12HourEnabled);
    TEST_ASSERT_TRUE(loaded.clockMinimalEnabled);
    TEST_ASSERT_EQUAL_UINT8(11u, loaded.clockFullCleanMinutes);
    TEST_ASSERT_TRUE(loaded.autoTimeSyncEnabled);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::StandbyMode::kFreezePage), loaded.standbyMode);
    TEST_ASSERT_EQUAL_UINT16(15u, loaded.autoSleepMinutes);
    TEST_ASSERT_FALSE(loaded.lowPowerIdleEnabled);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::StartupScreen::kReader), loaded.startupScreen);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::FileManagerMode::kDirectory),
                            loaded.fileManagerMode);
    TEST_ASSERT_TRUE(loaded.showSystemFilesEnabled);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::QuickHoldAction::kTransfer), loaded.quickHoldAction);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::RightKeyPin::kGpio3), loaded.rightKeyPin);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::RtcChip::kRx8025t), loaded.rtcChip);
    TEST_ASSERT_FALSE(loaded.sdEnabled);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::SdMaxFrequency::k1MHz), loaded.sdMaxFrequency);
    TEST_ASSERT_EQUAL_INT16(-10, loaded.batteryCalibrationMv);
}

template <uint16_t W, uint16_t H>
static void verify_reader_menu(bool portrait) {
    SimBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    const char* path = "/books/long-title-for-the-menu-summary-with-no-room-left.txt";
    const char* book = "Chapter 1 Long chapter heading in a narrow viewport\nSample text\n";
    TEST_ASSERT_TRUE(vfs.writeAll(path, reinterpret_cast<const uint8_t*>(book), std::strlen(book)));
    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapNone);
    apps::registerAllApps(rt);
    rt.config().readingOrientation = portrait ? 1 : 0;
    rt.config().readerStatusBarEnabled = !portrait;
    rt.config().standbyMode = static_cast<uint8_t>(services::StandbyMode::kFreezePage);
    rt.config().quickHoldAction = static_cast<uint8_t>(services::QuickHoldAction::kTransfer);
    static gfx::StaticFramebuffer<W, H> fb, snapshot;
    auto canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    NullPanel panel;
    uint32_t now = 1000;
    rt.start(canvas.bounds(), now);
    rt.commands().push(core::Command::openBook(path));
    rt.processCommands();
    auto act = [&](core::Action a) { rt.dispatchEvent(core::Event::makeAction(a, ++now)); };
    auto compare = [&]() {
        rt.render(canvas, font, panel);
        snapshot = fb;
        rt.compositor().invalidateFull(false);
        rt.render(canvas, font, panel);
        TEST_ASSERT_EQUAL_MEMORY(snapshot.bytes, fb.bytes, sizeof(fb.bytes));
    };
    compare();
    act(core::Action::kConfirm);
    TEST_ASSERT_NOT_NULL(rt.compositor().activeOverlay());
    compare();
    auto& state = rt.mutableState();
    state.timeValid = state.batteryValid = true;
    state.utcSeconds = 3600;
    state.batteryPct = 100;
    state.batteryVolts = 4.175f;
    for (unsigned i = 0; i < 4; ++i) {
        rt.config().batteryDisplay = i;
        rt.tick(++now);
        TEST_ASSERT_TRUE(rt.compositor().hasDamage());
        compare();
        rt.tick(++now);
        TEST_ASSERT_FALSE(rt.compositor().hasDamage());
    }
    rt.compositor().showToast("Test", now, 10);
    compare();
    now += 20;
    rt.tick(now);
    compare();
    act(core::Action::kBack);
    compare();
    const auto body = fb;
    act(core::Action::kConfirm);
    act(core::Action::kPrev);
    act(core::Action::kPrev);
    compare();
    act(core::Action::kConfirm);
    rt.tick(++now);
    TEST_ASSERT_FALSE(rt.sleepRequested());
    rt.render(canvas, font, panel);
    TEST_ASSERT_EQUAL_MEMORY(body.bytes, fb.bytes, sizeof(fb.bytes));
    rt.tick(++now);
    TEST_ASSERT_TRUE(rt.sleepRequested());
    TEST_ASSERT_TRUE(rt.requestedSleepReason() == core::SleepReason::kManual);
    TEST_ASSERT_FALSE(rt.arena().hasOwner());
}

void test_reader_menu_redraw_and_freeze() {
    verify_reader_menu<296, 128>(false);
    verify_reader_menu<296, 128>(true);
    verify_reader_menu<400, 300>(false);
    verify_reader_menu<400, 300>(true);
}

void test_sleep_from_settings_and_battery_values() {
    using compositor::BatteryIndicator;
    const auto voltage = static_cast<uint8_t>(services::BatteryDisplay::kVoltage);
    TEST_ASSERT_FALSE(BatteryIndicator::from(false, 90, 4, 0).valid);
    TEST_ASSERT_TRUE(BatteryIndicator::from(true, 0, 3, 0).valid);
    TEST_ASSERT_EQUAL_UINT16(100, BatteryIndicator::from(true, 255, 4, 0).value);
    TEST_ASSERT_EQUAL_UINT16(418, BatteryIndicator::from(true, 0, 4.179f, voltage).value);
    TEST_ASSERT_TRUE(BatteryIndicator::from(true, 90, 4.177f, voltage) ==
                     BatteryIndicator::from(true, 91, 4.181f, voltage));
    SimBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapNone);
    apps::registerAllApps(rt);
    rt.start({0, 0, 296, 128}, 1000u);
    rt.commands().push(core::Command::pushApp(core::AppId::kSettings));
    rt.processCommands();
    using A = core::Action;
    const A actions[] = {A::kNext, A::kNext, A::kNext, A::kConfirm, A::kPrev, A::kConfirm};
    for (auto a : actions) rt.dispatchEvent(core::Event::makeAction(a, 1010u));
    TEST_ASSERT_TRUE(rt.sleepRequested());
    TEST_ASSERT_TRUE(rt.requestedSleepReason() == core::SleepReason::kManual);
}

void test_clock_regions_manual_sync_and_refresh() {
    services::Config cfg{};
    services::configInitDefaults(cfg);
    using telemetry::DateTime;
    telemetry::Clock clock;
    const DateTime entered{2024, 2, 29, 10, 20, 0};
    const uint32_t syncMs = UINT32_MAX - 500u;
    clock.sync(entered, true, syncMs);
    clock.advance(syncMs - 4u);
    TEST_ASSERT_EQUAL_UINT32(entered.seconds(), clock.now().seconds());
    clock.advance(syncMs + 999u);
    TEST_ASSERT_EQUAL_UINT32(entered.seconds(), clock.now().seconds());
    clock.advance(syncMs + 1000u);
    TEST_ASSERT_EQUAL_UINT32(entered.seconds() + 1u, clock.now().seconds());
    auto checkTime = [&](DateTime utc, const char* expected) {
        char label[9]{};
        services::formatTime(cfg, utc.seconds(), label);
        TEST_ASSERT_EQUAL_STRING(expected, label);
    };
    cfg.utcOffsetMinutes = -30;
    checkTime({2020, 1, 1, 0, 0}, "23:30");
    cfg.clock12HourEnabled = true;
    cfg.timeRegion = static_cast<uint8_t>(services::TimeRegion::kShanghai);
    checkTime({2026, 1, 1, 16, 5}, "12:05 AM");
    checkTime({2026, 1, 1, 4, 5}, "12:05 PM");
    cfg.clock12HourEnabled = false;
    cfg.timeRegion = static_cast<uint8_t>(services::TimeRegion::kBerlin);
    checkTime({2026, 3, 29, 0, 59}, "01:59");
    checkTime({2026, 3, 29, 1, 0}, "03:00");
    checkTime({2026, 10, 25, 0, 59}, "02:59");
    checkTime({2026, 10, 25, 1, 0}, "02:00");

    SimBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    struct Probe { unsigned calls = 0; uint32_t utc = 0; bool ready = true; } probe;
    runtime::RuntimeHooks hooks{};
    hooks.userData = &probe;
    hooks.onSyncUtcSeconds = [](void* ptr, uint32_t seconds) {
        auto& p = *static_cast<Probe*>(ptr);
        ++p.calls;
        p.utc = seconds;
        return p.ready;
    };
    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapRtc, hooks);
    apps::registerAllApps(rt);
    auto& state = rt.mutableState();
    state.timeValid = true;
    state.utcSeconds = DateTime{2024, 1, 31, 10, 20, 50}.seconds();
    rt.config().utcOffsetMinutes = 480;
    static gfx::StaticFramebuffer<296,128> fb;
    auto canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    NullPanel panel;
    rt.start(canvas.bounds(), 1000);
    rt.commands().push(core::Command::pushApp(core::AppId::kSettings));
    rt.processCommands();
    using A = core::Action;
    uint32_t t = 1000;
    auto act = [&](A a) { rt.dispatchEvent(core::Event::makeAction(a, ++t)); };
    act(A::kNext); act(A::kNext); act(A::kConfirm); // Time
    act(A::kPrev); act(A::kConfirm); act(A::kBack);
    TEST_ASSERT_EQUAL_UINT(0, probe.calls);
    act(A::kConfirm); act(A::kConfirm); act(A::kNext); // February
    for (int i = 0; i < 4; ++i) act(A::kConfirm);
    TEST_ASSERT_EQUAL_UINT(1, probe.calls);
    const auto expected = DateTime{2024, 2, 29, 10, 20, 0}.seconds();
    TEST_ASSERT_EQUAL_UINT32(expected, probe.utc);
    TEST_ASSERT_EQUAL_UINT32(expected, state.utcSeconds);
    probe.ready = false;
    for (int i = 0; i < 6; ++i) act(A::kConfirm);
    TEST_ASSERT_EQUAL_UINT(2, probe.calls);
    TEST_ASSERT_TRUE(rt.lastError().code == core::ErrorCode::kIoError);
    rt.compositor().dismissToast();
    rt.config().clockFullCleanMinutes = 2;
    rt.config().clock12HourEnabled = true;
    rt.config().clockMinimalEnabled = true;
    rt.commands().push(core::Command::pushApp(core::AppId::kClock));
    rt.processCommands();
    rt.render(canvas, font, panel);
    state.utcSeconds += 60;
    rt.tick(++t);
    TEST_ASSERT_TRUE(rt.render(canvas, font, panel) == core::RefreshMode::kPartialRect);
    state.utcSeconds += 60;
    rt.tick(++t);
    TEST_ASSERT_TRUE(rt.render(canvas, font, panel) == core::RefreshMode::kFullClean);
    act(A::kBack);
    TEST_ASSERT_EQUAL_UINT16(rt.config().fullCleanIntervalPages, rt.compositor().scheduler().fullCleanInterval());
}

void test_weather_r1_layout_and_partial_redraw_consistency() {
    SimBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    auto runProfile = [&](uint16_t w, uint16_t h, uint16_t caps) {
        runtime::AppRuntime rt;
        rt.init(&vfs, caps);
        apps::registerAllApps(rt);
        services::configInitDefaults(rt.config());
        rt.config().locale = 0;  // zh-CN
        auto& st = rt.mutableState();
        st.timeValid = true;
        st.utcSeconds = 1700000000u;  // ~22:13 UTC+8
        st.boardCaps = caps;

        static gfx::StaticFramebuffer<400, 300> fbInc;
        static gfx::StaticFramebuffer<400, 300> fbFull;
        // Clear backing storage
        auto cInc = fbInc.makeCanvas();
        auto cFull = fbFull.makeCanvas();
        for (size_t i = 0; i < cInc.bufferBytes(); ++i) cInc.data()[i] = 0xFF;
        for (size_t i = 0; i < cFull.bufferBytes(); ++i) cFull.data()[i] = 0xFF;
        core::Rect vp{0, 0, static_cast<int16_t>(w), static_cast<int16_t>(h)};
        gfx::EmergencyFont emergency;
        gfx::FontRenderer font(&emergency);
        NullPanel pInc, pFull;

        // Case A: full sensor + wind + pop
        st.weather = services::WeatherSnapshot::empty();
        st.weather.tempTenths = 225;
        st.weather.minTenths = 160;
        st.weather.maxTenths = 240;
        st.weather.humidityPct = 58;
        st.weather.windScale = 12;
        st.weather.condCode = static_cast<uint8_t>(services::WeatherCondCode::kCloudy);
        st.weather.forecastCount = 3;
        std::snprintf(st.weather.city, sizeof(st.weather.city), "上海");
        st.weather.updatedUtcSec = st.utcSeconds - 600u;
        for (uint8_t i = 0; i < 3; ++i) {
            st.weather.dayCondCodes[i] = i == 0 ? 2 : (i == 1 ? 4 : 6);
            st.weather.dayLabelSlots[i] = i + 1;
            st.weather.days[i].lowC = static_cast<int8_t>(16 + i);
            st.weather.days[i].highC = static_cast<int8_t>(23 + i);
            st.weather.dayPopPct[i] = i == 0 ? 20u : 0xFFu;
        }
        st.indoorValid = true;
        st.indoorTempC = 23.4f;
        st.indoorHumiPct = 48.0f;
        st.indoorRange.observe(st.utcSeconds, 23.4f, 48.0f);

        rt.start(vp, 1000u);
        rt.commands().push(core::Command::pushApp(core::AppId::kWeather));
        rt.processCommands();
        char barTitleBuf[32]{};
        rt.topScreen()->formatBarTitle(barTitleBuf, sizeof(barTitleBuf));
        TEST_ASSERT_EQUAL_STRING("天气 - 上海", barTitleBuf);
        rt.render(cInc, font, pInc);
        rt.render(cFull, font, pFull);

        // Step to indoor-only update (partial bottom band when sensor present, or no damage otherwise).
        st.indoorTempC = 24.1f;
        ++st.indoorSampleGen;
        rt.tick(1100u);
        rt.render(cInc, font, pInc);

        // Step to syncing state -> invalidates full content (incl. inverted tag)
        st.weatherSync.state = services::WeatherSyncState::kSyncing;
        rt.tick(1200u);
        rt.render(cInc, font, pInc);

        // Step to stale weather -> inverted stale tag
        st.weatherSync.state = services::WeatherSyncState::kOk;
        st.weather.updatedUtcSec = st.utcSeconds - 7u * 3600u;
        rt.tick(1300u);
        rt.render(cInc, font, pInc);

        // Full redraw from a fresh AppRuntime at identical final state must match byte-for-byte.
        runtime::AppRuntime rtFull;
        rtFull.init(&vfs, caps);
        apps::registerAllApps(rtFull);
        services::configInitDefaults(rtFull.config());
        rtFull.config().locale = rt.config().locale;
        rtFull.mutableState() = rt.state();
        rtFull.start(vp, 1000u);
        rtFull.commands().push(core::Command::pushApp(core::AppId::kWeather));
        rtFull.processCommands();
        for (size_t i = 0; i < cFull.bufferBytes(); ++i) cFull.data()[i] = 0xFF;
        for (size_t i = 0; i < cInc.bufferBytes(); ++i) {
            // cInc buffer was sized for 400x300 stride when w==296? StaticFramebuffer<400,300> stride is 50.
        }
        rtFull.render(cFull, font, pFull);
        // Compare active width rows (StaticFramebuffer<400,300> has a fixed 50 B stride).
        for (int y = 0; y < h; ++y) {
            const size_t rowOff = static_cast<size_t>(y) * ((400u + 7u) / 8u);
            TEST_ASSERT_EQUAL_MEMORY(cInc.data() + rowOff, cFull.data() + rowOff, (w + 7u) / 8u);
        }

        // Confirm still replaces WeatherScreen with ClockScreen.
        rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 1400u));
        rt.processCommands();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::AppId::kClock),
                                static_cast<uint8_t>(rt.topScreen()->appId()));
    };

    runProfile(296, 128, core::kCapTempHumi);
    runProfile(296, 128, core::kCapNone);
    runProfile(400, 300, core::kCapTempHumi);
    runProfile(400, 300, core::kCapNone);
}

void test_jump_chapters_and_cancel_incremental_pagination() {
    SimBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    char text[2000];
    std::memset(text, 'x', sizeof(text));
    const char* headings = "Chapter 1 One\nFirst\nChapter 2 Two\n";
    std::memcpy(text, headings, std::strlen(headings));
    for (size_t i = 50; i < sizeof(text); i += 10) text[i] = '\n';
    TEST_ASSERT_TRUE(vfs.writeAll("/books/chapters.txt", reinterpret_cast<uint8_t*>(text), sizeof(text)));
    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapNone);
    apps::registerAllApps(rt);
    static gfx::StaticFramebuffer<296,128> fb;
    auto canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    NullPanel panel;
    rt.start(canvas.bounds(), 1000);
    rt.commands().push(core::Command::openBook("/books/chapters.txt"));
    rt.processCommands();
    uint32_t t = 1000;
    auto render = [&]() { rt.render(canvas, font, panel); };
    using A = core::Action;
    auto act = [&](A a) { rt.dispatchEvent(core::Event::makeAction(a, ++t)); render(); };
    auto jump = [&]() { act(A::kConfirm); act(A::kNext); act(A::kConfirm); };
    auto page = [&]() { jump(); act(A::kNext); act(A::kConfirm); };
    auto* rdr = static_cast<apps::ReaderScreen*>(rt.topScreen());
    auto& index = rt.arena().reader()->pageIndex;
    rt.tick(++t);
    render();
    TEST_ASSERT_EQUAL_UINT16(2, rt.arena().reader()->chapters.count());
    jump(); act(A::kPrev); act(A::kConfirm);
    TEST_ASSERT_EQUAL_UINT32(std::strstr(headings, "Chapter 2") - headings, rdr->currentOffset());
    jump(); act(A::kPrev); act(A::kConfirm); // Last chapter, no wrap
    TEST_ASSERT_EQUAL_UINT32(std::strstr(headings, "Chapter 2") - headings, rdr->currentOffset());
    jump(); act(A::kPrev); act(A::kPrev); act(A::kConfirm);
    TEST_ASSERT_EQUAL_UINT32(0, rdr->currentOffset());
    page(); act(A::kQuickHold); act(A::kNext); act(A::kConfirm);
    TEST_ASSERT_FALSE(rt.sleepRequested());
    rt.tick(++t);
    TEST_ASSERT_EQUAL_UINT32(2, index.indexedPages());
    act(A::kBack);
    rt.tick(++t);
    TEST_ASSERT_EQUAL_UINT32(2, index.indexedPages());
    TEST_ASSERT_EQUAL_UINT32(0, rdr->currentOffset());
    page(); act(A::kNext); act(A::kNext); act(A::kNext); act(A::kConfirm);
    for (int i = 0; i < 2; ++i) {
        const auto before = index.indexedPages();
        rt.tick(++t);
        TEST_ASSERT_EQUAL_UINT32(before + 1, index.indexedPages());
        render();
    }
    TEST_ASSERT_EQUAL_UINT32(3, rdr->currentPage());
    const auto saved = rdr->currentOffset();
    page(); act(A::kQuickHold); act(A::kQuickHold); act(A::kNext); act(A::kConfirm);
    for (int i = 0; i < 100 && !index.isComplete(); ++i) rt.tick(++t);
    TEST_ASSERT_TRUE(index.isComplete());
    TEST_ASSERT_EQUAL_UINT32(saved, rdr->currentOffset());
    TEST_ASSERT_EQUAL_UINT32(3, rdr->currentPage());
}

void test_jump_rebuilds_old_window_and_preserves_position_on_read_failure() {
    SimBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    static char book[2048];
    size_t len = 0;
    for (int i = 1; i <= 66; ++i) {
        len += std::snprintf(book + len, sizeof(book) - len, "Chapter %d\n", i);
    }
    while (len + 2 <= sizeof(book)) {
        book[len++] = 'a';
        book[len++] = '\n';
    }
    constexpr auto path = "/books/large.txt";
    TEST_ASSERT_TRUE(vfs.writeAll(path, reinterpret_cast<const uint8_t*>(book), len));
    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapNone);
    apps::registerAllApps(rt);
    rt.config().readingFontSizePx = 24;
    static gfx::StaticFramebuffer<296,128> fb;
    auto canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    NullPanel panel;
    uint32_t t = 1000;
    rt.start(canvas.bounds(), t);
    rt.commands().push(core::Command::openBook(path));
    rt.processCommands();
    auto* rdr = static_cast<apps::ReaderScreen*>(rt.topScreen());
    auto& ws = *rt.arena().reader();
    using A = core::Action;
    auto act = [&](A a) { rt.dispatchEvent(core::Event::makeAction(a, ++t)); rt.render(canvas, font, panel); };
    auto jump = [&](A direction) {
        act(A::kConfirm); act(A::kNext); act(A::kConfirm);
        act(A::kNext); act(A::kConfirm);
        act(A::kQuickHold);
        for (int i = 0; i < 3; ++i) act(direction);
        act(A::kQuickHold); act(direction); act(A::kConfirm);
    };
    rt.render(canvas, font, panel);
    jump(A::kNext);
    for (int i = 0; i < 130; ++i) rt.tick(++t);
    rt.render(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT16(64, ws.chapters.count());
    TEST_ASSERT_TRUE(ws.chapters.cursor() < ws.doc.size());
    TEST_ASSERT_EQUAL_UINT32(130, rdr->currentPage());
    TEST_ASSERT_TRUE(ws.pageIndex.beforeWindow(0));
    jump(A::kPrev);
    rt.tick(++t);
    rt.render(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT32(0, rdr->currentPage());
    TEST_ASSERT_EQUAL_UINT32(0, rdr->currentOffset());
    jump(A::kNext);
    TEST_ASSERT_TRUE(vfs.remove(path));
    rt.tick(++t);
    TEST_ASSERT_EQUAL_UINT32(0, rdr->currentOffset());
    TEST_ASSERT_TRUE(vfs.writeAll(path, reinterpret_cast<const uint8_t*>(book), len));
    rt.tick(++t);
    TEST_ASSERT_EQUAL_UINT32(1, ws.pageIndex.indexedPages());
    act(A::kNext);
    TEST_ASSERT_TRUE(rdr->currentOffset() > 0);
}

void test_ui_font_and_reading_font_are_independent_with_fallbacks() {
    SimBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    TEST_ASSERT_TRUE(vfs.mkdir("/fonts"));
    uint8_t rfnt[256]{};
    const size_t rfntLen = buildTestRfnt(rfnt, sizeof(rfnt));
    TEST_ASSERT_GREATER_THAN_UINT(0u, rfntLen);
    TEST_ASSERT_TRUE(vfs.writeAll("/fonts/ui.rfnt", rfnt, rfntLen));
    TEST_ASSERT_TRUE(vfs.writeAll("/fonts/read.rfnt", rfnt, rfntLen));
    const char* book = "Chapter 1\nA quick sample page for font independence.\n";
    TEST_ASSERT_TRUE(vfs.writeAll("/books/hello.txt",
                                  reinterpret_cast<const uint8_t*>(book), std::strlen(book)));

    services::Config cfg{};
    services::configInitDefaults(cfg);
    std::snprintf(cfg.readingFontPath, sizeof(cfg.readingFontPath), "/fonts/read.rfnt");
    std::snprintf(cfg.uiFontPath, sizeof(cfg.uiFontPath), "/fonts/ui.rfnt");
    TEST_ASSERT_TRUE(services::ConfigStore::save(vfs, cfg));

    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapNone);
    apps::registerAllApps(rt);
    TEST_ASSERT_NOT_NULL(rt.uiFontSource());
    TEST_ASSERT_EQUAL_UINT8(16u, rt.uiFontSource()->pixelSize());

    static gfx::StaticFramebuffer<296, 128> fb;
    gfx::Canvas canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(rt.uiFontSource() ? rt.uiFontSource() : &emergency, &emergency);
    NullPanel panel;
    rt.start(canvas.bounds(), 1000u);
    rt.render(canvas, font, panel);

    rt.commands().push(core::Command::openBook("/books/hello.txt"));
    rt.processCommands();
    auto* ws = rt.arena().reader();
    TEST_ASSERT_NOT_NULL(ws);
    TEST_ASSERT_TRUE(ws->externalFont.isOpen());
    TEST_ASSERT_EQUAL_UINT32(core::fnv1a32("/fonts/read.rfnt"), ws->fontId);
    TEST_ASSERT_NOT_EQUAL(core::fnv1a32("/fonts/ui.rfnt"), ws->fontId);

    // Corrupt UI font falls back to Emergency Font without disturbing the open Reading font.
    const uint8_t badFont[] = {'R', 'F', 'N', 'T', 1, 12, 14, 12, 0xFF, 0xFF, 0x00, 0x00, 0, 0, 0, 0};
    TEST_ASSERT_TRUE(vfs.writeAll("/fonts/bad.rfnt", badFont, sizeof(badFont)));
    std::snprintf(rt.config().uiFontPath, sizeof(rt.config().uiFontPath),
                  "/fonts/bad.rfnt");
    rt.commands().push(core::Command::simple(core::CommandType::kSaveConfig));
    rt.processCommands();
    TEST_ASSERT_NULL(rt.uiFontSource());
    TEST_ASSERT_NOT_NULL(rt.arena().reader());
    TEST_ASSERT_TRUE(rt.arena().reader()->externalFont.isOpen());
    TEST_ASSERT_EQUAL_UINT32(core::fnv1a32("/fonts/read.rfnt"), rt.arena().reader()->fontId);

    gfx::FontRenderer fallbackFont(rt.uiFontSource() ? rt.uiFontSource() : &emergency, &emergency);
    rt.tick(1100u);
    rt.render(canvas, fallbackFont, panel);

    rt.config().uiFontPath[0] = '\0';
    rt.commands().push(core::Command::simple(core::CommandType::kSaveConfig));
    rt.processCommands();
    TEST_ASSERT_NULL(rt.uiFontSource());

    std::snprintf(rt.config().uiFontPath, sizeof(rt.config().uiFontPath),
                  "/fonts/ui.rfnt");
    rt.commands().push(core::Command::simple(core::CommandType::kSaveConfig));
    rt.processCommands();
    TEST_ASSERT_NOT_NULL(rt.uiFontSource());
    TEST_ASSERT_NOT_NULL(rt.arena().reader());
    TEST_ASSERT_TRUE(rt.arena().reader()->externalFont.isOpen());
    TEST_ASSERT_EQUAL_UINT32(core::fnv1a32("/fonts/read.rfnt"), rt.arena().reader()->fontId);

    // Removing the UI font file mid-session: glyph misses fall back to Emergency Font for menus,
    // and the next reload clears the stale source cleanly.
    const gfx::IFontSource* staleUiFont = rt.uiFontSource();
    TEST_ASSERT_TRUE(vfs.remove("/fonts/ui.rfnt"));
    gfx::FontRenderer menuFont(staleUiFont, &emergency);
    menuFont.setTargetPixelSize(12);
    TEST_ASSERT_GREATER_THAN_UINT16(0u, menuFont.measureText("Settings"));
    rt.render(canvas, menuFont, panel);
    rt.config().uiFontPath[0] = '\0';
    TEST_ASSERT_FALSE(rt.reloadUiFont(true));
    TEST_ASSERT_NULL(rt.uiFontSource());
}

void test_ui_font_default_uses_system_external_and_falls_back() {
    SimBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    TEST_ASSERT_TRUE(vfs.mkdir("/usr/fonts"));
    TEST_ASSERT_TRUE(vfs.mkdir("/fonts"));
    uint8_t rfnt[256]{};
    const size_t rfntLen = buildTestRfnt(rfnt, sizeof(rfnt));
    TEST_ASSERT_GREATER_THAN_UINT(0u, rfntLen);
    TEST_ASSERT_TRUE(vfs.writeAll(vfs::kSystemDefaultFont, rfnt, rfntLen));

    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapNone);
    TEST_ASSERT_EQUAL_STRING("", rt.config().uiFontPath);
    TEST_ASSERT_NOT_NULL(rt.uiFontSource());
    TEST_ASSERT_EQUAL_UINT8(16u, rt.uiFontSource()->pixelSize());

    // An explicit UI font path overrides the system default.
    TEST_ASSERT_TRUE(vfs.writeAll("/fonts/ui.rfnt", rfnt, rfntLen));
    std::snprintf(rt.config().uiFontPath, sizeof(rt.config().uiFontPath), "/fonts/ui.rfnt");
    rt.commands().push(core::Command::simple(core::CommandType::kSaveConfig));
    rt.processCommands();
    TEST_ASSERT_TRUE(vfs.remove(vfs::kSystemDefaultFont));
    TEST_ASSERT_NOT_NULL(rt.uiFontSource());

    // Empty path returns to the missing system default and falls back to Emergency Font.
    rt.config().uiFontPath[0] = '\0';
    rt.commands().push(core::Command::simple(core::CommandType::kSaveConfig));
    rt.processCommands();
    TEST_ASSERT_NULL(rt.uiFontSource());

    // Reinstalling the system font is picked up; a forced reload clears stale open state.
    TEST_ASSERT_TRUE(vfs.writeAll(vfs::kSystemDefaultFont, rfnt, rfntLen));
    rt.commands().push(core::Command::simple(core::CommandType::kSaveConfig));
    rt.processCommands();
    TEST_ASSERT_NOT_NULL(rt.uiFontSource());
    const uint8_t badFont[] = {'R', 'F', 'N', 'T', 1, 12, 14, 12, 0xFF, 0xFF, 0x00, 0x00, 0, 0, 0, 0};
    TEST_ASSERT_TRUE(vfs.writeAll(vfs::kSystemDefaultFont, badFont, sizeof(badFont)));
    TEST_ASSERT_FALSE(rt.reloadUiFont(true, true));
    TEST_ASSERT_NULL(rt.uiFontSource());
}

void test_files_screen_assigns_reading_and_ui_fonts_independently() {
    SimBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    TEST_ASSERT_TRUE(vfs.mkdir("/fonts"));
    uint8_t rfnt[256]{};
    const size_t rfntLen = buildTestRfnt(rfnt, sizeof(rfnt));
    TEST_ASSERT_GREATER_THAN_UINT(0u, rfntLen);
    TEST_ASSERT_TRUE(vfs.writeAll("/fonts/a_ui.rfnt", rfnt, rfntLen));
    TEST_ASSERT_TRUE(vfs.writeAll("/fonts/b_read.rfnt", rfnt, rfntLen));

    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapNone);
    apps::registerAllApps(rt);
    static gfx::StaticFramebuffer<296, 128> fb;
    gfx::Canvas canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    NullPanel panel;
    rt.start(canvas.bounds(), 1000u);
    rt.commands().push(core::Command::pushApp(core::AppId::kFiles));
    rt.processCommands();
    rt.render(canvas, font, panel);

    uint32_t t = 1100u;
    auto act = [&](core::Action a) {
        t += 50u;
        rt.dispatchEvent(core::Event::makeAction(a, t));
        rt.render(canvas, font, panel);
    };
    act(core::Action::kConfirm);  // Simple root: enter Internal Storage
    act(core::Action::kNext);     // Books -> Fonts
    act(core::Action::kConfirm);  // enter /fonts, sorted a_ui.rfnt first
    act(core::Action::kConfirm);  // open a_ui.rfnt action sheet
    act(core::Action::kNext);     // item 0 Reading -> item 1 UI
    act(core::Action::kConfirm);  // assign UI font
    TEST_ASSERT_EQUAL_STRING("/fonts/a_ui.rfnt", rt.config().uiFontPath);
    TEST_ASSERT_EQUAL_STRING("", rt.config().readingFontPath);
    TEST_ASSERT_NOT_NULL(rt.uiFontSource());

    act(core::Action::kNext);     // select b_read.rfnt
    act(core::Action::kConfirm);  // open action sheet, focus item 0 Reading
    act(core::Action::kConfirm);  // assign Reading font
    TEST_ASSERT_EQUAL_STRING("/fonts/b_read.rfnt", rt.config().readingFontPath);
    TEST_ASSERT_EQUAL_STRING("/fonts/a_ui.rfnt", rt.config().uiFontPath);

    services::Config loaded{};
    TEST_ASSERT_TRUE(services::ConfigStore::load(vfs, loaded));
    TEST_ASSERT_EQUAL_STRING("/fonts/b_read.rfnt", loaded.readingFontPath);
    TEST_ASSERT_EQUAL_STRING("/fonts/a_ui.rfnt", loaded.uiFontPath);
}

void test_files_simple_mode_and_multi_partition_navigation() {
    SimBackend flash;
    flash.overrideTotalBytes = 2u * 1024u * 1024u;
    flash.overrideUsedBytes = 1u * 1024u * 1024u;
    SimBackend sd1Backend;
    SimBackend sd2Backend;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    TEST_ASSERT_TRUE(vfs.mount("/mnt/mmcblk0p1", &sd1Backend, false));
    TEST_ASSERT_TRUE(vfs.mount("/mnt/mmcblk0p2", &sd2Backend, false));
    TEST_ASSERT_TRUE(vfs.mkdir("/books"));
    TEST_ASSERT_TRUE(vfs.mkdir("/fonts"));
    const uint8_t body[] = "sample";
    TEST_ASSERT_TRUE(vfs.writeAll("/books/internal.txt", body, sizeof(body) - 1u));
    TEST_ASSERT_TRUE(vfs.mkdir("/mnt/mmcblk0p1/books"));
    TEST_ASSERT_TRUE(vfs.writeAll("/mnt/mmcblk0p1/books/sd1.txt", body, sizeof(body) - 1u));
    TEST_ASSERT_TRUE(vfs.mkdir("/mnt/mmcblk0p2/books"));
    TEST_ASSERT_TRUE(vfs.writeAll("/mnt/mmcblk0p2/books/sd2.txt", body, sizeof(body) - 1u));

    FakeSdStorage sd;
    sd.count = 3u;
    sd.parts[0] = {};
    sd.parts[0].number = 1u;
    sd.parts[0].startLba = 1000u;
    sd.parts[0].state = core::PartitionState::kMounted;
    sd.parts[0].totalBytes = 4u * 1024u * 1024u;
    sd.parts[0].freeBytes = 1u * 1024u * 1024u;
    std::snprintf(sd.parts[0].path, sizeof(sd.parts[0].path), "/mnt/mmcblk0p1");
    std::snprintf(sd.parts[0].label, sizeof(sd.parts[0].label), "Main");
    sd.parts[1] = {};
    sd.parts[1].number = 2u;
    sd.parts[1].startLba = 500u;
    sd.parts[1].state = core::PartitionState::kMounted;
    sd.parts[1].totalBytes = 2u * 1024u * 1024u;
    sd.parts[1].freeBytes = 512u * 1024u;
    std::snprintf(sd.parts[1].path, sizeof(sd.parts[1].path), "/mnt/mmcblk0p2");
    std::snprintf(sd.parts[1].label, sizeof(sd.parts[1].label), "Books");
    sd.parts[2] = {};
    sd.parts[2].number = 3u;
    sd.parts[2].startLba = 1500u;
    sd.parts[2].state = core::PartitionState::kMountFailed;
    std::snprintf(sd.parts[2].path, sizeof(sd.parts[2].path), "/mnt/mmcblk0p3");

    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapNone);
    rt.setSdStorage(&sd);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::FileManagerMode::kSimple),
                            rt.config().fileManagerMode);
    apps::registerAllApps(rt);

    static gfx::StaticFramebuffer<296, 128> fb;
    gfx::Canvas canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    NullPanel panel;
    rt.start(canvas.bounds(), 1000u);
    rt.commands().push(core::Command::pushApp(core::AppId::kFiles));
    rt.processCommands();
    rt.render(canvas, font, panel);
    TEST_ASSERT_EQUAL_STRING("文件", rt.topScreen()->barTitle());
    TEST_ASSERT_EQUAL_UINT(1u, sd.refreshStorageStatsCalls);

    // Verify internal storage capacity row renders "1/2M" without dangling stack buffer corruption.
    static gfx::StaticFramebuffer<296, 128> expectedFb;
    gfx::Canvas expectedCanvas = expectedFb.makeCanvas();
    expectedCanvas.clear(true);
    const int16_t barH = compositor::SystemBar::heightFor(canvas.bounds());
    const int16_t rowH = uikit::ListView::defaultRowHeightFor(canvas.bounds());
    uikit::ListView refList;
    refList.configure({0, barH, static_cast<int16_t>(canvas.width()),
                       static_cast<int16_t>(canvas.height() - barH)}, 4u, rowH);
    refList.setSelected(0u);
    const core::Rect row0 = refList.rowRect(0u);
    refList.render(expectedCanvas, font, row0, [](uint16_t idx) -> uikit::ListItemView {
        if (idx == 0u) return {"内部存储", "1/2M", gfx::icons::kFolder16, false, true};
        return {"", nullptr, nullptr, false, false};
    });
    for (int16_t y = row0.y; y < row0.bottom(); ++y) {
        for (int16_t x = row0.x; x < row0.right(); ++x) {
            TEST_ASSERT_EQUAL(expectedCanvas.getPixel(x, y), canvas.getPixel(x, y));
        }
    }

    uint32_t t = 1100u;
    auto act = [&](core::Action a) {
        t += 50u;
        rt.dispatchEvent(core::Event::makeAction(a, t));
        rt.render(canvas, font, panel);
    };
    auto step = [&](uint16_t n, core::Action a) {
        for (uint16_t i = 0; i < n; ++i) act(a);
    };

    // Root: [internal, p2 (LBA 500), p1 (LBA 1000), p3 (failed)].
    act(core::Action::kConfirm);  // enter internal storage
    TEST_ASSERT_EQUAL_STRING("内部存储", rt.topScreen()->barTitle());
    act(core::Action::kConfirm);  // enter books
    TEST_ASSERT_EQUAL_STRING("书籍", rt.topScreen()->barTitle());
    auto* ws = rt.arena().files();
    TEST_ASSERT_NOT_NULL(ws);
    TEST_ASSERT_EQUAL_UINT(1u, ws->count);
    TEST_ASSERT_EQUAL_STRING("internal.txt", ws->entries[0].name);
    act(core::Action::kBack);     // internal storage, focus on books
    TEST_ASSERT_EQUAL_STRING("内部存储", rt.topScreen()->barTitle());
    act(core::Action::kBack);     // root, focus internal
    TEST_ASSERT_EQUAL_STRING("文件", rt.topScreen()->barTitle());

    // First SD entry is partition 2 because its start LBA is lower.
    act(core::Action::kNext);
    act(core::Action::kConfirm);
    TEST_ASSERT_EQUAL_STRING("SD 卡分区 2 - Books", rt.topScreen()->barTitle());
    ws = rt.arena().files();
    TEST_ASSERT_EQUAL_UINT(1u, ws->count);
    TEST_ASSERT_EQUAL_STRING("books", ws->entries[0].name);

    // Simulated card removal while browsing a partition prompts and returns to safe root.
    sd.parts[1].state = core::PartitionState::kMountFailed;
    act(core::Action::kBack);
    TEST_ASSERT_EQUAL_STRING("文件", rt.topScreen()->barTitle());
    TEST_ASSERT_NOT_NULL(rt.topScreen());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::AppId::kFiles),
                            static_cast<uint8_t>(rt.topScreen()->appId()));

    // Disabled partition row stays on root and does not enter a directory.
    ws = rt.arena().files();
    TEST_ASSERT_EQUAL_UINT(4u, ws->count);
    step(3u, core::Action::kNext);  // row 3 = failed p3
    act(core::Action::kConfirm);
    TEST_ASSERT_EQUAL_STRING("文件", rt.topScreen()->barTitle());

    // Directory mode also shows mounted partition labels with the HardDrive icon at "/".
    sd.parts[1].state = core::PartitionState::kMounted;
    rt.config().fileManagerMode = static_cast<uint8_t>(services::FileManagerMode::kDirectory);
    act(core::Action::kBack);  // pop FilesScreen
    rt.commands().push(core::Command::pushApp(core::AppId::kFiles));
    rt.processCommands();
    rt.render(canvas, font, panel);
    ws = rt.arena().files();
    TEST_ASSERT_NOT_NULL(ws);
    TEST_ASSERT_EQUAL_UINT(4u, ws->count);  // books, fonts, mnt/mmcblk0p2, mnt/mmcblk0p1
    TEST_ASSERT_EQUAL_STRING("mnt/mmcblk0p2", ws->entries[2].name);
    expectedCanvas.clear(true);
    refList.configure({0, barH, static_cast<int16_t>(canvas.width()),
                       static_cast<int16_t>(canvas.height() - barH)}, 4u, rowH);
    refList.setSelected(0u);
    const core::Rect row2 = refList.rowRect(2u);
    refList.render(expectedCanvas, font, row2, [](uint16_t idx) -> uikit::ListItemView {
        if (idx == 2u) return {"mnt/mmcblk0p2", "Books", gfx::icons::kHardDrive16, false, true};
        return {"", nullptr, nullptr, false, false};
    });
    for (int16_t y = row2.y; y < row2.bottom(); ++y) {
        for (int16_t x = row2.x; x < row2.right(); ++x) {
            TEST_ASSERT_EQUAL(expectedCanvas.getPixel(x, y), canvas.getPixel(x, y));
        }
    }
}

void test_list_scroll_at_view_edges_stays_partial_refresh() {
    SimBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapNone);
    apps::registerAllApps(rt);

    static gfx::StaticFramebuffer<296, 128> fb;
    gfx::Canvas canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    NullPanel panel;
    uint32_t t = 1000u;
    rt.start(canvas.bounds(), t);
    rt.commands().push(core::Command::pushApp(core::AppId::kSettings));
    rt.processCommands();
    rt.render(canvas, font, panel);

    auto act = [&](core::Action a) {
        t += 50u;
        rt.dispatchEvent(core::Event::makeAction(a, t));
        return rt.render(canvas, font, panel);
    };
    using A = core::Action;
    act(A::kConfirm);  // Enter Reading group (10 items, 5 visible rows on 296x128)

    // Wrapping from top to bottom scrolls the long list and must stay a partial refresh.
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kPartialRect),
                            static_cast<uint8_t>(act(A::kPrev)));
    TEST_ASSERT_EQUAL_INT16(16, panel.lastDirty.y);
    TEST_ASSERT_LESS_THAN_INT16(static_cast<int16_t>(canvas.bounds().h), panel.lastDirty.h);

    // Wrapping back from bottom to top scrolls again without a full-screen refresh.
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kPartialRect),
                            static_cast<uint8_t>(act(A::kNext)));

    // Moving downward past the viewport edge also stays partial.
    for (int i = 0; i < 5; ++i) {
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kPartialRect),
                                static_cast<uint8_t>(act(A::kNext)));
    }
    TEST_ASSERT_EQUAL_INT16(16, panel.lastDirty.y);
    TEST_ASSERT_LESS_THAN_INT16(static_cast<int16_t>(canvas.bounds().h), panel.lastDirty.h);
}

namespace {

class FakeMemoryTelemetry final : public core::IResourceTelemetry {
public:
    core::RuntimeMemoryTelemetry sample(core::RuntimePhase phase) const override {
        core::RuntimeMemoryTelemetry t{};
        t.phase = phase;
        t.heapValid = true;
        t.stackValid = true;
        t.freeHeapBytes = 38u * 1024u;
        t.largestFreeBlockBytes = 20u * 1024u;
        t.minFreeHeapBytes = 31u * 1024u;
        t.stackHeadroomBytes = 2u * 1024u;
        return t;
    }
};

}  // namespace

namespace {

void runHwSwInfoProfile(int profile) {
    SimBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));

    FakeSdStorage sd;
    sd.count = 1u;
    sd.parts[0].number = 1u;
    sd.parts[0].state = core::PartitionState::kMounted;
    sd.parts[0].totalBytes = 32ull * 1024ull * 1024ull;
    sd.parts[0].freeBytes = 24ull * 1024ull * 1024ull;

    FakeMemoryTelemetry memTelemetry;
    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapWifi | core::kCapRtc | core::kCapTempHumi | core::kCapSd);
    rt.setSdStorage(&sd);
    rt.setTelemetry(&memTelemetry);
    rt.setResetReason(services::ResetReason::kPowerOn);
    runtime::BoardInfo bi;
    bi.boardName = "esp8266_gdem029a01";
    bi.mcuName = "ESP8266EX";
    bi.panelDriver = "IL3820";
    bi.buildTime = "Dec 26 2026 12:00";
    bi.flashBytes = 4u * 1024u * 1024u;
    bi.flashSpeedHz = 80u * 1000u * 1000u;
    bi.cpuFreqMhz = 160u;
    bi.panelWidth = 296u;
    bi.panelHeight = 128u;
    bi.panelPhysWidth = 128u;
    bi.panelPhysHeight = 296u;
    bi.hwFeatures = runtime::kHwSdSlot | runtime::kHwRtc;
    rt.setBoardInfo(bi);
    apps::registerAllApps(rt);

    gfx::StaticFramebuffer<296, 128> fbSmallInc, fbSmallFull;
    gfx::StaticFramebuffer<400, 300> fbLargeInc, fbLargeFull;
    gfx::Canvas incCanvas = profile == 0 ? fbSmallInc.makeCanvas() : fbLargeInc.makeCanvas();
    gfx::Canvas fullCanvas = profile == 0 ? fbSmallFull.makeCanvas() : fbLargeFull.makeCanvas();
    incCanvas.clear(true);
    fullCanvas.clear(true);
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    NullPanel panelInc, panelFull;

    uint32_t t = 1000u + static_cast<uint32_t>(profile) * 100000u;
    auto act = [&](core::Action a) {
        t += 50u;
        rt.dispatchEvent(core::Event::makeAction(a, t));
        rt.render(incCanvas, font, panelInc);  // commits only dirty rects into persistent fb
    };
    auto verifyIncremental = [&]() {
        fullCanvas.clear(true);
        rt.compositor().invalidateFull(false);
        rt.render(fullCanvas, font, panelFull);
        TEST_ASSERT_EQUAL_MEMORY(incCanvas.data(), fullCanvas.data(), incCanvas.bufferBytes());
    };
    int cursor = 0;
    int groupCount = 5;
    auto enterItem = [&](int targetIndex, const char* expectedTitle) {
        const int steps = (targetIndex - cursor + groupCount) % groupCount;
        for (int i = 0; i < steps; ++i) act(core::Action::kNext);
        cursor = targetIndex;
        act(core::Action::kConfirm);
        verifyIncremental();
        if (expectedTitle) {
            TEST_ASSERT_EQUAL_STRING(expectedTitle, rt.topScreen()->barTitle());
            TEST_ASSERT_NULL(rt.compositor().activeOverlay());  // page, not the old MessageBox
        }
    };

    rt.start(incCanvas.bounds(), t);
    act(core::Action::kHome);
    rt.commands().push(core::Command::pushApp(core::AppId::kSettings));
    rt.processCommands();
    for (int i = 0; i < 4; ++i) act(core::Action::kNext);  // System group (index 4)
    act(core::Action::kConfirm);
    groupCount = 14;        // 14 items in System group
    cursor = 0;
    const uint32_t callsBefore = sd.refreshStorageStatsCalls;
    enterItem(11, "硬件信息");  // item 11 = Hardware Info
    TEST_ASSERT_GREATER_THAN_UINT32(callsBefore, sd.refreshStorageStatsCalls);

    for (int step = 0; step < 8; ++step) {
        act(core::Action::kNext);  // info page focus only; list cursor unchanged
        verifyIncremental();
    }

    act(core::Action::kBack);  // back to System settings list (cursor restored to item 11)
    verifyIncremental();
    enterItem(12, "软件信息");  // item 12 = Software Info

    for (int step = 0; step < 12; ++step) {
        act(core::Action::kNext);
        verifyIncremental();
    }

    // Switch UI language to English and verify localized titles on info pages.
    rt.config().locale = static_cast<uint8_t>(services::i18n::Lang::kEn);
    rt.compositor().invalidateFull(false);
    act(core::Action::kBack);  // returns to item 12 (Software Info)
    cursor = 12;
    enterItem(12, "Software Info");
    act(core::Action::kBack);
    cursor = 12;
    enterItem(11, "Hardware Info");
    act(core::Action::kHome);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::AppId::kLauncher),
                            static_cast<uint8_t>(rt.topScreen()->appId()));
}

}  // namespace

void test_settings_hw_and_sw_info_pages_replace_device_info_dialog() {
    runHwSwInfoProfile(0);
    runHwSwInfoProfile(1);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_all_7_apps_navigation_and_standby_on_dual_viewports);
    RUN_TEST(test_settings_hw_and_sw_info_pages_replace_device_info_dialog);
    RUN_TEST(test_i18n_ui_switching_and_reader_experience_features);
    RUN_TEST(test_settings_screen_exposes_all_configurable_options);
    RUN_TEST(test_clock_regions_manual_sync_and_refresh);
    RUN_TEST(test_weather_r1_layout_and_partial_redraw_consistency);
    RUN_TEST(test_jump_chapters_and_cancel_incremental_pagination);
    RUN_TEST(test_jump_rebuilds_old_window_and_preserves_position_on_read_failure);
    RUN_TEST(test_reader_menu_redraw_and_freeze);
    RUN_TEST(test_sleep_from_settings_and_battery_values);
    RUN_TEST(test_ui_font_and_reading_font_are_independent_with_fallbacks);
    RUN_TEST(test_ui_font_default_uses_system_external_and_falls_back);
    RUN_TEST(test_files_screen_assigns_reading_and_ui_fonts_independently);
    RUN_TEST(test_files_simple_mode_and_multi_partition_navigation);
    RUN_TEST(test_list_scroll_at_view_edges_stays_partial_refresh);
    return UNITY_END();
}

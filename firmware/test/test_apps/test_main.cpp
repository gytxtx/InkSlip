#include <unity.h>

#include <cstdio>
#include <cstring>

#include "app_runtime.h"
#include "apps_registry.h"
#include "book_repository.h"
#include "canvas.h"
#include "config_store.h"
#include "emergency_font.h"
#include "fhs_paths.h"
#include "font_renderer.h"
#include "i18n_generated.h"
#include "memo_slip.h"
#include "reader_screen.h"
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
    core::Status hibernate() override { return core::Status::Ok(); }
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
    TEST_ASSERT_EQUAL_STRING("系统", rt.topScreen()->barTitle());
    // Item 0 in System group is Language -> Confirm opens OptionPicker -> Next selects English -> Confirm saves
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 1100u));
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 1200u));
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 1300u));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::LocaleId::kEn), rt.config().locale);
    TEST_ASSERT_EQUAL_STRING("System", rt.topScreen()->barTitle());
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

    // Group 0: Reading & Type
    act(core::Action::kConfirm);  // Enter Reading group (item 0 = FontSize)
    act(core::Action::kNext);     // item 1 = ExternalFont
    act(core::Action::kConfirm);  // Open OptionPicker (0=Default, 1=custom12.rfnt)
    act(core::Action::kNext);     // Select custom12.rfnt
    act(core::Action::kConfirm);  // Apply
    TEST_ASSERT_EQUAL_STRING("/fonts/custom12.rfnt", rt.config().activeFontPath);
    // Skip Layout(2), Orientation(3), SystemBar(4) -> Kinsoku(5)
    act(core::Action::kNext);
    act(core::Action::kNext);
    act(core::Action::kNext);
    act(core::Action::kNext);
    act(core::Action::kConfirm);  // Toggle enableKinsoku true -> false
    TEST_ASSERT_FALSE(rt.config().enableKinsoku);
    act(core::Action::kNext);     // item 6 = WordWrap
    act(core::Action::kConfirm);  // Toggle wrapAsciiWords true -> false
    TEST_ASSERT_FALSE(rt.config().wrapAsciiWords);
    act(core::Action::kBack);     // Back to root (selected = 0)

    // Group 1: Display
    act(core::Action::kNext);     // Select Display group (1)
    act(core::Action::kConfirm);  // Enter Display group (item 0 = FullCleanEvery)
    act(core::Action::kConfirm);  // Open StepperDialog (default 10, step 5)
    act(core::Action::kNext);     // 10 -> 15
    act(core::Action::kConfirm);  // Save
    TEST_ASSERT_EQUAL_UINT16(15u, rt.config().fullCleanEveryPages);
    act(core::Action::kNext);
    act(core::Action::kNext);
    act(core::Action::kConfirm);  // Battery display
    act(core::Action::kPrev);     // Icon + % -> Voltage
    act(core::Action::kConfirm);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::BatteryDisplay::kVoltage),
                            rt.config().batteryDisplay);
    act(core::Action::kBack);     // Back to root (selected = 1)

    // Group 2: Power & Standby
    act(core::Action::kNext);     // Select Power group (2)
    act(core::Action::kConfirm);  // Enter Power group (item 0 = StandbyMode)
    act(core::Action::kNext);     // item 1 = AutoSleep
    act(core::Action::kNext);     // item 2 = LowPowerIdle
    act(core::Action::kConfirm);  // Toggle lowPowerIdle true -> false
    TEST_ASSERT_FALSE(rt.config().lowPowerIdle);
    act(core::Action::kBack);     // Back to root (selected = 2)

    // Group 3: Time & Hardware
    act(core::Action::kNext);     // Select Time & Hardware group (3)
    act(core::Action::kConfirm);  // Enter Time & Hardware (item 0 = TimeZone)
    act(core::Action::kConfirm);  // Open StepperDialog (default 0, step 30, kUtcOffset)
    act(core::Action::kNext);     // 0 -> +30
    act(core::Action::kNext);     // +30 -> +60
    act(core::Action::kConfirm);  // Save UTC+01:00
    TEST_ASSERT_EQUAL_INT16(60, rt.config().utcOffsetMinutes);

    act(core::Action::kNext);     // item 1 = QuickHold
    act(core::Action::kConfirm);  // Open OptionPicker (0=Sleep, 1=Transfer, 2=FullClean)
    act(core::Action::kNext);     // Transfer
    act(core::Action::kConfirm);  // Save
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::QuickHoldAction::kTransfer),
                            rt.config().quickHoldAction);

    act(core::Action::kNext);     // item 2 = RightKeyPin
    act(core::Action::kConfirm);  // Open OptionPicker (0=Auto, 1=GPIO3, 2=GPIO5)
    act(core::Action::kNext);     // GPIO3
    act(core::Action::kConfirm);  // Save
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::RightKeyPin::kGpio3),
                            rt.config().rightKeyPin);

    act(core::Action::kNext);     // item 3 = RtcChip
    act(core::Action::kConfirm);  // Toggle BL8025T -> RX8025T
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::RtcChip::kRx8025t),
                            rt.config().rtcChip);

    act(core::Action::kNext);     // item 4 = BatteryCal
    act(core::Action::kConfirm);  // Open StepperDialog (default 0, step 10, kSigned)
    act(core::Action::kPrev);     // 0 -> -10
    act(core::Action::kConfirm);  // Save
    TEST_ASSERT_EQUAL_INT16(-10, rt.config().batteryCalMv);
    act(core::Action::kBack);     // Back to root (selected = 3)

    // Group 4: System
    act(core::Action::kNext);     // Select System group (4)
    act(core::Action::kConfirm);  // Enter System group (item 0 = Language)
    act(core::Action::kNext);     // item 1 = StartupScreen
    act(core::Action::kConfirm);  // Toggle Launcher -> Reader
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::StartupScreen::kReader),
                            rt.config().startupScreen);

    TEST_ASSERT_GREATER_OR_EQUAL_INT(10, configChangedCalls);

    // Verify all changes persisted to /etc/config.cfg
    services::Config loaded{};
    services::configInitDefaults(loaded);
    TEST_ASSERT_TRUE(services::ConfigStore::load(vfs, loaded));
    TEST_ASSERT_EQUAL_STRING("/fonts/custom12.rfnt", loaded.activeFontPath);
    TEST_ASSERT_FALSE(loaded.enableKinsoku);
    TEST_ASSERT_FALSE(loaded.wrapAsciiWords);
    TEST_ASSERT_EQUAL_UINT16(15u, loaded.fullCleanEveryPages);
    TEST_ASSERT_EQUAL_UINT8(rt.config().batteryDisplay, loaded.batteryDisplay);
    TEST_ASSERT_FALSE(loaded.lowPowerIdle);
    TEST_ASSERT_EQUAL_INT16(60, loaded.utcOffsetMinutes);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::QuickHoldAction::kTransfer), loaded.quickHoldAction);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::RightKeyPin::kGpio3), loaded.rightKeyPin);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::RtcChip::kRx8025t), loaded.rtcChip);
    TEST_ASSERT_EQUAL_INT16(-10, loaded.batteryCalMv);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::StartupScreen::kReader), loaded.startupScreen);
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
    rt.config().orientation = portrait ? 1 : 0;
    rt.config().showSystemBar = !portrait;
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
    const A actions[] = {A::kNext, A::kNext, A::kConfirm, A::kPrev, A::kConfirm};
    for (auto a : actions) rt.dispatchEvent(core::Event::makeAction(a, 1010u));
    TEST_ASSERT_TRUE(rt.sleepRequested());
    TEST_ASSERT_TRUE(rt.requestedSleepReason() == core::SleepReason::kManual);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_all_7_apps_navigation_and_standby_on_dual_viewports);
    RUN_TEST(test_i18n_ui_switching_and_reader_experience_features);
    RUN_TEST(test_settings_screen_exposes_all_configurable_options);
    RUN_TEST(test_reader_menu_redraw_and_freeze);
    RUN_TEST(test_sleep_from_settings_and_battery_values);
    return UNITY_END();
}

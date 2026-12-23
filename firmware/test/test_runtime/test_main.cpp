#include <unity.h>

#include <cstdio>
#include <cstring>

#include "app_runtime.h"
#include "apps_registry.h"
#include "canvas.h"
#include "config_store.h"
#include "emergency_font.h"
#include "font_renderer.h"
#include "reader_screen.h"

namespace {

class DummyPanel final : public core::IPanel {
public:
    bool init() override { return true; }
    bool flush(const uint8_t*, uint16_t, uint16_t, bool, core::RefreshMode mode, core::Rect) override {
        ++flushes;
        lastMode = mode;
        return true;
    }
    void setInverted(bool inv) override { inverted = inv; }
    void powerOff() override {}
    core::Status hibernate() override { return core::Status::Ok(); }
    uint32_t flushes = 0;
    core::RefreshMode lastMode = core::RefreshMode::kNone;
    bool inverted = false;
};

class MemBackend final : public core::IVfsBackend {
public:
    static constexpr size_t kMaxNodes = 16;
    static constexpr size_t kMaxBytes = 2048;

    bool failWrites = false;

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
        if (failWrites || n > kMaxBytes) return false;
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
        if (failWrites) return nullptr;
        w_.begin(this, p);
        return &w_;
    }
    bool mkdir(const char* p) override {
        if (failWrites) return false;
        if (find(p) >= 0) return true;
        const int i = alloc();
        if (i < 0) return false;
        nodes_[i].used = true;
        nodes_[i].isDir = true;
        std::snprintf(nodes_[i].path, sizeof(nodes_[i].path), "%s", p);
        return true;
    }
    bool remove(const char* p) override {
        if (failWrites) return false;
        const int i = find(p);
        if (i < 0) return false;
        nodes_[i] = {};
        return true;
    }
    bool rename(const char* a, const char* b) override {
        if (failWrites) return false;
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
        void begin(MemBackend* o, const char* p) {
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
        MemBackend* o_ = nullptr;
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

class SpyScreen final : public runtime::IScreen {
public:
    SpyScreen(core::AppId id, core::SleepPolicy policy, const char* title)
        : id_(id), policy_(policy), title_(title) {}

    core::AppId appId() const override { return id_; }
    core::SleepPolicy sleepPolicy() const override { return policy_; }
    const char* barTitle() const override { return title_; }

    void onEnter(runtime::ScreenContext& ctx) override {
        ++enterCount;
        acquireIfNeeded(ctx);
    }
    void onSuspend(runtime::ScreenContext& ctx) override {
        ++suspendCount;
        releaseIfOwned(ctx);
    }
    void onResume(runtime::ScreenContext& ctx) override {
        ++resumeCount;
        acquireIfNeeded(ctx);
    }
    void onExit(runtime::ScreenContext& ctx) override {
        ++exitCount;
        releaseIfOwned(ctx);
    }
    bool persistBeforeModeChange(runtime::ScreenContext&) override {
        ++persistCalls;
        return !failPersist;
    }
    void onEvent(const core::Event& ev, runtime::ScreenContext& ctx) override {
        if (ev.type == core::EventType::kAction && ev.data.action == core::Action::kConfirm) {
            if (id_ == core::AppId::kLauncher) {
                ctx.commands.push(core::Command::pushApp(core::AppId::kReader));
            }
        } else if (ev.type == core::EventType::kAction && ev.data.action == core::Action::kBack) {
            ctx.commands.push(core::Command::simple(core::CommandType::kPopScreen));
        } else if (ev.type == core::EventType::kDialogResult) {
            ++dialogResultCount;
            lastDialogAccepted = ev.data.dialog.accepted;
            lastDialogId = ev.data.dialog.requestId;
        }
    }
    void render(gfx::Canvas& canvas, const gfx::FontRenderer&, core::Rect viewport, core::Rect) override {
        canvas.drawRect(viewport.inset(2), true);
    }

    uint32_t enterCount = 0;
    uint32_t suspendCount = 0;
    uint32_t resumeCount = 0;
    uint32_t exitCount = 0;
    uint32_t persistCalls = 0;
    bool failPersist = false;
    uint32_t dialogResultCount = 0;
    bool lastDialogAccepted = false;
    uint16_t lastDialogId = 0;
    runtime::ArenaHandle<runtime::ReaderWorkspace> rdrHandle{};
    runtime::ArenaHandle<runtime::FilesWorkspace> filesHandle{};
    runtime::ArenaHandle<runtime::TransferWorkspace> trHandle{};

private:
    void acquireIfNeeded(runtime::ScreenContext& ctx) {
        if (id_ == core::AppId::kReader) (void)ctx.arena.acquireReader(id_, &rdrHandle);
        if (id_ == core::AppId::kFiles) (void)ctx.arena.acquireFiles(id_, &filesHandle);
        if (id_ == core::AppId::kTransfer) (void)ctx.arena.acquireTransfer(id_, &trHandle);
    }
    void releaseIfOwned(runtime::ScreenContext& ctx) {
        if (rdrHandle.valid()) (void)ctx.arena.release(rdrHandle);
        if (filesHandle.valid()) (void)ctx.arena.release(filesHandle);
        if (trHandle.valid()) (void)ctx.arena.release(trHandle);
    }

    core::AppId id_;
    core::SleepPolicy policy_;
    const char* title_;
};

}  // namespace

void setUp() {}
void tearDown() {}

void test_runtime_screen_stack_work_arena_and_idle_sleep() {
    vfs::MountTable vfs;
    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapWifi | core::kCapSd);

    SpyScreen launcher(core::AppId::kLauncher, core::SleepPolicy::kMenu, "Launcher");
    SpyScreen reader(core::AppId::kReader, core::SleepPolicy::kReader, "Reader");
    SpyScreen transfer(core::AppId::kTransfer, core::SleepPolicy::kTransfer, "Transfer");

    TEST_ASSERT_TRUE(rt.registerApp({core::AppId::kLauncher, "Home", nullptr, core::kCapNone, false, &launcher}));
    TEST_ASSERT_TRUE(rt.registerApp({core::AppId::kReader, "Reader", nullptr, core::kCapNone, true, &reader}));
    TEST_ASSERT_TRUE(rt.registerApp({core::AppId::kTransfer, "Transfer", nullptr, core::kCapWifi, true, &transfer}));

    static gfx::StaticFramebuffer<296, 128> fb;
    gfx::Canvas canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    DummyPanel panel;

    rt.start(canvas.bounds(), 1000u);
    TEST_ASSERT_EQUAL_PTR(&launcher, rt.topScreen());
    TEST_ASSERT_EQUAL_UINT32(1u, launcher.enterCount);
    rt.render(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT32(1u, panel.flushes);

    // Confirm on Launcher -> suspends Launcher, enters Reader, activates Reader WorkArena
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 1200u));
    TEST_ASSERT_EQUAL_PTR(&reader, rt.topScreen());
    TEST_ASSERT_EQUAL_UINT32(1u, launcher.suspendCount);
    TEST_ASSERT_EQUAL_UINT32(0u, launcher.exitCount);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(runtime::ArenaMode::kReader),
                            static_cast<uint8_t>(rt.arena().mode()));

    // Enter TransferMode -> calls persistBeforeModeChange, suspends Reader, acquires Transfer
    rt.commands().push(core::Command::simple(core::CommandType::kEnterTransfer));
    rt.processCommands();
    TEST_ASSERT_EQUAL_PTR(&transfer, rt.topScreen());
    TEST_ASSERT_EQUAL_UINT32(1u, reader.persistCalls);
    TEST_ASSERT_EQUAL_UINT32(1u, reader.suspendCount);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(runtime::ArenaMode::kTransfer),
                            static_cast<uint8_t>(rt.arena().mode()));

    // Home shortcut while in TransferMode exits transfer back to Launcher
    rt.dispatchEvent(core::Event::makeAction(core::Action::kHome, 2000u));
    TEST_ASSERT_EQUAL_PTR(&launcher, rt.topScreen());
    TEST_ASSERT_FALSE(rt.state().transferActive);
    TEST_ASSERT_EQUAL_UINT32(1u, transfer.exitCount);
    TEST_ASSERT_EQUAL_UINT32(1u, reader.exitCount);
    TEST_ASSERT_EQUAL_UINT32(1u, launcher.resumeCount);

    // Idle timeout on Launcher (menu policy caps 10 min -> 3 min = 180,000 ms)
    rt.tick(2000u + 180000u);
    TEST_ASSERT_TRUE(rt.sleepRequested());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::SleepReason::kIdleTimeout),
                            static_cast<uint8_t>(rt.requestedSleepReason()));
}

void test_runtime_without_vfs_does_not_start_or_process_screen_commands() {
    runtime::AppRuntime rt;
    rt.init(nullptr, core::kCapNone);
    SpyScreen launcher(core::AppId::kLauncher, core::SleepPolicy::kMenu, "Launcher");
    TEST_ASSERT_TRUE(rt.registerApp({core::AppId::kLauncher, "Home", nullptr,
                                     core::kCapNone, false, &launcher}));

    rt.start({0, 0, 296, 128}, 100u);
    TEST_ASSERT_NULL(rt.topScreen());
    rt.commands().push(core::Command::pushApp(core::AppId::kLauncher));
    rt.processCommands();
    rt.tick(200u);
    TEST_ASSERT_NULL(rt.topScreen());
    TEST_ASSERT_EQUAL_UINT32(0u, launcher.enterCount);
}

void test_runtime_overlay_routes_dialog_result_to_top_screen() {
    vfs::MountTable vfs;
    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapNone);

    SpyScreen launcher(core::AppId::kLauncher, core::SleepPolicy::kMenu, "Launcher");
    rt.registerApp({core::AppId::kLauncher, "Home", nullptr, core::kCapNone, false, &launcher});
    rt.start({0, 0, 296, 128}, 0u);

    auto* dlg = rt.overlaySlot().emplace<uikit::ConfirmDialog>(77u, "Reset", "Reset defaults?",
                                                               "No", "Yes", true);
    rt.compositor().setOverlay(dlg);
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 500u));

    TEST_ASSERT_FALSE(rt.overlaySlot().hasActive());
    TEST_ASSERT_NULL(rt.compositor().activeOverlay());
    TEST_ASSERT_EQUAL_UINT16(77u, launcher.lastDialogId);
    TEST_ASSERT_TRUE(launcher.lastDialogAccepted);
}

void test_runtime_resource_budget_and_telemetry() {
    class FakeTelemetry final : public core::IResourceTelemetry {
    public:
        core::RuntimeMemoryTelemetry sample(core::RuntimePhase phase) const override {
            return {phase, true, true, 0u, 24576u, 18432u, 20480u, 2048u};
        }
    };

    const core::StaticMemoryLayout layout = runtime::AppRuntime::staticMemoryLayout(4736u);
    TEST_ASSERT_EQUAL_UINT32(4736u, static_cast<uint32_t>(layout.framebufferBytes));
    const size_t maxWs = layout.readerWorkspaceBytes > layout.filesWorkspaceBytes
                             ? layout.readerWorkspaceBytes
                             : layout.filesWorkspaceBytes;
    const size_t expectedMax = maxWs > layout.transferWorkspaceBytes ? maxWs : layout.transferWorkspaceBytes;
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(static_cast<uint32_t>(expectedMax),
                                        static_cast<uint32_t>(layout.workArenaBytes));
    TEST_ASSERT_LESS_THAN_UINT32(
        static_cast<uint32_t>(layout.readerWorkspaceBytes + layout.filesWorkspaceBytes +
                              layout.transferWorkspaceBytes),
        static_cast<uint32_t>(layout.workArenaBytes));
    TEST_ASSERT_GREATER_THAN_UINT32(0u, static_cast<uint32_t>(layout.uiFontWorkspaceBytes));
    TEST_ASSERT_LESS_THAN_UINT32(static_cast<uint32_t>(layout.fontCacheBytes),
                                 static_cast<uint32_t>(layout.uiFontWorkspaceBytes));

    vfs::MountTable vfs;
    runtime::AppRuntime rt;
    FakeTelemetry tel;
    rt.init(&vfs, core::kCapWifi);
    rt.setTelemetry(&tel);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RuntimePhase::kBoot),
                            static_cast<uint8_t>(rt.currentPhase()));

    const auto snap = rt.sampleMemory(core::RuntimePhase::kReading);
    TEST_ASSERT_TRUE(snap.heapValid);
    TEST_ASSERT_TRUE(snap.stackValid);
    TEST_ASSERT_EQUAL_UINT32(24576u, snap.freeHeapBytes);
    TEST_ASSERT_EQUAL_UINT32(18432u, snap.largestFreeBlockBytes);
    TEST_ASSERT_EQUAL_UINT32(2048u, snap.stackHeadroomBytes);
}

void test_lifecycle_roundtrips_overlay_preservation_and_module_hooks() {
    struct ModCounters {
        uint32_t activates = 0;
        uint32_t deactivates = 0;
        uint32_t bgTicks = 0;
    } rdrHooks{};

    vfs::MountTable vfs;
    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapWifi | core::kCapSd);

    SpyScreen launcher(core::AppId::kLauncher, core::SleepPolicy::kMenu, "Home");
    SpyScreen reader(core::AppId::kReader, core::SleepPolicy::kReader, "Reader");
    SpyScreen files(core::AppId::kFiles, core::SleepPolicy::kFiles, "Files");
    SpyScreen settings(core::AppId::kSettings, core::SleepPolicy::kMenu, "Settings");
    SpyScreen transfer(core::AppId::kTransfer, core::SleepPolicy::kTransfer, "Transfer");

    rt.registerApp({core::AppId::kLauncher, "Home", nullptr, core::kCapNone, false, &launcher});
    runtime::AppModuleDescriptor rdrDesc{core::AppId::kReader, "Read", nullptr, core::kCapNone, true, &reader};
    rdrDesc.moduleUserData = &rdrHooks;
    rdrDesc.onActivate = [](void* u) { ++static_cast<ModCounters*>(u)->activates; };
    rdrDesc.onDeactivate = [](void* u) { ++static_cast<ModCounters*>(u)->deactivates; };
    rdrDesc.onBackgroundTick = [](void* u, uint32_t) { ++static_cast<ModCounters*>(u)->bgTicks; };
    rt.registerApp(rdrDesc);
    rt.registerApp({core::AppId::kFiles, "Files", nullptr, core::kCapNone, true, &files});
    rt.registerApp({core::AppId::kSettings, "Settings", nullptr, core::kCapNone, true, &settings});
    rt.registerApp({core::AppId::kTransfer, "Transfer", nullptr, core::kCapWifi, true, &transfer});

    rt.start({0, 0, 296, 128}, 100u);
    rt.commands().push(core::Command::pushApp(core::AppId::kReader));
    rt.processCommands();
    TEST_ASSERT_EQUAL_PTR(&reader, rt.topScreen());
    TEST_ASSERT_EQUAL_UINT32(1u, rdrHooks.activates);

    // 1. Reader -> Overlay -> Reader: MUST NOT suspend Reader or release WorkArena
    const uint32_t arenaGenBeforeOv = rt.arena().generation();
    auto* dlg = rt.overlaySlot().emplace<uikit::ConfirmDialog>(11u, "Info", "Stay active?", "No", "Yes", true);
    rt.compositor().setOverlay(dlg);
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 200u));
    TEST_ASSERT_EQUAL_UINT32(0u, reader.suspendCount);
    TEST_ASSERT_EQUAL_UINT32(arenaGenBeforeOv, rt.arena().generation());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(runtime::ArenaMode::kReader),
                            static_cast<uint8_t>(rt.arena().mode()));
    TEST_ASSERT_EQUAL_UINT32(1u, reader.dialogResultCount);

    // 2. Reader -> Files -> Reader: suspends Reader, switches WorkArena to Files, resumes Reader
    rt.commands().push(core::Command::pushApp(core::AppId::kFiles));
    rt.processCommands();
    TEST_ASSERT_EQUAL_PTR(&files, rt.topScreen());
    TEST_ASSERT_EQUAL_UINT32(1u, reader.suspendCount);
    TEST_ASSERT_EQUAL_UINT32(1u, rdrHooks.deactivates);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(runtime::ArenaMode::kFiles),
                            static_cast<uint8_t>(rt.arena().mode()));
    rt.commands().push(core::Command::simple(core::CommandType::kPopScreen));
    rt.processCommands();
    TEST_ASSERT_EQUAL_PTR(&reader, rt.topScreen());
    TEST_ASSERT_EQUAL_UINT32(1u, files.exitCount);
    TEST_ASSERT_EQUAL_UINT32(1u, reader.resumeCount);
    TEST_ASSERT_EQUAL_UINT32(2u, rdrHooks.activates);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(runtime::ArenaMode::kReader),
                            static_cast<uint8_t>(rt.arena().mode()));

    // 3. Reader -> Settings -> Reader
    rt.commands().push(core::Command::pushApp(core::AppId::kSettings));
    rt.processCommands();
    TEST_ASSERT_EQUAL_PTR(&settings, rt.topScreen());
    TEST_ASSERT_EQUAL_UINT32(2u, reader.suspendCount);
    rt.commands().push(core::Command::simple(core::CommandType::kPopScreen));
    rt.processCommands();
    TEST_ASSERT_EQUAL_PTR(&reader, rt.topScreen());
    TEST_ASSERT_EQUAL_UINT32(2u, reader.resumeCount);

    // 4. Reader -> Transfer -> Reader (Back exits Transfer and resumes Reader)
    rt.commands().push(core::Command::simple(core::CommandType::kEnterTransfer));
    rt.processCommands();
    TEST_ASSERT_EQUAL_PTR(&transfer, rt.topScreen());
    TEST_ASSERT_TRUE(rt.state().transferActive);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(runtime::ArenaMode::kTransfer),
                            static_cast<uint8_t>(rt.arena().mode()));
    rt.commands().push(core::Command::simple(core::CommandType::kExitTransfer));
    rt.processCommands();
    TEST_ASSERT_EQUAL_PTR(&reader, rt.topScreen());
    TEST_ASSERT_FALSE(rt.state().transferActive);
    TEST_ASSERT_EQUAL_UINT32(3u, reader.resumeCount);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(runtime::ArenaMode::kReader),
                            static_cast<uint8_t>(rt.arena().mode()));

    // 5. Files -> Reader -> Home unwinds stack cleanly
    rt.commands().push(core::Command::simple(core::CommandType::kGoHome));
    rt.processCommands();
    TEST_ASSERT_EQUAL_PTR(&launcher, rt.topScreen());
    rt.commands().push(core::Command::pushApp(core::AppId::kFiles));
    rt.commands().push(core::Command::pushApp(core::AppId::kReader));
    rt.processCommands();
    TEST_ASSERT_EQUAL_UINT(3u, rt.stackDepth());
    rt.commands().push(core::Command::simple(core::CommandType::kGoHome));
    rt.processCommands();
    TEST_ASSERT_EQUAL_PTR(&launcher, rt.topScreen());
    TEST_ASSERT_EQUAL_UINT(1u, rt.stackDepth());

    // 6. Background module tick runs on tick()
    rt.tick(500u);
    TEST_ASSERT_EQUAL_UINT32(1u, rdrHooks.bgTicks);
}

void test_work_arena_generation_handles_stale_events_and_stack_limits() {
    // 1. WorkArena generation handle invalidation & stale release protection
    runtime::WorkArena arena;
    runtime::ArenaHandle<runtime::ReaderWorkspace> hRdr{};
    runtime::ArenaHandle<runtime::FilesWorkspace> hFiles{};
    runtime::ArenaHandle<runtime::TransferWorkspace> hTr{};

    for (int i = 0; i < 6; ++i) {
        TEST_ASSERT_NOT_NULL(arena.acquireReader(core::AppId::kReader, &hRdr));
        TEST_ASSERT_NOT_NULL(arena.resolve(hRdr));
        TEST_ASSERT_NOT_NULL(arena.acquireFiles(core::AppId::kFiles, &hFiles));
        // Old reader handle MUST be invalidated and cannot release the new Files owner!
        TEST_ASSERT_NULL(arena.resolve(hRdr));
        TEST_ASSERT_FALSE(arena.release(hRdr));
        TEST_ASSERT_NOT_NULL(arena.resolve(hFiles));
        TEST_ASSERT_NOT_NULL(arena.acquireTransfer(core::AppId::kTransfer, &hTr));
        TEST_ASSERT_NULL(arena.resolve(hFiles));
        TEST_ASSERT_TRUE(arena.release(hTr));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(runtime::ArenaMode::kNone),
                                static_cast<uint8_t>(arena.mode()));
    }

    // 2. Stale DialogResultEvent rejected after screen transition
    vfs::MountTable vfs;
    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapWifi);

    SpyScreen s0(core::AppId::kLauncher, core::SleepPolicy::kMenu, "S0");
    SpyScreen s1(core::AppId::kFiles, core::SleepPolicy::kFiles, "S1");
    SpyScreen s2(core::AppId::kReader, core::SleepPolicy::kReader, "S2");
    SpyScreen s3(core::AppId::kClock, core::SleepPolicy::kDesk, "S3");
    SpyScreen s4(core::AppId::kWeather, core::SleepPolicy::kDesk, "S4");
    SpyScreen s5(core::AppId::kSettings, core::SleepPolicy::kMenu, "S5");
    SpyScreen s6(core::AppId::kTransfer, core::SleepPolicy::kTransfer, "S6");

    rt.registerApp({core::AppId::kLauncher, "S0", nullptr, core::kCapNone, false, &s0});
    rt.registerApp({core::AppId::kFiles, "S1", nullptr, core::kCapNone, true, &s1});
    rt.registerApp({core::AppId::kReader, "S2", nullptr, core::kCapNone, true, &s2});
    rt.registerApp({core::AppId::kClock, "S3", nullptr, core::kCapNone, true, &s3});
    rt.registerApp({core::AppId::kWeather, "S4", nullptr, core::kCapNone, true, &s4});
    rt.registerApp({core::AppId::kSettings, "S5", nullptr, core::kCapNone, true, &s5});
    rt.registerApp({core::AppId::kTransfer, "S6", nullptr, core::kCapWifi, true, &s6});

    rt.start({0, 0, 296, 128}, 100u);
    const uint32_t oldGen = rt.activeScreenGeneration();

    // Push up to kMaxStackDepth (6), then 7th push must fail safely without corrupting stack
    rt.commands().push(core::Command::pushApp(core::AppId::kFiles));
    rt.commands().push(core::Command::pushApp(core::AppId::kReader));
    rt.commands().push(core::Command::pushApp(core::AppId::kClock));
    rt.commands().push(core::Command::pushApp(core::AppId::kWeather));
    rt.commands().push(core::Command::pushApp(core::AppId::kSettings));
    rt.processCommands();
    TEST_ASSERT_EQUAL_UINT(runtime::AppRuntime::kMaxStackDepth, rt.stackDepth());
    TEST_ASSERT_EQUAL_PTR(&s5, rt.topScreen());

    // Overflow push fails safely, increments transitionFailures, keeps s5 active
    const uint32_t failsBefore = rt.transitionFailures();
    rt.commands().push(core::Command::pushApp(core::AppId::kTransfer));
    rt.processCommands();
    TEST_ASSERT_EQUAL_UINT(runtime::AppRuntime::kMaxStackDepth, rt.stackDepth());
    TEST_ASSERT_EQUAL_PTR(&s5, rt.topScreen());
    TEST_ASSERT_EQUAL_UINT32(failsBefore + 1u, rt.transitionFailures());

    // Inject stale DialogResultEvent from oldGen -> must be dropped, NOT delivered to s5
    rt.dispatchEvent(core::Event::makeDialogResult(99u, true, 1, oldGen));
    TEST_ASSERT_EQUAL_UINT32(0u, s5.dialogResultCount);
    TEST_ASSERT_EQUAL_UINT32(1u, rt.staleEventsDropped());

    // Replace top screen works cleanly even at max stack depth
    rt.commands().push(core::Command::replaceApp(core::AppId::kTransfer));
    rt.processCommands();
    TEST_ASSERT_EQUAL_PTR(&s6, rt.topScreen());
    TEST_ASSERT_EQUAL_UINT32(1u, s5.exitCount);
    TEST_ASSERT_EQUAL_UINT32(1u, s6.enterCount);

    // Pop down to root; popping root must fail safely and never empty the stack
    rt.commands().push(core::Command::simple(core::CommandType::kGoHome));
    rt.processCommands();
    TEST_ASSERT_EQUAL_UINT(1u, rt.stackDepth());
    rt.commands().push(core::Command::simple(core::CommandType::kPopScreen));
    rt.processCommands();
    TEST_ASSERT_EQUAL_UINT(1u, rt.stackDepth());
    TEST_ASSERT_EQUAL_PTR(&s0, rt.topScreen());
}

void test_storage_failure_during_reader_to_transfer_aborts_cleanly_and_allows_retry() {
    MemBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    const char* book =
        "Chapter 1 Storage Fault Test\n"
        "Page one text repeated to ensure multiple lines and non-zero offsets during reading.\n"
        "More text follows so the reader can advance past offset zero cleanly.\n"
        "Line four text with plenty of words to wrap across narrow 296px display lines.\n"
        "Line five text with plenty of words to wrap across narrow 296px display lines.\n"
        "Line six text with plenty of words to wrap across narrow 296px display lines.\n"
        "Line seven text with plenty of words to wrap across narrow 296px display lines.\n"
        "Line eight text with plenty of words to wrap across narrow 296px display lines.\n"
        "Line nine text with plenty of words to wrap across narrow 296px display lines.\n"
        "Line ten text with plenty of words to wrap across narrow 296px display lines.\n";
    TEST_ASSERT_TRUE(vfs.writeAll("/books/fault.txt", reinterpret_cast<const uint8_t*>(book),
                                  std::strlen(book)));

    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapWifi);
    apps::registerAllApps(rt);

    static gfx::StaticFramebuffer<296, 128> fb;
    gfx::Canvas canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    DummyPanel panel;

    rt.start(canvas.bounds(), 1000u);
    rt.commands().push(core::Command::openBook("/books/fault.txt"));
    rt.processCommands();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::AppId::kReader),
                            static_cast<uint8_t>(rt.topScreen()->appId()));
    rt.render(canvas, font, panel);

    // Advance one page so progress differs from initial offset
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 1200u));
    rt.render(canvas, font, panel);
    auto* rdr = static_cast<apps::ReaderScreen*>(rt.topScreen());
    const uint32_t advancedOffset = rdr->currentOffset();
    TEST_ASSERT_GREATER_THAN_UINT32(0u, advancedOffset);

    // Inject storage write failure -> entering TransferMode MUST abort and keep Reader intact!
    flash.failWrites = true;
    rt.commands().push(core::Command::simple(core::CommandType::kEnterTransfer));
    rt.processCommands();
    TEST_ASSERT_FALSE(rt.state().transferActive);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::AppId::kReader),
                            static_cast<uint8_t>(rt.topScreen()->appId()));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(runtime::ArenaMode::kReader),
                            static_cast<uint8_t>(rt.arena().mode()));
    TEST_ASSERT_EQUAL_UINT32(advancedOffset, rdr->currentOffset());
    TEST_ASSERT_TRUE(rdr->hasPendingUnsavedProgress());

    rt.dispatchEvent(core::Event::makeAction(core::Action::kHome, 1300u));
    TEST_ASSERT_EQUAL_PTR(rdr, rt.topScreen());
    rt.dispatchEvent(core::Event::makeAction(core::Action::kBack, 1400u));
    TEST_ASSERT_EQUAL_PTR(rdr, rt.topScreen());
    TEST_ASSERT_FALSE(rt.prepareForSleep(core::SleepReason::kManual));
    TEST_ASSERT_TRUE(rdr->hasPendingUnsavedProgress());
    TEST_ASSERT_EQUAL_UINT32(advancedOffset, rdr->currentOffset());

    // Recover storage -> retry TransferMode succeeds, persists progress, then Exit restores Reader at same offset!
    flash.failWrites = false;
    rt.commands().push(core::Command::simple(core::CommandType::kEnterTransfer));
    rt.processCommands();
    TEST_ASSERT_TRUE(rt.state().transferActive);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::AppId::kTransfer),
                            static_cast<uint8_t>(rt.topScreen()->appId()));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(runtime::ArenaMode::kTransfer),
                            static_cast<uint8_t>(rt.arena().mode()));

    rt.commands().push(core::Command::simple(core::CommandType::kExitTransfer));
    rt.processCommands();
    TEST_ASSERT_FALSE(rt.state().transferActive);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::AppId::kReader),
                            static_cast<uint8_t>(rt.topScreen()->appId()));
    TEST_ASSERT_EQUAL_UINT32(advancedOffset, rdr->currentOffset());
}

void test_cooperative_tasks_budget_cancel_error_and_panel_busy_deferral() {
    class CountingTask final : public core::ICooperativeTask {
    public:
        uint32_t done = 0;
        uint32_t total = 10;
        bool failOnStep = false;
        bool cancelled = false;

        const char* name() const override { return "counting"; }
        core::Status step(const core::TaskBudget& budget, core::TaskProgress& outProgress) override {
            if (failOnStep) return core::Status::Fail(core::ErrorCode::kIoError);
            const uint32_t inc = budget.maxUnits > 0u ? (budget.maxUnits < 3u ? budget.maxUnits : 3u) : 1u;
            done = (done + inc < total) ? (done + inc) : total;
            outProgress = {done, total};
            return core::Status::Ok();
        }
        bool isDone() const override { return cancelled || done >= total; }
        void cancel() override { cancelled = true; }
    };

    class BusyPanel final : public core::IPanel {
    public:
        bool busy = true;
        uint32_t flushes = 0;
        bool init() override { return true; }
        bool flush(const uint8_t*, uint16_t, uint16_t, bool, core::RefreshMode, core::Rect) override {
            ++flushes;
            return true;
        }
        bool isBusy() const override { return busy; }
        bool pollComplete() override { return !busy; }
        void setInverted(bool) override {}
        void powerOff() override {}
        core::Status hibernate() override { return core::Status::Ok(); }
    };

    vfs::MountTable vfs;
    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapNone);
    SpyScreen launcher(core::AppId::kLauncher, core::SleepPolicy::kMenu, "Home");
    SpyScreen files(core::AppId::kFiles, core::SleepPolicy::kFiles, "Files");
    rt.registerApp({core::AppId::kLauncher, "Home", nullptr, core::kCapNone, false, &launcher});
    rt.registerApp({core::AppId::kFiles, "Files", nullptr, core::kCapNone, true, &files});
    rt.start({0, 0, 296, 128}, 1000u);

    // 1. Panel busy defers commit without losing pending damage or corrupting framebuffer
    static gfx::StaticFramebuffer<296, 128> fb;
    gfx::Canvas canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    BusyPanel busyPanel;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kNone),
                            static_cast<uint8_t>(rt.render(canvas, font, busyPanel)));
    TEST_ASSERT_EQUAL_UINT32(0u, busyPanel.flushes);
    TEST_ASSERT_TRUE(rt.compositor().hasDamage());

    busyPanel.busy = false;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kFullClean),
                            static_cast<uint8_t>(rt.render(canvas, font, busyPanel)));
    TEST_ASSERT_EQUAL_UINT32(1u, busyPanel.flushes);

    // 2. Cooperative task runs incrementally across ticks and keeps CPU out of low-power while active
    CountingTask task;
    TEST_ASSERT_TRUE(rt.tasks().schedule(&task, rt.activeScreenGeneration()));
    TEST_ASSERT_TRUE(rt.tasks().hasPendingWork());
    const auto planBusy = rt.computePowerPlan(5000u, false);
    TEST_ASSERT_FALSE(planBusy.cpuLowPower);

    rt.tick(1100u);
    TEST_ASSERT_EQUAL_UINT32(3u, task.done);
    TEST_ASSERT_TRUE(rt.tasks().hasPendingWork());
    rt.tick(1200u);
    rt.tick(1300u);
    rt.tick(1400u);
    TEST_ASSERT_EQUAL_UINT32(10u, task.done);
    TEST_ASSERT_FALSE(rt.tasks().hasPendingWork());
    const auto planIdle = rt.computePowerPlan(5000u, false);
    TEST_ASSERT_TRUE(planIdle.cpuLowPower);

    // 3. Task bound to a screen generation is cancelled automatically when screen transitions
    CountingTask cancelTask;
    cancelTask.total = 100;
    TEST_ASSERT_TRUE(rt.tasks().schedule(&cancelTask, rt.activeScreenGeneration()));
    rt.commands().push(core::Command::pushApp(core::AppId::kFiles));
    rt.processCommands();
    TEST_ASSERT_TRUE(cancelTask.cancelled);
    TEST_ASSERT_FALSE(rt.tasks().hasPendingWork());

    // 4. Failing cooperative task propagates error to AppRuntime and cleans up its slot
    CountingTask errTask;
    errTask.failOnStep = true;
    TEST_ASSERT_TRUE(rt.tasks().schedule(&errTask, rt.activeScreenGeneration()));
    rt.tick(1600u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::ErrorCode::kIoError),
                            static_cast<uint8_t>(rt.lastError().code));
    TEST_ASSERT_TRUE(errTask.cancelled);
    TEST_ASSERT_FALSE(rt.tasks().hasPendingWork());
}

void test_power_state_machine_deep_sleep_wake_recovery_and_diagnostics() {
    MemBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));

    const char* book =
        "Chapter 1 Deep Sleep Wake Test\n"
        "Line two text for verifying zero-RAM-retention recovery across ESP8266 deep sleep.\n"
        "Line three text for pagination across narrow 296x128 e-paper viewport.\n"
        "Line four text for pagination across narrow 296x128 e-paper viewport.\n"
        "Line five text for pagination across narrow 296x128 e-paper viewport.\n"
        "Line six text for pagination across narrow 296x128 e-paper viewport.\n"
        "Line seven text for pagination across narrow 296x128 e-paper viewport.\n"
        "Line eight text for pagination across narrow 296x128 e-paper viewport.\n";
    TEST_ASSERT_TRUE(vfs.writeAll("/books/sleep.txt", reinterpret_cast<const uint8_t*>(book),
                                  std::strlen(book)));

    static gfx::StaticFramebuffer<296, 128> fb;
    gfx::Canvas canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    DummyPanel panel;

    uint32_t savedOffset = 0u;
    {
        runtime::AppRuntime rt1;
        rt1.init(&vfs, core::kCapWifi);
        rt1.setResetReason(services::ResetReason::kPowerOn);
        apps::registerAllApps(rt1);
        rt1.config().startupScreen = static_cast<uint8_t>(services::StartupScreen::kReader);
        rt1.commands().push(core::Command::simple(core::CommandType::kSaveConfig));
        rt1.processCommands();

        rt1.start(canvas.bounds(), 1000u);
        rt1.commands().push(core::Command::openBook("/books/sleep.txt"));
        rt1.processCommands();
        rt1.render(canvas, font, panel);
        rt1.dispatchEvent(core::Event::makeAction(core::Action::kNext, 1200u));
        rt1.render(canvas, font, panel);
        savedOffset = static_cast<apps::ReaderScreen*>(rt1.topScreen())->currentOffset();
        TEST_ASSERT_GREATER_THAN_UINT32(0u, savedOffset);

        // Diagnostics snapshot exposes reset reason, build version, and refresh stats
        const auto diag = rt1.diagnosticsSnapshot("2.0.0-test");
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::ResetReason::kPowerOn),
                                static_cast<uint8_t>(diag.resetReason));
        TEST_ASSERT_EQUAL_STRING("2.0.0-test", diag.buildVersion);
        TEST_ASSERT_GREATER_THAN_UINT32(0u, diag.fullRefreshes);

        // Enter deep sleep: persists progress, cancels tasks, releases WorkArena, moves to kDeepSleep
        TEST_ASSERT_TRUE(rt1.prepareForSleep(core::SleepReason::kManual));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::PowerState::kDeepSleep),
                                static_cast<uint8_t>(rt1.powerState()));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(runtime::ArenaMode::kNone),
                                static_cast<uint8_t>(rt1.arena().mode()));
    }

    // Simulate deep-sleep wake on ESP8266: brand-new zeroed AppRuntime (ZERO ordinary RAM retained!)
    {
        runtime::AppRuntime rt2;
        rt2.init(&vfs, core::kCapWifi);
        rt2.setResetReason(services::ResetReason::kDeepSleepWake);
        apps::registerAllApps(rt2);
        rt2.start(canvas.bounds(), 100u);
        rt2.render(canvas, font, panel);

        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::ResetReason::kDeepSleepWake),
                                static_cast<uint8_t>(rt2.resetReason()));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::AppId::kReader),
                                static_cast<uint8_t>(rt2.topScreen()->appId()));
        TEST_ASSERT_EQUAL_UINT32(savedOffset,
                                 static_cast<apps::ReaderScreen*>(rt2.topScreen())->currentOffset());
    }
}

void test_failed_standby_restores_reader_and_allows_retry() {
    MemBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    uint8_t data[1800];
    std::memset(data, 'a', sizeof(data));
    TEST_ASSERT_TRUE(vfs.writeAll("/books/retry.txt", data, sizeof(data)));

    struct Probe { bool clear = false; bool ready = false; } probe;
    runtime::RuntimeHooks hooks{};
    hooks.userData = &probe;
    hooks.onSleep = [](void* user, core::SleepReason, bool clear) {
        auto& p = *static_cast<Probe*>(user);
        p.clear = clear;
        return p.ready ? core::Status::Ok() : core::Status::Fail(core::ErrorCode::kTimeout);
    };
    runtime::AppRuntime rt{};
    rt.init(&vfs, core::kCapWifi, hooks);
    apps::registerAllApps(rt);
    static gfx::StaticFramebuffer<296, 128> fb;
    auto canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    DummyPanel panel;
    rt.start(canvas.bounds(), 1000u);
    rt.commands().push(core::Command::openBook("/books/retry.txt"));
    rt.processCommands();
    rt.render(canvas, font, panel);
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 1200u));
    auto* reader = static_cast<apps::ReaderScreen*>(rt.topScreen());
    const auto offset = reader->currentOffset();
    TEST_ASSERT_GREATER_THAN_UINT32(0, offset);
    flash.failWrites = true;
    const core::Action sleep[] = {core::Action::kConfirm, core::Action::kPrev,
                                  core::Action::kPrev, core::Action::kConfirm};
    for (const auto action : sleep) rt.dispatchEvent(core::Event::makeAction(action, 1250u));
    TEST_ASSERT_FALSE(rt.sleepRequested());
    TEST_ASSERT_TRUE(reader->hasPendingUnsavedProgress());
    TEST_ASSERT_EQUAL_UINT32(offset, reader->currentOffset());
    TEST_ASSERT_NOT_NULL(rt.arena().reader());
    TEST_ASSERT_TRUE(rt.lastError().code == core::ErrorCode::kIoError);
    flash.failWrites = false;
    for (bool transfer : {false, true}) {
        if (transfer) {
            rt.commands().push(core::Command::simple(core::CommandType::kEnterTransfer));
            rt.processCommands();
            TEST_ASSERT_TRUE(rt.state().transferActive);
        }
        const auto gen = rt.activeScreenGeneration();
        TEST_ASSERT_FALSE(rt.prepareForSleep(core::SleepReason::kManual));
        TEST_ASSERT_FALSE(rt.sleepRequested());
        TEST_ASSERT_FALSE(rt.state().transferActive);
        TEST_ASSERT_TRUE(rt.powerState() == services::PowerState::kActive);
        TEST_ASSERT_TRUE(rt.lastError().code == core::ErrorCode::kTimeout);
        TEST_ASSERT_NOT_EQUAL_UINT32(gen, rt.activeScreenGeneration());
        TEST_ASSERT_EQUAL_PTR(reader, rt.topScreen());
        TEST_ASSERT_NOT_NULL(rt.arena().reader());
        TEST_ASSERT_TRUE(rt.render(canvas, font, panel) == core::RefreshMode::kFullClean);
        TEST_ASSERT_EQUAL_UINT32(offset, reader->currentOffset());
    }
    rt.commands().push(core::Command::simple(core::CommandType::kStorageClear));
    rt.processCommands();
    TEST_ASSERT_TRUE(probe.clear);
    TEST_ASSERT_FALSE(rt.sleepRequested());
    probe.ready = true;
    for (const auto action : sleep) rt.dispatchEvent(core::Event::makeAction(action, 1500u));
    TEST_ASSERT_TRUE(rt.requestedSleepReason() == core::SleepReason::kManual);
    TEST_ASSERT_FALSE(probe.clear);
    TEST_ASSERT_TRUE(rt.sleepRequested());
}

void test_random_navigation_and_repeated_turns() {
    MemBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    uint8_t data[1800];
    std::memset(data, 'x', sizeof(data));
    TEST_ASSERT_TRUE(vfs.writeAll("/books/load.txt", data, sizeof(data)));
    runtime::AppRuntime rt{};
    rt.init(&vfs, core::kCapWifi);
    apps::registerAllApps(rt);
    static gfx::StaticFramebuffer<296, 128> fb;
    gfx::Canvas canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    DummyPanel panel;
    uint32_t now = 1000;
    rt.start(canvas.bounds(), now);
    rt.commands().push(core::Command::openBook("/books/load.txt"));
    rt.processCommands();
    rt.render(canvas, font, panel);
    auto* reader = static_cast<apps::ReaderScreen*>(rt.topScreen());
    for (unsigned i = 0; i < 1000; ++i) {
        const bool forward = i % 2 == 0;
        rt.dispatchEvent(core::Event::makeAction(forward ? core::Action::kNext : core::Action::kPrev, ++now));
        rt.render(canvas, font, panel);
        TEST_ASSERT_EQUAL(forward, reader->currentOffset() != 0u);
    }
    for (unsigned i = 0; i < 4; ++i) {
        rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, ++now));
        rt.render(canvas, font, panel);
    }
    const uint32_t saved = reader->currentOffset();
    TEST_ASSERT_GREATER_THAN_UINT32(0, saved);
    rt.dispatchEvent(core::Event::makeAction(core::Action::kHome, ++now));
    // Warm reopen reloads persisted PageIndex from /var/cache/idx/ immediately.
    rt.commands().push(core::Command::openBook("/books/load.txt"));
    rt.processCommands();
    rt.render(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT32(saved, reader->currentOffset());
    TEST_ASSERT_TRUE(rt.arena().reader()->pageIndex.loadedFromCache());
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(4u, rt.arena().reader()->pageIndex.indexedPages());

    // Cold reopen after clearing /var/cache/idx/ rebuilds at most one page per tick.
    rt.dispatchEvent(core::Event::makeAction(core::Action::kHome, ++now));
    TEST_ASSERT_GREATER_THAN_UINT(0u, vfs.clearDirectoryFiles(vfs::kPageIndexDir));
    rt.commands().push(core::Command::openBook("/books/load.txt"));
    rt.processCommands();
    rt.render(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT32(saved, reader->currentOffset());
    auto& index = rt.arena().reader()->pageIndex;
    TEST_ASSERT_FALSE(index.loadedFromCache());
    TEST_ASSERT_EQUAL_UINT32(0, index.indexedPages());
    for (unsigned i = 0; i < 6; ++i) {
        const auto before = index.indexedPages();
        rt.tick(++now);
        rt.render(canvas, font, panel);
        TEST_ASSERT_TRUE(index.indexedPages() <= before + 1);
    }
    rt.dispatchEvent(core::Event::makeAction(core::Action::kPrev, ++now));
    rt.render(canvas, font, panel);
    TEST_ASSERT_LESS_THAN_UINT32(saved, reader->currentOffset());

    constexpr core::Action keys[] = {core::Action::kNext, core::Action::kPrev,
        core::Action::kConfirm, core::Action::kBack, core::Action::kHome};
    uint32_t seed = 42;
    for (unsigned i = 0; i < 10000; ++i) {
        seed = seed * 1664525u + 1013904223u;
        if (i % 64 == 0) {
            rt.commands().push(core::Command::openBook("/books/load.txt"));
            rt.processCommands();
        }
        now += 30;
        rt.dispatchEvent(core::Event::makeAction(keys[(seed >> 16) % 5], now));
        rt.tick(now);
        rt.render(canvas, font, panel);
        TEST_ASSERT_NOT_NULL(rt.topScreen());
        TEST_ASSERT_TRUE(rt.stackDepth() <= runtime::AppRuntime::kMaxStackDepth);
        TEST_ASSERT_TRUE(rt.commands().empty());
        if (rt.arena().hasOwner()) TEST_ASSERT_TRUE(rt.arena().owner() == rt.topScreen()->appId());
    }
    TEST_ASSERT_TRUE(rt.arena().peakBytes() <= rt.arena().capacityBytes());
    TEST_ASSERT_TRUE(rt.commands().peak() > 0);
    TEST_ASSERT_EQUAL_UINT32(0, rt.commands().overflowCount());
}

void test_transfer_mode_sd_read_only_toggle_and_reader_page_index_cache() {
    MemBackend flash;
    MemBackend sd;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    TEST_ASSERT_TRUE(vfs.mount("/mnt/mmcblk0p1", &sd, true));

    const char* book =
        "Chapter 1 SD Cache Test\n"
        "Page one content stored on read-only MicroSD with multiple lines for pagination.\n"
        "Line three content to fill the first 296x128 e-paper screen completely.\n"
        "Line four content to fill the first 296x128 e-paper screen completely.\n"
        "Line five content to fill the first 296x128 e-paper screen completely.\n"
        "Line six content to spill cleanly onto page two for resume and cache checks.\n"
        "Line seven content on page two confirming offset persistence and backward turn.\n"
        "Line eight content on page two confirming offset persistence and backward turn.\n";
    TEST_ASSERT_TRUE(sd.writeAll("/books/sd_novel.txt", reinterpret_cast<const uint8_t*>(book),
                                 std::strlen(book)));

    runtime::AppRuntime rt{};
    rt.init(&vfs, core::kCapWifi | core::kCapSd);
    apps::registerAllApps(rt);

    static gfx::StaticFramebuffer<296, 128> fb;
    gfx::Canvas canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    DummyPanel panel;

    rt.start(canvas.bounds(), 1000u);
    TEST_ASSERT_TRUE(vfs.isReadOnly("/mnt/mmcblk0p1"));
    TEST_ASSERT_NULL(vfs.openWriteStream("/mnt/mmcblk0p1/books/blocked.txt"));

    // Read SD book and advance one page while SD stays strictly read-only.
    rt.commands().push(core::Command::openBook("/mnt/mmcblk0p1/books/sd_novel.txt"));
    rt.processCommands();
    rt.render(canvas, font, panel);
    rt.dispatchEvent(core::Event::makeAction(core::Action::kNext, 1200u));
    rt.render(canvas, font, panel);
    auto* rdr = static_cast<apps::ReaderScreen*>(rt.topScreen());
    const uint32_t page2Offset = rdr->currentOffset();
    TEST_ASSERT_GREATER_THAN_UINT32(0u, page2Offset);
    TEST_ASSERT_TRUE(vfs.isReadOnly("/mnt/mmcblk0p1"));

    // Entering Transfer via pushApp(kTransfer) (as Launcher does) activates TransferMode & unlocks SD writes.
    rt.commands().push(core::Command::pushApp(core::AppId::kTransfer));
    rt.processCommands();
    TEST_ASSERT_TRUE(rt.state().transferActive);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::PowerState::kTransfer),
                            static_cast<uint8_t>(rt.powerState()));
    TEST_ASSERT_FALSE(vfs.isReadOnly("/mnt/mmcblk0p1"));

    core::IStreamWriter* writer = vfs.openWriteStream("/mnt/mmcblk0p1/books/uploaded.txt");
    TEST_ASSERT_NOT_NULL(writer);
    const char* chunk1 = "Hello ";
    const char* chunk2 = "SD Transfer!";
    TEST_ASSERT_TRUE(writer->write(reinterpret_cast<const uint8_t*>(chunk1), std::strlen(chunk1)));
    TEST_ASSERT_TRUE(writer->write(reinterpret_cast<const uint8_t*>(chunk2), std::strlen(chunk2)));
    TEST_ASSERT_TRUE(writer->commit());
    TEST_ASSERT_TRUE(vfs.exists("/mnt/mmcblk0p1/books/uploaded.txt"));

    // Exiting TransferMode immediately restores SD read-only and reloads cached PageIndex from /var/cache/idx/.
    rt.commands().push(core::Command::simple(core::CommandType::kExitTransfer));
    rt.processCommands();
    TEST_ASSERT_FALSE(rt.state().transferActive);
    TEST_ASSERT_TRUE(vfs.isReadOnly("/mnt/mmcblk0p1"));
    TEST_ASSERT_NULL(vfs.openWriteStream("/mnt/mmcblk0p1/books/blocked_after.txt"));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::AppId::kReader),
                            static_cast<uint8_t>(rt.topScreen()->appId()));
    rt.render(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT32(page2Offset, rdr->currentOffset());
    TEST_ASSERT_TRUE(rt.arena().reader()->pageIndex.loadedFromCache());

    // Instant backward turn uses the reloaded cache without ticking.
    rt.dispatchEvent(core::Event::makeAction(core::Action::kPrev, 1500u));
    rt.render(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT32(0u, rdr->currentOffset());

    // Deep sleep from TransferMode also re-locks SD read-only.
    rt.commands().push(core::Command::simple(core::CommandType::kEnterTransfer));
    rt.processCommands();
    TEST_ASSERT_FALSE(vfs.isReadOnly("/mnt/mmcblk0p1"));
    TEST_ASSERT_TRUE(rt.prepareForSleep(core::SleepReason::kManual));
    TEST_ASSERT_TRUE(vfs.isReadOnly("/mnt/mmcblk0p1"));
}

void test_last_app_debounce_sleep_retry_and_cold_boot() {
    MemBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    constexpr core::Rect vp{0, 0, 296, 128};
    using core::AppId;
    {
        runtime::AppRuntime rt;
        rt.init(&vfs, core::kCapWifi);
        apps::registerAllApps(rt);
        rt.config().startupScreen = static_cast<uint8_t>(services::StartupScreen::kLast);
        rt.config().autoTurnIntervalSeconds = 25;
        rt.start(vp, 1000);
        rt.commands().push(core::Command::pushApp(AppId::kClock));
        rt.processCommands();
        rt.tick(5999);
        TEST_ASSERT_EQUAL_UINT8(0, rt.config().lastApp);
        rt.tick(6000);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(AppId::kClock), rt.config().lastApp);
    }
    {
        runtime::AppRuntime rt;
        rt.init(&vfs, core::kCapWifi);
        apps::registerAllApps(rt);
        rt.start(vp, 1000);
        TEST_ASSERT_TRUE(rt.topScreen()->appId() == AppId::kClock);
        TEST_ASSERT_EQUAL_UINT16(25, rt.autoTurn().intervalSeconds());
        rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 1100));
        TEST_ASSERT_TRUE(rt.topScreen()->appId() == AppId::kWeather);
        flash.failWrites = true;
        TEST_ASSERT_FALSE(rt.prepareForSleep(core::SleepReason::kManual));
        TEST_ASSERT_FALSE(rt.sleepRequested());
        TEST_ASSERT_TRUE(rt.topScreen()->appId() == AppId::kWeather);
        flash.failWrites = false;
        TEST_ASSERT_TRUE(rt.prepareForSleep(core::SleepReason::kManual));
    }
    {
        runtime::AppRuntime rt;
        rt.init(&vfs, core::kCapWifi);
        apps::registerAllApps(rt);
        rt.start(vp, 0);
        TEST_ASSERT_TRUE(rt.topScreen()->appId() == AppId::kWeather);
        rt.commands().push(core::Command::pushApp(AppId::kTransfer));
        rt.processCommands();
        TEST_ASSERT_TRUE(rt.prepareForSleep(core::SleepReason::kManual));
        services::Config loaded{};
        TEST_ASSERT_TRUE(services::ConfigStore::load(vfs, loaded));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(AppId::kWeather), loaded.lastApp);
    }
    for (auto id : {AppId::kTransfer, AppId::kReader}) {
        runtime::AppRuntime rt;
        rt.init(&vfs, core::kCapWifi);
        rt.config().lastApp = static_cast<uint8_t>(id);
        std::snprintf(rt.config().lastBookPath, sizeof(rt.config().lastBookPath), "/books/missing.txt");
        apps::registerAllApps(rt);
        rt.start(vp, 0);
        TEST_ASSERT_TRUE(rt.topScreen()->appId() == AppId::kLauncher);
        TEST_ASSERT_FALSE(rt.state().transferActive);
    }
}

template <uint16_t W, uint16_t H>
static void verify_network_badges() {
    MemBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapWifi);
    apps::registerAllApps(rt);
    static gfx::StaticFramebuffer<W,H> fb, prior;
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    DummyPanel panel;
    auto canvas = fb.makeCanvas();
    rt.start(canvas.bounds(), 1000);
    rt.commands().push(core::Command::pushApp(core::AppId::kTransfer));
    rt.processCommands();
    auto* ws = rt.arena().transfer();
    TEST_ASSERT_NOT_NULL(ws);
    ws->active = true;
    ws->staConnecting = true;
    ws->isApMode = false;
    auto& state = rt.mutableState();
    state.sdMounted = state.batteryValid = state.timeValid = true;
    state.batteryPct = 100;
    rt.config().clock12HourEnabled = true;
    rt.tick(1050);
    rt.render(canvas, font, panel);
    for (int phase = 0; phase < 8; ++phase) {
        prior = fb;
        ws->staConnecting = false;
        ws->isApMode = phase != 0;
        rt.config().systemBarNetworkEnabled = phase < 2;
        if (phase == 3) state.sdMounted = false;
        if (phase == 4) state.timeValid = false;
        if (phase == 5) rt.config().systemBarBatteryEnabled = false;
        if (phase == 6) state.sdMounted = state.timeValid = true;
        if (phase == 7) rt.config().systemBarClockEnabled = rt.config().systemBarSdEnabled = false;
        if (phase < 2) rt.compositor().invalidate(rt.compositor().contentRect());
        rt.tick(1100 + phase * 10);
        rt.render(canvas, font, panel);
        const auto bytes = (W / 8) * compositor::SystemBar::heightFor(canvas.bounds());
        TEST_ASSERT_TRUE(std::memcmp(prior.bytes, fb.bytes, bytes) != 0);
        prior = fb;
        rt.compositor().invalidateFull(false);
        rt.render(canvas, font, panel);
        TEST_ASSERT_EQUAL_MEMORY(prior.bytes, fb.bytes, sizeof(fb.bytes));
    }
    rt.config().invertDisplayEnabled = true;
    TEST_ASSERT_TRUE(rt.render(canvas, font, panel) == core::RefreshMode::kFullClean);
    TEST_ASSERT_TRUE(panel.inverted);
    TEST_ASSERT_TRUE(rt.render(canvas, font, panel) == core::RefreshMode::kNone);
    rt.dispatchEvent(core::Event::makeAction(core::Action::kBack, 1250));
}

void test_network_badges_and_polarity_redraw() {
    verify_network_badges<296,128>();
    verify_network_badges<400,300>();
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_last_app_debounce_sleep_retry_and_cold_boot);
    RUN_TEST(test_network_badges_and_polarity_redraw);
    RUN_TEST(test_runtime_screen_stack_work_arena_and_idle_sleep);
    RUN_TEST(test_runtime_without_vfs_does_not_start_or_process_screen_commands);
    RUN_TEST(test_runtime_overlay_routes_dialog_result_to_top_screen);
    RUN_TEST(test_runtime_resource_budget_and_telemetry);
    RUN_TEST(test_lifecycle_roundtrips_overlay_preservation_and_module_hooks);
    RUN_TEST(test_work_arena_generation_handles_stale_events_and_stack_limits);
    RUN_TEST(test_storage_failure_during_reader_to_transfer_aborts_cleanly_and_allows_retry);
    RUN_TEST(test_cooperative_tasks_budget_cancel_error_and_panel_busy_deferral);
    RUN_TEST(test_failed_standby_restores_reader_and_allows_retry);
    RUN_TEST(test_random_navigation_and_repeated_turns);
    RUN_TEST(test_power_state_machine_deep_sleep_wake_recovery_and_diagnostics);
    RUN_TEST(test_transfer_mode_sd_read_only_toggle_and_reader_page_index_cache);
    return UNITY_END();
}

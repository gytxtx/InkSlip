#include <unity.h>

#include "app_runtime.h"
#include "canvas.h"
#include "emergency_font.h"
#include "font_renderer.h"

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
    void hibernate() override {}
    uint32_t flushes = 0;
    core::RefreshMode lastMode = core::RefreshMode::kNone;
    bool inverted = false;
};

class StubScreen final : public runtime::IScreen {
public:
    StubScreen(core::AppId id, core::SleepPolicy policy, const char* title)
        : id_(id), policy_(policy), title_(title) {}

    core::AppId appId() const override { return id_; }
    core::SleepPolicy sleepPolicy() const override { return policy_; }
    const char* barTitle() const override { return title_; }

    void onEnter(runtime::ScreenContext& ctx) override {
        ++enterCount;
        if (id_ == core::AppId::kReader) (void)ctx.arena.acquireReader();
        if (id_ == core::AppId::kTransfer) (void)ctx.arena.acquireTransfer();
    }
    void onExit(runtime::ScreenContext& ctx) override {
        ++exitCount;
        if (id_ == core::AppId::kReader) ctx.arena.release();
    }
    void onEvent(const core::Event& ev, runtime::ScreenContext& ctx) override {
        if (ev.type == core::EventType::kAction && ev.data.action == core::Action::kConfirm) {
            if (id_ == core::AppId::kLauncher) {
                ctx.commands.push(core::Command::pushApp(core::AppId::kReader));
            }
        } else if (ev.type == core::EventType::kAction && ev.data.action == core::Action::kBack) {
            ctx.commands.push(core::Command::simple(core::CommandType::kPopScreen));
        } else if (ev.type == core::EventType::kDialogResult) {
            lastDialogAccepted = ev.data.dialog.accepted;
            lastDialogId = ev.data.dialog.requestId;
        }
    }
    void render(gfx::Canvas& canvas, const gfx::FontRenderer&, core::Rect viewport, core::Rect) override {
        canvas.drawRect(viewport.inset(2), true);
    }

    uint32_t enterCount = 0;
    uint32_t exitCount = 0;
    bool lastDialogAccepted = false;
    uint16_t lastDialogId = 0;

private:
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

    StubScreen launcher(core::AppId::kLauncher, core::SleepPolicy::kMenu, "Launcher");
    StubScreen reader(core::AppId::kReader, core::SleepPolicy::kReader, "Reader");
    StubScreen transfer(core::AppId::kTransfer, core::SleepPolicy::kTransfer, "Transfer");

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

    // Confirm on Launcher -> pushes Reader and activates Reader WorkArena
    rt.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, 1200u));
    TEST_ASSERT_EQUAL_PTR(&reader, rt.topScreen());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(runtime::ArenaMode::kReader),
                            static_cast<uint8_t>(rt.arena().mode()));

    // Enter TransferMode via Command -> releases Reader workspace & acquires Transfer workspace
    rt.commands().push(core::Command::simple(core::CommandType::kEnterTransfer));
    rt.processCommands();
    TEST_ASSERT_EQUAL_PTR(&transfer, rt.topScreen());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(runtime::ArenaMode::kTransfer),
                            static_cast<uint8_t>(rt.arena().mode()));

    // Home shortcut while in TransferMode exits transfer back to Launcher
    rt.dispatchEvent(core::Event::makeAction(core::Action::kHome, 2000u));
    TEST_ASSERT_EQUAL_PTR(&launcher, rt.topScreen());
    TEST_ASSERT_FALSE(rt.state().transferActive);

    // Idle timeout on Launcher (menu policy caps 10 min -> 3 min = 180,000 ms)
    rt.tick(2000u + 180000u);
    TEST_ASSERT_TRUE(rt.sleepRequested());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::SleepReason::kIdleTimeout),
                            static_cast<uint8_t>(rt.requestedSleepReason()));
}

void test_runtime_overlay_routes_dialog_result_to_top_screen() {
    vfs::MountTable vfs;
    runtime::AppRuntime rt;
    rt.init(&vfs, core::kCapNone);

    StubScreen launcher(core::AppId::kLauncher, core::SleepPolicy::kMenu, "Launcher");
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

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_runtime_screen_stack_work_arena_and_idle_sleep);
    RUN_TEST(test_runtime_overlay_routes_dialog_result_to_top_screen);
    return UNITY_END();
}

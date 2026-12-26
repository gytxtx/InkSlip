#include <unity.h>

#include <cstdio>
#include <cstring>
#include "canvas.h"
#include "compositor.h"
#include "emergency_font.h"
#include "font_renderer.h"
#include "icons.h"
#include "overlay_slot.h"
#include "widgets.h"

namespace {

class SpyPanel final : public core::IPanel {
public:
    bool init() override { return true; }
    bool flush(const uint8_t* /*fb*/, uint16_t /*w*/, uint16_t /*h*/, bool /*portrait*/,
               core::RefreshMode mode, core::Rect dirty) override {
        if (failNextFlush) {
            failNextFlush = false;
            return false;
        }
        ++flushCount;
        lastMode = mode;
        lastDirty = dirty;
        return true;
    }
    void setInverted(bool inv) override { inverted = inv; }
    void powerOff() override {}
    core::Status hibernate() override { return core::Status::Ok(); }

    bool failNextFlush = false;
    uint32_t flushCount = 0;
    core::RefreshMode lastMode = core::RefreshMode::kNone;
    core::Rect lastDirty{};
    bool inverted = false;
};

// Simple solid-pattern Screen layer that counts render calls and records last damage rect.
class PatternScreen final : public compositor::ILayer {
public:
    core::Rect bounds(core::Rect viewport) const override { return viewport; }
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& /*font*/,
                core::Rect viewport, core::Rect damage) override {
        ++renderCount;
        lastDamage = damage;
        // Draw a deterministic checkerboard border inside content area so we can verify recovery
        canvas.fillRect({0, 16, viewport.w, static_cast<int16_t>(viewport.h - 16)}, false);
        canvas.drawRect({4, 20, static_cast<int16_t>(viewport.w - 8),
                         static_cast<int16_t>(viewport.h - 24)}, true);
        // Solid black marker at center of screen
        const int16_t cx = static_cast<int16_t>(viewport.w / 2);
        const int16_t cy = static_cast<int16_t>(viewport.h / 2);
        canvas.fillRect({static_cast<int16_t>(cx - 4), static_cast<int16_t>(cy - 4), 8, 8}, true);
    }

    uint32_t renderCount = 0;
    core::Rect lastDamage{};
};

}  // namespace

void setUp() {}
void tearDown() {}

void test_refresh_scheduler_keeps_partial_damage_and_periodic_clean() {
    compositor::RefreshScheduler scheduler;
    const core::Rect viewport{0, 0, 296, 128};

    // Large damage stays in its own aligned partial rect instead of being promoted.
    core::Rect large{0, 0, 224, 128};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kPartialRect),
                            static_cast<uint8_t>(scheduler.plan(large, viewport, false)));
    TEST_ASSERT_EQUAL_INT16(224, large.w);
    TEST_ASSERT_EQUAL_INT16(128, large.h);

    core::Rect full = viewport;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kPartialRect),
                            static_cast<uint8_t>(scheduler.plan(full, viewport, false)));
    TEST_ASSERT_EQUAL_INT16(0, full.y);
    TEST_ASSERT_EQUAL_INT16(128, full.h);

    // Explicit force clean still expands to viewport and resets periodic count.
    core::Rect forced{0, 0, 64, 16};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kFullClean),
                            static_cast<uint8_t>(scheduler.plan(forced, viewport, true)));
    TEST_ASSERT_EQUAL_INT16(296, forced.w);
    TEST_ASSERT_EQUAL_UINT16(0u, scheduler.partialCount());

    // Periodic full clean remains independent of damage size.
    scheduler.resetPartialCount();
    scheduler.setFullCleanInterval(2);
    core::Rect row{0, 32, 296, 16};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kPartialRect),
                            static_cast<uint8_t>(scheduler.plan(row, viewport, false)));
    TEST_ASSERT_EQUAL_UINT16(1u, scheduler.partialCount());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kFullClean),
                            static_cast<uint8_t>(scheduler.plan(row, viewport, false)));
    TEST_ASSERT_EQUAL_UINT16(0u, scheduler.partialCount());
}

void test_compositor_4layer_damage_and_overlay_recovery() {
    static gfx::StaticFramebuffer<296, 128> fb;
    gfx::Canvas canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    SpyPanel panel;
    PatternScreen screen;
    compositor::Compositor comp;
    uikit::OverlaySlot slot;

    comp.setViewport(canvas.bounds());
    comp.setScreen(&screen, true);
    compositor::SystemBarState bar{};
    std::snprintf(bar.title, sizeof(bar.title), "InkSlip");
    std::snprintf(bar.clockText, sizeof(bar.clockText), "21:15");
    bar.battery = compositor::BatteryIndicator::from(true, 88, 4.0f, 0);
    bar.sdMounted = true;
    comp.updateSystemBar(bar);

    // 1. Initial full-clean commit
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kFullClean),
                            static_cast<uint8_t>(comp.commit(canvas, font, panel)));
    TEST_ASSERT_EQUAL_UINT32(1u, panel.flushCount);
    TEST_ASSERT_TRUE(canvas.getPixel(148, 64));  // Center marker rendered by L0 Screen

    // No-op commit when nothing is dirty
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kNone),
                            static_cast<uint8_t>(comp.commit(canvas, font, panel)));
    TEST_ASSERT_EQUAL_UINT32(1u, panel.flushCount);

    // 2. Show ConfirmDialog in L2 OverlaySlot -> partial rect commit covering dialog
    auto* dlg = slot.emplace<uikit::ConfirmDialog>(42u, "Sleep", "Save progress and sleep?",
                                                   "Cancel", "Sleep", true);
    const core::Rect dlgBounds = dlg->bounds(canvas.bounds());
    comp.setOverlay(dlg);
    const core::RefreshMode dlgMode = comp.commit(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kPartialRect),
                            static_cast<uint8_t>(dlgMode));
    TEST_ASSERT_EQUAL_UINT32(2u, panel.flushCount);
    TEST_ASSERT_TRUE(panel.lastDirty.intersects(dlgBounds));
    TEST_ASSERT_EQUAL_INT16(0, panel.lastDirty.x % 8);

    // 3. Dismiss dialog -> Compositor automatically recovers underlying L0 Screen center marker
    core::DialogResultData res{};
    bool dismissed = false;
    TEST_ASSERT_TRUE(dlg->onAction(core::Action::kConfirm, res, dismissed));
    TEST_ASSERT_TRUE(dismissed);
    TEST_ASSERT_TRUE(res.accepted);
    TEST_ASSERT_EQUAL_UINT16(42u, res.requestId);

    comp.setOverlay(nullptr);
    slot.dismiss();
    comp.commit(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT32(3u, panel.flushCount);
    TEST_ASSERT_TRUE(canvas.getPixel(148, 64));  // Underlying center marker restored!

    // 4. L3 Toast auto-expires and restores underlying pixels
    comp.showToast("Saved", 1000u, 1500u);
    comp.commit(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT32(4u, panel.flushCount);
    comp.tick(2000u);  // Not yet expired
    TEST_ASSERT_FALSE(comp.hasDamage());
    comp.tick(2600u);  // Expired -> schedules redraw of toast rect
    TEST_ASSERT_TRUE(comp.hasDamage());
    comp.commit(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT32(5u, panel.flushCount);
}

void test_list_scroll_damage_stays_partial_rect() {
    compositor::RefreshScheduler scheduler;
    scheduler.setPeriodicFullCleanEnabled(false);
    const core::Rect viewport{0, 0, 296, 128};

    core::Rect localDamage{0, 18, 296, 110};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kPartialRect),
                            static_cast<uint8_t>(scheduler.plan(localDamage, viewport, false)));
    TEST_ASSERT_EQUAL_INT16(16, localDamage.y);
    TEST_ASSERT_EQUAL_INT16(112, localDamage.h);

    // Reader TOC scroll unions header + list into full viewport; keep partial waveform.
    core::Rect tocDamage = viewport;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kPartialRect),
                            static_cast<uint8_t>(scheduler.plan(tocDamage, viewport, false)));
}

void test_list_scroll_below_system_bar_keeps_partial_window() {
    static gfx::StaticFramebuffer<296, 128> fb;
    gfx::Canvas canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    SpyPanel panel;
    PatternScreen screen;
    compositor::Compositor comp;

    comp.setViewport(canvas.bounds());
    comp.setSystemBarEnabled(true);
    compositor::SystemBarState bar{};
    std::snprintf(bar.title, sizeof(bar.title), "InkSlip");
    comp.updateSystemBar(bar);
    comp.setScreen(&screen, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kFullClean),
                            static_cast<uint8_t>(comp.commit(canvas, font, panel)));
    TEST_ASSERT_EQUAL_UINT32(1u, comp.fullRefreshCount());

    uikit::ListView list;
    list.configure({0, 18, 296, 110}, 10, 21);
    uikit::FocusDelta delta{};
    for (int i = 0; i < 8 && !delta.scrolled; ++i) {
        delta = list.moveFocus(1);
    }
    TEST_ASSERT_TRUE(delta.changed);
    TEST_ASSERT_TRUE(delta.scrolled);

    comp.invalidate(delta.damage);
    const core::RefreshMode mode = comp.commit(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kPartialRect),
                            static_cast<uint8_t>(mode));
    TEST_ASSERT_EQUAL_INT16(16, panel.lastDirty.y);
    TEST_ASSERT_EQUAL_INT16(112, panel.lastDirty.h);
    TEST_ASSERT_LESS_THAN_INT16(static_cast<int16_t>(canvas.bounds().h), panel.lastDirty.h);
    TEST_ASSERT_EQUAL_UINT32(1u, comp.fullRefreshCount());
    TEST_ASSERT_EQUAL_UINT32(1u, comp.partialRefreshCount());
}

void test_listview_focus_only_damages_two_rows() {
    uikit::ListView list;
    list.configure({0, 16, 296, 100}, 10, 20);  // 5 visible rows
    TEST_ASSERT_EQUAL_UINT16(5u, list.visibleRows());
    TEST_ASSERT_EQUAL_UINT16(0u, list.selected());

    // Moving focus 0 -> 1 without scrolling damages ONLY rows 0 and 1 (height = 40, not 100)
    const auto d1 = list.moveFocus(1);
    TEST_ASSERT_TRUE(d1.changed);
    TEST_ASSERT_FALSE(d1.scrolled);
    TEST_ASSERT_EQUAL_INT16(16, d1.damage.y);
    TEST_ASSERT_EQUAL_INT16(40, d1.damage.h);

    // Jumping past visible window scrolls and damages full list area
    const auto d2 = list.setSelected(7);
    TEST_ASSERT_TRUE(d2.changed);
    TEST_ASSERT_TRUE(d2.scrolled);
    TEST_ASSERT_EQUAL_UINT16(3u, list.scrollTop());
    TEST_ASSERT_EQUAL_INT16(100, d2.damage.h);
}

void test_listview_configure_clamps_scroll_when_count_shrinks() {
    uikit::ListView list;
    const core::Rect area{0, 18, 296, 110};  // 5 visible rows at 21px (296x128 content area)
    list.configure(area, 5, 21);
    TEST_ASSERT_EQUAL_UINT16(5u, list.visibleRows());
    TEST_ASSERT_EQUAL_UINT16(0u, list.scrollTop());

    // Leave an exactly-full list for a long list and scroll down.
    list.configure(area, 30, 21);
    TEST_ASSERT_TRUE(list.setSelected(12).scrolled);
    TEST_ASSERT_GREATER_THAN_UINT16(0u, list.scrollTop());

    // Returning to the exactly-full list must reset scrollTop even when restoring a lower row.
    list.configure(area, 5, 21);
    TEST_ASSERT_EQUAL_UINT16(0u, list.scrollTop());
    const auto restored = list.setSelected(1);
    TEST_ASSERT_TRUE(restored.changed);
    TEST_ASSERT_EQUAL_UINT16(0u, list.scrollTop());
    TEST_ASSERT_EQUAL_INT16(area.y, list.rowRect(0).y);

    // Same when the restored row equals the clamped selection (setSelected is a no-op).
    list.configure(area, 30, 21);
    list.setSelected(20);
    list.configure(area, 5, 21);
    list.setSelected(4);
    TEST_ASSERT_EQUAL_UINT16(0u, list.scrollTop());
    TEST_ASSERT_EQUAL_INT16(static_cast<int16_t>(area.y + 4 * 21), list.rowRect(4).y);

    // Lists shorter than the viewport also never scroll.
    list.configure(area, 30, 21);
    list.setSelected(18);
    list.configure(area, 3, 21);
    list.setSelected(2);
    TEST_ASSERT_EQUAL_UINT16(0u, list.scrollTop());
    TEST_ASSERT_EQUAL_INT16(area.y, list.rowRect(0).y);
}

void test_tilegrid_adapts_to_both_viewports() {
    uikit::TileGrid g29;
    g29.configure({4, 20, 288, 104}, 5);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT16(3u, g29.cols());

    uikit::TileGrid g42;
    g42.configure({8, 24, 384, 268}, 6);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT16(3u, g42.cols());
    TEST_ASSERT_GREATER_OR_EQUAL_UINT16(2u, g42.rows());

    const auto d = g42.moveFocus(1);
    TEST_ASSERT_TRUE(d.changed);
    TEST_ASSERT_FALSE(d.damage.empty());

    // Incomplete trailing row (5 items in a 3-col grid -> 2nd row has 2 items) is centered horizontally.
    uikit::TileGrid five;
    five.configure({10, 36, 380, 200}, 5, 64, 64);
    if (five.cols() > 1u) {
        const core::Rect first = five.tileRect(0);
        const core::Rect row1First = five.tileRect(five.cols());
        const core::Rect lastInRow = five.tileRect(4u);
        const int16_t leftGap = static_cast<int16_t>(row1First.x - 10);
        const int16_t rightGap = static_cast<int16_t>(390 - lastInRow.right());
        TEST_ASSERT_LESS_OR_EQUAL_INT16(1, leftGap > rightGap ? leftGap - rightGap : rightGap - leftGap);
        TEST_ASSERT_GREATER_THAN_INT16(first.x - 10, leftGap);
    }

    // Full rows stay flush with area_.x / area_.right() so the outer grid edges stay aligned.
    uikit::TileGrid six;
    six.configure({10, 36, 380, 200}, 6, 64, 64);
    TEST_ASSERT_EQUAL_INT16(10, six.tileRect(0).x);
    TEST_ASSERT_EQUAL_INT16(390, six.tileRect(six.cols() - 1u).right());
}

void test_listview_chevron_aligns_with_row_right_margin() {
    gfx::StaticFramebuffer<296, 128> fb;
    auto canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    font.setTargetPixelSize(12);
    uikit::ListView list;
    list.configure({0, 18, 296, 110}, 2, 21);

    const core::Rect rr = list.rowRect(0);
    canvas.clear(true);
    const uikit::ListItemView item{"File", nullptr, nullptr, false, true};
    // Draw unfocused row via a render where row 1 is selected.
    list.setSelected(1u);
    list.render(canvas, font, rr, [&](uint16_t) { return item; });

    gfx::StaticFramebuffer<296, 128> expectedFb;
    auto expected = expectedFb.makeCanvas();
    expected.clear(true);
    // padX = 6 on 296px width; chevron's 16x16 bitmap box ends flush at rr.right() - padX.
    expected.drawBitmap1BppProgmem(rr.right() - 6 - 16,
                                   static_cast<int16_t>(rr.y + (rr.h - 16) / 2),
                                   gfx::icons::kChevronRight16, 16, 16, true);
    for (int16_t y = rr.y; y < rr.bottom() - 1; ++y) {
        for (int16_t x = rr.right() - 24; x < rr.right(); ++x) {
            TEST_ASSERT_EQUAL(expected.getPixel(x, y), canvas.getPixel(x, y));
        }
    }
}

void test_standard_dialogs_and_overlay_slot_budget() {
    // ADR-0008: OverlaySlot constant RAM <= 512 B
    TEST_ASSERT_LESS_OR_EQUAL_UINT(512u, uikit::OverlaySlot::kStorageBytes);

    uikit::OverlaySlot slot;
    core::DialogResultData res{};
    bool dismissed = false;

    // ActionSheet
    const char* actions[] = {"Open", "Rename", "Delete"};
    auto* sheet = slot.emplace<uikit::ActionSheet>(10u, "File", actions, 3u, 0u);
    TEST_ASSERT_TRUE(sheet->onAction(core::Action::kNext, res, dismissed));
    TEST_ASSERT_FALSE(dismissed);
    TEST_ASSERT_TRUE(sheet->onAction(core::Action::kConfirm, res, dismissed));
    TEST_ASSERT_TRUE(dismissed);
    TEST_ASSERT_TRUE(res.accepted);
    TEST_ASSERT_EQUAL_INT16(1, res.value);

    // StepperDialog
    auto* step = slot.emplace<uikit::StepperDialog>(20u, "Auto Sleep", 10, 0, 60, 5, "min");
    TEST_ASSERT_TRUE(step->onAction(core::Action::kNext, res, dismissed));
    TEST_ASSERT_TRUE(step->onAction(core::Action::kNext, res, dismissed));
    TEST_ASSERT_TRUE(step->onAction(core::Action::kConfirm, res, dismissed));
    TEST_ASSERT_TRUE(dismissed);
    TEST_ASSERT_EQUAL_INT16(20, res.value);

    // OptionPicker
    const char* opts[] = {"Landscape", "Portrait"};
    auto* picker = slot.emplace<uikit::OptionPicker>(30u, "Orientation", opts, 2u, 0u);
    TEST_ASSERT_TRUE(picker->onAction(core::Action::kPrev, res, dismissed));  // wraps to 1
    TEST_ASSERT_TRUE(picker->onAction(core::Action::kConfirm, res, dismissed));
    TEST_ASSERT_TRUE(dismissed);
    TEST_ASSERT_EQUAL_INT16(1, res.value);

    // MessageBox
    auto* msg = slot.emplace<uikit::MessageBox>(40u, "Info", "Upload fusion12.rfnt via Web Console.");
    TEST_ASSERT_TRUE(msg->onAction(core::Action::kBack, res, dismissed));
    TEST_ASSERT_TRUE(dismissed);
    TEST_ASSERT_FALSE(res.accepted);
}

void test_partial_redraw_matches_full_redraw_byte_for_byte_and_flush_recovery() {
    static gfx::StaticFramebuffer<296, 128> fbInc;
    static gfx::StaticFramebuffer<296, 128> fbFull;
    gfx::Canvas cInc = fbInc.makeCanvas();
    gfx::Canvas cFull = fbFull.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    SpyPanel panelInc, panelFull;
    PatternScreen screen;
    compositor::Compositor compInc, compFull;
    uikit::OverlaySlot slot;

    compositor::SystemBarState bar{};
    std::snprintf(bar.title, sizeof(bar.title), "InkSlip");
    std::snprintf(bar.clockText, sizeof(bar.clockText), "12:00");
    bar.battery = compositor::BatteryIndicator::from(true, 75, 3.9f, 0);

    compInc.setViewport(cInc.bounds());
    compInc.setScreen(&screen, true);
    compInc.updateSystemBar(bar);
    compInc.commit(cInc, font, panelInc);

    // Open overlay -> partial commit -> dismiss -> partial commit
    auto* dlg = slot.emplace<uikit::ConfirmDialog>(1u, "Test", "Compare buffers?", "No", "Yes", true);
    compInc.setOverlay(dlg);
    compInc.commit(cInc, font, panelInc);
    compInc.setOverlay(nullptr);
    slot.dismiss();
    compInc.commit(cInc, font, panelInc);

    // Show toast -> commit -> expire -> commit
    compInc.showToast("Toast msg", 100u, 500u);
    compInc.commit(cInc, font, panelInc);
    compInc.tick(700u);
    compInc.commit(cInc, font, panelInc);

    // Update clock in SystemBar -> commit
    std::snprintf(bar.clockText, sizeof(bar.clockText), "12:01");
    compInc.updateSystemBar(bar);
    compInc.commit(cInc, font, panelInc);

    // Full redraw from scratch with identical final state & time MUST match byte-for-byte!
    compFull.setViewport(cFull.bounds());
    compFull.setScreen(&screen, true);
    compFull.updateSystemBar(bar);
    compFull.commit(cFull, font, panelFull);
    TEST_ASSERT_EQUAL_MEMORY(cFull.data(), cInc.data(), cFull.bufferBytes());

    // Flush failure must preserve pending damage so the next commit retries and succeeds!
    std::snprintf(bar.clockText, sizeof(bar.clockText), "12:02");
    compInc.updateSystemBar(bar);
    panelInc.failNextFlush = true;
    const core::RefreshMode failedMode = compInc.commit(cInc, font, panelInc);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kNone),
                            static_cast<uint8_t>(failedMode));
    TEST_ASSERT_TRUE(compInc.hasDamage());
    TEST_ASSERT_FALSE(compInc.lastFlushStatus().ok());
    TEST_ASSERT_EQUAL_UINT32(1u, compInc.flushFailureCount());

    // Retry succeeds cleanly and clears damage
    const core::RefreshMode retryMode = compInc.commit(cInc, font, panelInc);
    TEST_ASSERT_NOT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kNone),
                                static_cast<uint8_t>(retryMode));
    TEST_ASSERT_FALSE(compInc.hasDamage());
    TEST_ASSERT_TRUE(compInc.lastFlushStatus().ok());
}

void test_async_panel_busy_completion_and_timeout_recovery() {
    class AsyncPanel final : public core::IPanel {
    public:
        bool init() override { return true; }
        bool flush(const uint8_t* /*fb*/, uint16_t /*w*/, uint16_t /*h*/, bool /*portrait*/,
                   core::RefreshMode mode, core::Rect dirty) override {
            ++flushCount;
            lastMode = mode;
            lastDirty = dirty;
            busy = true;
            return true;
        }
        bool isBusy() const override { return busy; }
        bool pollComplete() override {
            ++pollCount;
            if (remainingPolls > 0u) {
                --remainingPolls;
                return false;
            }
            busy = false;
            if (failOnComplete) {
                failOnComplete = false;
                completeError = true;
            }
            return true;
        }
        bool consumeCompleteError() override {
            const bool e = completeError;
            completeError = false;
            return e;
        }
        void setInverted(bool) override {}
        void powerOff() override {}
        core::Status hibernate() override { return core::Status::Ok(); }

        bool busy = false;
        bool failOnComplete = false;
        bool completeError = false;
        uint32_t remainingPolls = 0;
        uint32_t flushCount = 0;
        uint32_t pollCount = 0;
        core::RefreshMode lastMode = core::RefreshMode::kNone;
        core::Rect lastDirty{};
    };

    static gfx::StaticFramebuffer<296, 128> fb;
    static gfx::StaticFramebuffer<296, 128> snapshot;
    gfx::Canvas canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    AsyncPanel panel;
    PatternScreen screen;
    compositor::Compositor comp;

    comp.setViewport(canvas.bounds());
    comp.setScreen(&screen, true);

    // 1. Submit initial full refresh -> panel enters async busy state
    panel.remainingPolls = 2u;
    const core::RefreshMode m1 = comp.commit(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kFullClean), static_cast<uint8_t>(m1));
    TEST_ASSERT_TRUE(panel.isBusy());
    TEST_ASSERT_EQUAL_UINT32(1u, panel.flushCount);
    std::memcpy(snapshot.bytes, fb.bytes, sizeof(fb.bytes));

    // 2. New damage arrives while panel is busy -> framebuffer MUST remain untouched
    comp.showToast("Queued during BUSY", 100u, 1000u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kNone),
                            static_cast<uint8_t>(comp.commit(canvas, font, panel)));
    TEST_ASSERT_EQUAL_MEMORY(snapshot.bytes, fb.bytes, sizeof(fb.bytes));
    TEST_ASSERT_TRUE(panel.isBusy());
    TEST_ASSERT_TRUE(comp.hasDamage());

    // Second poll still busy
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kNone),
                            static_cast<uint8_t>(comp.commit(canvas, font, panel)));
    TEST_ASSERT_EQUAL_MEMORY(snapshot.bytes, fb.bytes, sizeof(fb.bytes));

    // Third poll finishes previous refresh and immediately submits queued toast partial refresh!
    const core::RefreshMode m2 = comp.commit(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kPartialRect), static_cast<uint8_t>(m2));
    TEST_ASSERT_EQUAL_UINT32(2u, panel.flushCount);
    TEST_ASSERT_TRUE(panel.isBusy());

    // 3. Even with NO new damage, commit() still polls panel completion so dual-RAM sync finishes
    panel.remainingPolls = 0u;
    TEST_ASSERT_FALSE(comp.hasDamage());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kNone),
                            static_cast<uint8_t>(comp.commit(canvas, font, panel)));
    TEST_ASSERT_FALSE(panel.isBusy());

    // 4. Async completion timeout -> restores submitted damage and records kTimeout cleanly
    comp.invalidate({0, 0, 64, 16});
    panel.remainingPolls = 1u;
    panel.failOnComplete = true;
    const core::RefreshMode m3 = comp.commit(canvas, font, panel);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kPartialRect), static_cast<uint8_t>(m3));
    TEST_ASSERT_TRUE(panel.isBusy());

    // Still busy on first poll
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kNone),
                            static_cast<uint8_t>(comp.commit(canvas, font, panel)));
    // Second poll times out -> restores damage & records kTimeout
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kNone),
                            static_cast<uint8_t>(comp.commit(canvas, font, panel)));
    TEST_ASSERT_FALSE(panel.isBusy());
    TEST_ASSERT_TRUE(comp.hasDamage());
    TEST_ASSERT_EQUAL_UINT32(1u, comp.flushFailureCount());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::ErrorCode::kTimeout),
                            static_cast<uint8_t>(comp.lastFlushStatus().code));

    // Next commit retries restored damage and succeeds
    panel.remainingPolls = 0u;
    const core::RefreshMode m4 = comp.commit(canvas, font, panel);
    TEST_ASSERT_NOT_EQUAL_UINT8(static_cast<uint8_t>(core::RefreshMode::kNone), static_cast<uint8_t>(m4));
    TEST_ASSERT_FALSE(comp.hasDamage());
    TEST_ASSERT_TRUE(comp.lastFlushStatus().ok());
}

template <uint16_t W, uint16_t H>
static void verify_system_bar_network_badge_stays_complete() {
    static gfx::StaticFramebuffer<W, H> fbOff, fbConnecting, fbSta;
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    const core::Rect viewport{0, 0, W, H};
    compositor::SystemBar bar;
    compositor::SystemBarState state{};
    std::snprintf(state.title, sizeof(state.title), "Transfer");

    gfx::Canvas off = fbOff.makeCanvas();
    gfx::Canvas connecting = fbConnecting.makeCanvas();
    gfx::Canvas sta = fbSta.makeCanvas();

    auto renderWith = [&](compositor::NetworkStatus net, gfx::Canvas& canvas) {
        state.network = net;
        bar.setState(state);
        bar.render(canvas, font, viewport, viewport);
    };
    renderWith(compositor::NetworkStatus::kOff, off);
    renderWith(compositor::NetworkStatus::kConnecting, connecting);
    renderWith(compositor::NetworkStatus::kSta, sta);

    // Connecting uses the full STA label in an outline badge; no literal ellipsis or clipping.
    const int16_t marginX = W >= 360 ? 10 : 6;
    const int16_t expectedW = static_cast<int16_t>(font.measureText("STA") + 6u);
    const int16_t expectedLeft = static_cast<int16_t>(W - marginX - expectedW);
    auto badgeBounds = [&](const gfx::Canvas& canvas, int16_t& minX, int16_t& maxX) {
        minX = W;
        maxX = -1;
        for (int16_t y = 0; y < 15; ++y) {
            for (int16_t x = static_cast<int16_t>(W / 2); x < W; ++x) {
                if (canvas.getPixel(x, y)) {
                    if (x < minX) minX = x;
                    if (x > maxX) maxX = x;
                }
            }
        }
    };

    int16_t minX = 0, maxX = 0;
    badgeBounds(connecting, minX, maxX);
    TEST_ASSERT_EQUAL_INT16(expectedLeft, minX);
    TEST_ASSERT_EQUAL_INT16(static_cast<int16_t>(W - marginX - 1), maxX);
    badgeBounds(sta, minX, maxX);
    TEST_ASSERT_EQUAL_INT16(expectedLeft, minX);
    TEST_ASSERT_EQUAL_INT16(static_cast<int16_t>(W - marginX - 1), maxX);

    // The right cluster must not push the title into ellipsis.
    for (int16_t y = 0; y < 15; ++y) {
        for (int16_t x = 0; x < W / 2; ++x) {
            TEST_ASSERT_EQUAL(off.getPixel(x, y), connecting.getPixel(x, y));
        }
    }
}

void test_system_bar_network_badge_stays_complete() {
    verify_system_bar_network_badge_stays_complete<296, 128>();
    verify_system_bar_network_badge_stays_complete<400, 300>();
}

void test_listview_scrollbar_aligns_with_right_margin() {
    gfx::StaticFramebuffer<296, 128> fb;
    auto canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    font.setTargetPixelSize(12);
    uikit::ListView list;
    list.configure({0, 18, 296, 110}, 20, 21);

    canvas.clear(true);
    list.render(canvas, font, canvas.bounds(), [&](uint16_t) {
        return uikit::ListItemView{"Item", nullptr, nullptr, false, false};
    });

    // Margin is 6px on 296px: scrollbar track spans [287, 290), thumb's rightmost black column is 289.
    // Row rect ends at 283 (4px gap before track); right text/divider align flush with row right.
    int16_t maxThumbX = -1;
    for (int16_t y = list.area().y; y < list.area().bottom(); ++y) {
        for (int16_t x = list.rowRect(0).right(); x < 296; ++x) {
            if (canvas.getPixel(x, y) && x > maxThumbX) maxThumbX = x;
        }
    }
    TEST_ASSERT_EQUAL_INT16(289, maxThumbX);
    // Row damage width must match rendered row width so partial updates never leave stale right strips.
    TEST_ASSERT_EQUAL_INT16(283, list.rowRect(0).w);
}

void test_modal_list_and_header_align_with_shared_margins() {
    gfx::StaticFramebuffer<296, 128> fb;
    auto canvas = fb.makeCanvas();
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    const core::Rect vp = canvas.bounds();

    // 1. Scrollable OptionPicker: scrollbar thumb right edge aligns with frame.right() - 8
    //    and radio indicator left edge aligns with frame.x + 8 (same vertical line as title).
    const char* opts[] = {"A", "B", "C", "D", "E", "F"};
    uikit::OptionPicker picker(1u, "Pick", opts, 6u, 0u);
    const core::Rect outer = picker.bounds(vp);
    const core::Rect frame = outer.inset(3);
    canvas.clear(true);
    picker.render(canvas, font, vp, vp);

    const int16_t bodyTop = static_cast<int16_t>(frame.y + 26);
    int16_t maxThumbX = -1;
    for (int16_t y = bodyTop; y < frame.bottom() - 4; ++y) {
        for (int16_t x = static_cast<int16_t>(frame.right() - 12); x < frame.right() - 2; ++x) {
            if (canvas.getPixel(x, y) && x > maxThumbX) maxThumbX = x;
        }
    }
    // 3px thumb spans [frame.right() - 11, frame.right() - 8) -> rightmost black pixel is frame.right() - 9.
    TEST_ASSERT_EQUAL_INT16(static_cast<int16_t>(frame.right() - 9), maxThumbX);

    // Unfocused row 1 radio box starts at frame.x + 8.
    const int16_t row1Y = static_cast<int16_t>(bodyTop + 18);
    int16_t minRadioX = frame.right();
    for (int16_t y = row1Y; y < row1Y + 18; ++y) {
        for (int16_t x = static_cast<int16_t>(frame.x + 4); x < static_cast<int16_t>(frame.x + 16); ++x) {
            if (canvas.getPixel(x, y) && x < minRadioX) minRadioX = x;
        }
    }
    TEST_ASSERT_EQUAL_INT16(static_cast<int16_t>(frame.x + 8), minRadioX);

    // 2. Shared drawHeaderBar divider matches SystemBar marginX on 296x128 (6px inset).
    canvas.clear(true);
    uikit::drawHeaderBar(canvas, font, vp, "TOC", "1/8");
    const int16_t divY = static_cast<int16_t>(compositor::SystemBar::heightFor(vp) - 2);
    TEST_ASSERT_FALSE(canvas.getPixel(5, divY));
    TEST_ASSERT_TRUE(canvas.getPixel(6, divY));
    TEST_ASSERT_TRUE(canvas.getPixel(289, divY));
    TEST_ASSERT_FALSE(canvas.getPixel(290, divY));

    // 3. Shared drawEmptyState draws centered icon + text inside content rect without overflow.
    canvas.clear(true);
    const core::Rect content{0, 18, 296, 110};
    uikit::drawEmptyState(canvas, font, content, gfx::icons::kFolder24, "Empty", "Back");
    uint32_t ink = 0;
    for (int16_t y = content.y; y < content.bottom(); ++y) {
        for (int16_t x = content.x; x < content.right(); ++x) {
            if (canvas.getPixel(x, y)) ++ink;
        }
    }
    TEST_ASSERT_GREATER_THAN_UINT32(80u, ink);
}

void test_listview_and_actionsheet_preserve_file_extension() {
    static gfx::StaticFramebuffer<296, 128> fbKeepExt;
    static gfx::StaticFramebuffer<296, 128> fbPlain;
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    const core::Rect vp{0, 0, 296, 128};
    const char* longName = "extremely_long_novel_filename_for_ereader_display_test.txt";

    // 1. ListView with preserveExtension=true differs from plain truncation and matches drawTextEllipsisKeepExt.
    uikit::ListView list;
    list.configure({0, 18, 296, 110}, 1u, 21);

    gfx::Canvas cKeep = fbKeepExt.makeCanvas();
    gfx::Canvas cPlain = fbPlain.makeCanvas();
    cKeep.clear(true);
    cPlain.clear(true);
    list.render(cKeep, font, vp, [&](uint16_t) -> uikit::ListItemView {
        return {longName, "128 KB", gfx::icons::kBookOpen16, false, false, true};
    });
    list.render(cPlain, font, vp, [&](uint16_t) -> uikit::ListItemView {
        return {longName, "128 KB", gfx::icons::kBookOpen16, false, false, false};
    });
    TEST_ASSERT_TRUE(std::memcmp(cKeep.data(), cPlain.data(), cKeep.bufferBytes()) != 0);

    // 2. ActionSheet keeps up to 63-byte filename title intact and preserves extension on overflow.
    const char* items[2] = {"Open", "Cancel"};
    uikit::ActionSheet sheetKeep(1u, longName, items, 2u, 0u, gfx::icons::kBookOpen16,
                                 nullptr, nullptr, true);
    uikit::ActionSheet sheetPlain(1u, longName, items, 2u, 0u, gfx::icons::kBookOpen16,
                                  nullptr, nullptr, false);
    cKeep.clear(true);
    cPlain.clear(true);
    sheetKeep.render(cKeep, font, vp, vp);
    sheetPlain.render(cPlain, font, vp, vp);
    TEST_ASSERT_TRUE(std::memcmp(cKeep.data(), cPlain.data(), cKeep.bufferBytes()) != 0);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_refresh_scheduler_keeps_partial_damage_and_periodic_clean);
    RUN_TEST(test_system_bar_network_badge_stays_complete);
    RUN_TEST(test_compositor_4layer_damage_and_overlay_recovery);
    RUN_TEST(test_list_scroll_damage_stays_partial_rect);
    RUN_TEST(test_list_scroll_below_system_bar_keeps_partial_window);
    RUN_TEST(test_listview_focus_only_damages_two_rows);
    RUN_TEST(test_listview_configure_clamps_scroll_when_count_shrinks);
    RUN_TEST(test_tilegrid_adapts_to_both_viewports);
    RUN_TEST(test_listview_chevron_aligns_with_row_right_margin);
    RUN_TEST(test_listview_scrollbar_aligns_with_right_margin);
    RUN_TEST(test_modal_list_and_header_align_with_shared_margins);
    RUN_TEST(test_listview_and_actionsheet_preserve_file_extension);
    RUN_TEST(test_standard_dialogs_and_overlay_slot_budget);
    RUN_TEST(test_partial_redraw_matches_full_redraw_byte_for_byte_and_flush_recovery);
    RUN_TEST(test_async_panel_busy_completion_and_timeout_recovery);
    return UNITY_END();
}

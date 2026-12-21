#include "launcher_screen.h"
#include "system_bar.h"

namespace apps {

// Keep the permanent screen in .bss instead of storing its buffers in the image.
LauncherScreen::LauncherScreen() = default;

void LauncherScreen::onEnter(runtime::ScreenContext& ctx) {
    count_ = static_cast<uint16_t>(
        ctx.registry.listLauncherModules(ctx.state.boardCaps, mods_, runtime::AppRegistry::kMaxModules));
    for (uint16_t i = 0; i < count_; ++i) {
        tiles_[i] = {mods_[i]->title, mods_[i]->icon24Pgm};
    }
    syncGrid(ctx.compositor.viewport());
}

void LauncherScreen::syncGrid(core::Rect viewport) {
    lastViewport_ = viewport;
    const int16_t top = compositor::SystemBar::kHeight + 4;
    const int16_t hintH = 16;
    const core::Rect area{4, top, static_cast<int16_t>(viewport.w - 8),
                          static_cast<int16_t>(viewport.h - top - hintH - 2)};
    grid_.configure(area, count_, 52, 42);
}

void LauncherScreen::onEvent(const core::Event& ev, runtime::ScreenContext& ctx) {
    if (ev.type != core::EventType::kAction || count_ == 0u) return;
    switch (ev.data.action) {
        case core::Action::kPrev: {
            const auto d = grid_.moveFocus(-1);
            if (d.changed) ctx.compositor.invalidate(d.damage);
            break;
        }
        case core::Action::kNext: {
            const auto d = grid_.moveFocus(1);
            if (d.changed) ctx.compositor.invalidate(d.damage);
            break;
        }
        case core::Action::kConfirm: {
            const uint16_t idx = grid_.selected();
            if (idx < count_ && mods_[idx]) {
                ctx.commands.push(core::Command::pushApp(mods_[idx]->id));
            }
            break;
        }
        default:
            break;
    }
}

void LauncherScreen::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                            core::Rect viewport, core::Rect damage) {
    if (viewport != lastViewport_) {
        syncGrid(viewport);
    }
    grid_.render(canvas, font, tiles_, count_, damage);
    const core::Rect hint{0, static_cast<int16_t>(viewport.h - 16), viewport.w, 16};
    if (hint.intersects(damage)) {
        uikit::drawKeyHintBar(canvas, font, hint, "Short: Move  Long: Open");
    }
}

}  // namespace apps

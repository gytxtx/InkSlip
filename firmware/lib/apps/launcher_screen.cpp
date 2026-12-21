#include "launcher_screen.h"
#include "i18n_generated.h"
#include "system_bar.h"

#include <cstdio>

namespace apps {

namespace {
const char* localizedAppTitle(core::AppId id, const char* fallback, services::i18n::Lang lang) {
    using services::i18n::StrId;
    switch (id) {
        case core::AppId::kFiles: return services::i18n::tr(lang, StrId::kLauncherFiles);
        case core::AppId::kReader: return services::i18n::tr(lang, StrId::kLauncherReader);
        case core::AppId::kClock: return services::i18n::tr(lang, StrId::kLauncherClock);
        case core::AppId::kWeather: return services::i18n::tr(lang, StrId::kLauncherWeather);
        case core::AppId::kTransfer: return services::i18n::tr(lang, StrId::kLauncherTransfer);
        case core::AppId::kSettings: return services::i18n::tr(lang, StrId::kLauncherSettings);
        default: return fallback ? fallback : "";
    }
}
}  // namespace

// Keep the permanent screen in .bss instead of storing its buffers in the image.
LauncherScreen::LauncherScreen() = default;

void LauncherScreen::refreshLabels() {
    const auto lang = services::i18n::langFromConfig(cfg_ ? cfg_->locale : 0u);
    for (uint16_t i = 0; i < count_; ++i) {
        const char* label = localizedAppTitle(mods_[i]->id, mods_[i]->title, lang);
        std::snprintf(tileLabels_[i], sizeof(tileLabels_[i]), "%s", label);
        tiles_[i] = {tileLabels_[i], mods_[i]->icon24Pgm};
    }
}

void LauncherScreen::onEnter(runtime::ScreenContext& ctx) {
    cfg_ = &ctx.config;
    count_ = static_cast<uint16_t>(
        ctx.registry.listLauncherModules(ctx.state.boardCaps, mods_, runtime::AppRegistry::kMaxModules));
    refreshLabels();
    syncGrid(ctx.compositor.viewport());
}

void LauncherScreen::onResume(runtime::ScreenContext& ctx) {
    cfg_ = &ctx.config;
    refreshLabels();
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
    cfg_ = &ctx.config;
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
        const auto lang = services::i18n::langFromConfig(cfg_ ? cfg_->locale : 0u);
        uikit::drawKeyHintBar(canvas, font, hint,
                              services::i18n::tr(lang, services::i18n::StrId::kLauncherHint));
    }
}

}  // namespace apps

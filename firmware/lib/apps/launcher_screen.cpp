#include "launcher_screen.h"
#include "fhs_paths.h"
#include "i18n_generated.h"
#include "icons.h"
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

void LauncherScreen::refreshLastBook(runtime::ScreenContext& ctx) {
    lastRunSeconds_ = ctx.state.readingRunSeconds;
    lastRunPages_ = ctx.state.readingRunPages;
    hasLastBook_ = (ctx.config.lastBookPath[0] != '\0');
    lastBookPct_ = 0u;
    if (!hasLastBook_) return;

    const core::VfsStat st = ctx.vfs.stat(ctx.config.lastBookPath);
    if (!st.exists || st.isDir) {
        hasLastBook_ = false;
        return;
    }
    if (st.size > 0u) {
        const uint32_t off = ctx.config.lastBookOffset > st.size ? st.size : ctx.config.lastBookOffset;
        lastBookPct_ = static_cast<uint8_t>((static_cast<uint64_t>(off) * 100u) / st.size);
    }
}

void LauncherScreen::onEnter(runtime::ScreenContext& ctx) {
    cfg_ = &ctx.config;
    count_ = static_cast<uint16_t>(
        ctx.registry.listLauncherModules(ctx.state.boardCaps, mods_, runtime::AppRegistry::kMaxModules));
    focusIndex_ = 0u;
    refreshLabels();
    refreshLastBook(ctx);
    syncLayout(ctx.compositor.viewport());
}

void LauncherScreen::onResume(runtime::ScreenContext& ctx) {
    cfg_ = &ctx.config;
    refreshLabels();
    refreshLastBook(ctx);
    syncLayout(ctx.compositor.viewport());
}

void LauncherScreen::syncLayout(core::Rect viewport) {
    lastViewport_ = viewport;
    const bool large = (viewport.h >= 200);
    const int16_t marginX = compositor::SystemBar::marginXFor(viewport);
    const int16_t top = static_cast<int16_t>(compositor::SystemBar::heightFor(viewport) + (large ? 14 : 6));
    const int16_t resumeH = large ? 50 : 26;
    const int16_t bottomMargin = large ? 14 : 6;
    const int16_t gapY = large ? 14 : 6;

    resumeRect_ = {
        marginX,
        static_cast<int16_t>(viewport.h - bottomMargin - resumeH),
        static_cast<int16_t>(viewport.w - marginX * 2),
        resumeH,
    };

    const int16_t gridH = static_cast<int16_t>(resumeRect_.y - gapY - top);
    const core::Rect gridArea{marginX, top, static_cast<int16_t>(viewport.w - marginX * 2),
                              static_cast<int16_t>(gridH > 40 ? gridH : 40)};
    grid_.configure(gridArea, count_, large ? 64 : 50, large ? 64 : 44);
}

core::Rect LauncherScreen::focusRect(uint16_t index) const {
    if (index < count_) return grid_.tileRect(index);
    return resumeRect_;
}

void LauncherScreen::onEvent(const core::Event& ev, runtime::ScreenContext& ctx) {
    cfg_ = &ctx.config;
    if (ev.type != core::EventType::kAction) return;
    const uint16_t total = static_cast<uint16_t>(count_ + 1u);  // Apps + bottom Continue Reading bar
    switch (ev.data.action) {
        case core::Action::kPrev: {
            const uint16_t oldIdx = focusIndex_;
            focusIndex_ = static_cast<uint16_t>((focusIndex_ + total - 1u) % total);
            if (focusIndex_ != oldIdx) {
                ctx.compositor.invalidate(focusRect(oldIdx).unite(focusRect(focusIndex_)));
            }
            break;
        }
        case core::Action::kNext: {
            const uint16_t oldIdx = focusIndex_;
            focusIndex_ = static_cast<uint16_t>((focusIndex_ + 1u) % total);
            if (focusIndex_ != oldIdx) {
                ctx.compositor.invalidate(focusRect(oldIdx).unite(focusRect(focusIndex_)));
            }
            break;
        }
        case core::Action::kConfirm: {
            if (focusIndex_ < count_ && mods_[focusIndex_]) {
                ctx.commands.push(core::Command::pushApp(mods_[focusIndex_]->id));
            } else {
                // Continue Reading bar: open Reader if a recent book exists, otherwise open Files.
                if (hasLastBook_) {
                    ctx.commands.push(core::Command::pushApp(core::AppId::kReader));
                } else {
                    ctx.commands.push(core::Command::pushApp(core::AppId::kFiles));
                }
            }
            break;
        }
        default:
            break;
    }
}

void LauncherScreen::renderResumeBar(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                                     bool selected) const {
    if (resumeRect_.empty()) return;
    const core::Rect r = resumeRect_;
    const auto lang = services::i18n::langFromConfig(cfg_ ? cfg_->locale : 0u);
    using services::i18n::StrId;
    using services::i18n::tr;

    canvas.fillRect(r, selected);
    canvas.drawRect(r, true);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);

    // Left high-contrast inverted badge block ("阅读" / "Read"), matching ADR-0022.
    const char* badgeTxt = tr(lang, StrId::kLauncherReader);
    const uint16_t badgeTw = font.measureText(badgeTxt);
    int16_t tagW = static_cast<int16_t>(badgeTw + 14);
    if (tagW < 42) tagW = 42;
    if (tagW > 64) tagW = 64;
    canvas.fillRect(static_cast<int16_t>(r.x + 1), static_cast<int16_t>(r.y + 1),
                    tagW, static_cast<int16_t>(r.h - 2), !selected);
    const int16_t badgeY = static_cast<int16_t>(r.y + (r.h - 12) / 2);
    const int16_t badgeX = static_cast<int16_t>(r.x + 1 + (tagW - static_cast<int16_t>(badgeTw)) / 2);
    font.drawText(canvas, badgeX, badgeY, badgeTxt, selected);

    const bool fgBlack = !selected;
    const char* bookTitle = (hasLastBook_ && cfg_)
                                ? vfs::baseName(cfg_->lastBookPath)
                                : tr(lang, StrId::kStandbyNoRecentBook);
    const int16_t titleX = static_cast<int16_t>(r.x + tagW + 8);
    const int16_t rightPad = static_cast<int16_t>(r.right() - 8);

    if (r.h >= 44) {
        // 400x300 spacious Continue Reading bar.
        if (hasLastBook_) {
            const int16_t line1Y = static_cast<int16_t>(r.y + 8);
            const int16_t line2Y = static_cast<int16_t>(r.y + 28);
            if (rightPad > titleX + 12) {
                font.drawTextEllipsis(canvas, titleX, line1Y,
                                      static_cast<uint16_t>(rightPad - titleX), bookTitle, fgBlack);
            }
            char pctBuf[16];
            std::snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(lastBookPct_));
            const uint16_t pw = font.measureText(pctBuf);
            const int16_t px = static_cast<int16_t>(rightPad - static_cast<int16_t>(pw));
            font.drawText(canvas, px, line2Y, pctBuf, fgBlack);
            const int16_t barW = static_cast<int16_t>(px - titleX - 10);
            if (barW > 24) {
                uikit::drawProgressBar(canvas, {titleX, static_cast<int16_t>(line2Y + 3), barW, 7},
                                       lastBookPct_, 100u, fgBlack);
            }
        } else {
            const int16_t cy = static_cast<int16_t>(r.y + (r.h - 16) / 2);
            canvas.drawBitmap1BppProgmem(static_cast<int16_t>(rightPad - 16), cy,
                                         gfx::icons::kChevronRight16, 16, 16, fgBlack);
            const int16_t textEnd = static_cast<int16_t>(rightPad - 20);
            if (textEnd > titleX + 12) {
                font.drawTextEllipsis(canvas, titleX, static_cast<int16_t>(r.y + (r.h - 12) / 2),
                                      static_cast<uint16_t>(textEnd - titleX), bookTitle, fgBlack);
            }
        }
    } else {
        // 296x128 single-line compact Continue Reading bar.
        const int16_t textY = static_cast<int16_t>(r.y + (r.h - 12) / 2);
        int16_t rightEdge = rightPad;
        if (hasLastBook_) {
            char pctBuf[8];
            std::snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(lastBookPct_));
            const uint16_t pw = font.measureText(pctBuf);
            const int16_t px = static_cast<int16_t>(rightEdge - static_cast<int16_t>(pw));
            font.drawText(canvas, px, textY, pctBuf, fgBlack);
            rightEdge = static_cast<int16_t>(px - 6);

            const int16_t barW = 36;
            const int16_t barX = static_cast<int16_t>(rightEdge - barW);
            if (barX > titleX + 24) {
                uikit::drawProgressBar(canvas,
                                       {barX, static_cast<int16_t>(r.y + (r.h - 6) / 2), barW, 6},
                                       lastBookPct_, 100u, fgBlack);
                rightEdge = static_cast<int16_t>(barX - 8);
            }
        } else {
            const int16_t cy = static_cast<int16_t>(r.y + (r.h - 16) / 2);
            canvas.drawBitmap1BppProgmem(static_cast<int16_t>(rightEdge - 16), cy,
                                         gfx::icons::kChevronRight16, 16, 16, fgBlack);
            rightEdge = static_cast<int16_t>(rightEdge - 20);
        }
        if (rightEdge > titleX + 12) {
            font.drawTextEllipsis(canvas, titleX, textY,
                                  static_cast<uint16_t>(rightEdge - titleX), bookTitle, fgBlack);
        }
    }

    font.setTargetPixelSize(prevPx);
}

void LauncherScreen::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                            core::Rect viewport, core::Rect damage) {
    if (viewport != lastViewport_) {
        syncLayout(viewport);
    }
    for (uint16_t i = 0; i < count_; ++i) {
        const core::Rect r = grid_.tileRect(i);
        if (!r.intersects(damage)) continue;
        uikit::drawModeTile(canvas, font, r, tiles_[i].icon24Pgm, 24u, tiles_[i].label,
                            i == focusIndex_);
    }
    if (resumeRect_.intersects(damage)) {
        renderResumeBar(canvas, font, focusIndex_ == count_);
    }
}

}  // namespace apps

#include "apps_registry.h"
#include "fhs_paths.h"
#include "files_screen.h"
#include "i18n_generated.h"
#include "icons.h"
#include "launcher_screen.h"
#include "memo_slip.h"
#include "reader_screen.h"
#include "record_store.h"
#include "system_bar.h"
#include "utility_screens.h"
#include "widgets.h"

#include <cstdio>

namespace apps {

namespace {
LauncherScreen gLauncher;
ReaderScreen gReader;
FilesScreen gFiles;
ClockScreen gClock;
WeatherScreen gWeather;
TransferScreen gTransfer;
SettingsScreen gSettings;
}  // namespace

void registerAllApps(runtime::AppRuntime& rt) {
    rt.registerApp({core::AppId::kLauncher, "Home", nullptr, core::kCapNone, false, &gLauncher});
    rt.registerApp({core::AppId::kFiles, "Files", gfx::icons::kFolder24, core::kCapNone, true, &gFiles});
    rt.registerApp({core::AppId::kReader, "Reader", gfx::icons::kBookOpen24, core::kCapNone, false, &gReader});
    rt.registerApp({core::AppId::kClock, "Clock", gfx::icons::kClock24, core::kCapNone, true, &gClock});
    rt.registerApp({core::AppId::kWeather, "Weather", gfx::icons::kWeather24, core::kCapNone, true, &gWeather});
    rt.registerApp({core::AppId::kTransfer, "Transfer", gfx::icons::kTransfer24, core::kCapWifi, true, &gTransfer});
    rt.registerApp({core::AppId::kSettings, "Settings", gfx::icons::kSettings24, core::kCapNone, true, &gSettings});
}

namespace {
void drawStandbyHeader(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect vp,
                       const char* title, const runtime::AppState& state, uint8_t display) {
    const int16_t h = compositor::SystemBar::heightFor(vp);
    const int16_t marginX = compositor::SystemBar::marginXFor(vp);
    const int16_t textY = static_cast<int16_t>((h - 2 - 12) / 2);
    const auto battery = compositor::BatteryIndicator::from(state.batteryValid, state.batteryPct,
                                                           state.batteryVolts, display);
    const int16_t rightEdge = battery.draw(canvas, font, marginX + 24, vp.w - marginX, textY);
    if (title && title[0] && rightEdge > marginX + 12) {
        font.drawTextEllipsis(canvas, marginX, textY,
                              static_cast<uint16_t>(rightEdge - marginX), title, true);
    }
    if (vp.w > marginX * 2) {
        canvas.drawHLine(marginX, static_cast<int16_t>(h - 2),
                         static_cast<int16_t>(vp.w - marginX * 2), true);
    }
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
bool renderMemoSlipStandby(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                           const services::Config& cfg, const runtime::AppState& state,
                           vfs::MountTable& vfs, core::Rect vp) {
    services::MemoSlipStore::Record rec{};
    {
        vfs::VfsRecordStore store(vfs, vfs::kMemoSlipStatePath);
        auto decode = [&](size_t got) {
            if (got != sizeof(rec) || rec.magic != services::MemoSlip::kMagic ||
                rec.version != services::MemoSlip::kVersion) {
                return false;
            }
            const uint32_t expected = core::checksum32(
                reinterpret_cast<const uint8_t*>(&rec), sizeof(rec) - sizeof(rec.checksum));
            return rec.checksum == expected;
        };
        if (!vfs::loadWithBackup(store, reinterpret_cast<uint8_t*>(&rec), sizeof(rec), decode)) {
            return false;
        }
    }
    auto& slip = rec.slip;
    slip.title[sizeof(slip.title) - 1] = '\0';
    slip.body[sizeof(slip.body) - 1] = '\0';
    slip.qrPayload[sizeof(slip.qrPayload) - 1] = '\0';
    if (!slip.hasData()) return false;

    const auto lang = services::i18n::langFromConfig(cfg.locale);
    const char* title = slip.title[0] ? slip.title
                                      : services::i18n::tr(lang, services::i18n::StrId::kStandbyMemoDefaultTitle);

    canvas.clear(true);
    drawStandbyHeader(canvas, font, vp, title, state, cfg.batteryDisplay);

    const int16_t marginX = compositor::SystemBar::marginXFor(vp);
    const int16_t top = static_cast<int16_t>(compositor::SystemBar::heightFor(vp) + 6);
    const int16_t contentH = static_cast<int16_t>(vp.h - top - marginX);
    const bool hasQr = slip.qrPayload[0] != '\0';
    const int16_t qrW = hasQr ? (contentH < vp.w / 3 ? contentH : static_cast<int16_t>(vp.w / 3)) : 0;
    const int16_t textW = hasQr ? static_cast<int16_t>(vp.w - qrW - marginX * 2 - 8)
                                : static_cast<int16_t>(vp.w - marginX * 2);

    uikit::drawTextBlock(canvas, font,
                         {marginX, top, static_cast<int16_t>(textW > 16 ? textW : 16), contentH},
                         slip.body, true, vp.h >= 200 ? 14u : 6u);
    if (hasQr) {
        const int16_t divX = static_cast<int16_t>(vp.w - marginX - qrW - 4);
        canvas.drawVLine(divX, top, contentH, true);
        uikit::drawQrCard(canvas, font,
                          {static_cast<int16_t>(divX + 4), top, qrW, contentH},
                          slip.qrPayload, nullptr, cfg.invertDisplayEnabled);
    }
    return true;
}
}  // namespace

void renderStandbyScreen(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                         const services::Config& cfg, const runtime::AppState& state,
                         vfs::MountTable& vfs, core::SleepReason reason) {
    const core::Rect vp = canvas.bounds();
    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    const auto lang = services::i18n::langFromConfig(cfg.locale);
    using services::i18n::StrId;
    using services::i18n::tr;

    const int16_t marginX = compositor::SystemBar::marginXFor(vp);
    const int16_t headerH = compositor::SystemBar::heightFor(vp);
    const int16_t bottomFooterH = vp.h >= 200 ? 34 : 26;
    const int16_t bottomRuleY = static_cast<int16_t>(vp.h - bottomFooterH);

    if (reason == core::SleepReason::kLowBattery) {
        canvas.clear(true);
        drawStandbyHeader(canvas, font, vp, tr(lang, StrId::kStandbyLowBatTitle), state, cfg.batteryDisplay);
        // 24x24 icon + 6px gap + 12px text forms a 42px block centered in the middle band.
        const int16_t bandTop = static_cast<int16_t>(headerH + (bottomRuleY - headerH) / 2);
        canvas.drawBitmap1BppProgmem(marginX, static_cast<int16_t>(bandTop - 21),
                                     gfx::icons::kBatteryLow24, 24, 24, true);
        font.drawTextEllipsis(canvas, static_cast<int16_t>(marginX + 32),
                              static_cast<int16_t>(bandTop - 15),
                              static_cast<uint16_t>(vp.w - marginX * 2 - 32),
                              tr(lang, StrId::kStandbyLowBatMsg), true);
        canvas.drawDottedHLine(marginX, bottomRuleY, static_cast<int16_t>(vp.w - marginX * 2), 2, true);
        const int16_t footIconY = static_cast<int16_t>(bottomRuleY + (bottomFooterH - 16) / 2);
        canvas.drawBitmap1BppProgmem(marginX, footIconY,
                                     gfx::icons::kMoon16, 16, 16, true);
        font.drawTextEllipsis(canvas, static_cast<int16_t>(marginX + 20),
                              static_cast<int16_t>(bottomRuleY + (bottomFooterH - 12) / 2),
                              static_cast<uint16_t>(vp.w - marginX * 2 - 20),
                              tr(lang, StrId::kStandbyWakeHint), true);
        font.setTargetPixelSize(prevPx);
        return;
    }

    const auto mode = static_cast<services::StandbyMode>(cfg.standbyMode);
    if (mode == services::StandbyMode::kFreezePage) {
        font.setTargetPixelSize(prevPx);
        return;  // Keep existing framebuffer intact
    }

    if (mode == services::StandbyMode::kWallpaper) {
        const core::VfsStat st = vfs.stat(vfs::kWallpaperStatePath);
        if (st.exists && !st.isDir && st.size == canvas.bufferBytes()) {
            if (vfs.readAt(vfs::kWallpaperStatePath, 0u, canvas.data(), canvas.bufferBytes()) ==
                canvas.bufferBytes()) {
                font.setTargetPixelSize(prevPx);
                return;
            }
        }
    }

    if (mode == services::StandbyMode::kMemoSlip &&
        renderMemoSlipStandby(canvas, font, cfg, state, vfs, vp)) {
        font.setTargetPixelSize(prevPx);
        return;
    }

    // Default: Divider-based desktop-bookmark ProgressCard standby screen (ADR-0022).
    canvas.clear(true);
    drawStandbyHeader(canvas, font, vp, tr(lang, StrId::kStandbyHeader), state, cfg.batteryDisplay);

    const bool large = (vp.h >= 200);
    const int16_t iconX = marginX;
    const int16_t rightEdge = static_cast<int16_t>(vp.w - marginX);
    const int16_t contentX = static_cast<int16_t>(iconX + 34);
    const int16_t contentW = static_cast<int16_t>(rightEdge - contentX);
    const int16_t bodyH = static_cast<int16_t>(bottomRuleY - headerH);
    const int16_t bodyTop = static_cast<int16_t>(headerH + (bodyH - (large ? 64 : 34)) / 2);

    canvas.drawBitmap1BppProgmem(iconX, bodyTop, gfx::icons::kBookOpen24, 24, 24, true);
    const bool hasBook = (cfg.lastBookPath[0] != '\0');
    const char* bookName = hasBook ? vfs::baseName(cfg.lastBookPath)
                                   : tr(lang, StrId::kStandbyNoRecentBook);
    font.drawTextEllipsis(canvas, contentX, bodyTop,
                          static_cast<uint16_t>(contentW > 12 ? contentW : 12), bookName, true);

    if (hasBook) {
        uint8_t pct = 0u;
        const core::VfsStat st = vfs.stat(cfg.lastBookPath);
        if (st.exists && !st.isDir && st.size > 0u) {
            const uint32_t off = cfg.lastBookOffset > st.size ? st.size : cfg.lastBookOffset;
            pct = static_cast<uint8_t>((static_cast<uint64_t>(off) * 100u) / st.size);
        }
        char pctBuf[8];
        std::snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(pct));
        const uint16_t pw = font.measureText(pctBuf);
        const int16_t barY = static_cast<int16_t>(bodyTop + (large ? 28 : 20));
        const int16_t px = static_cast<int16_t>(rightEdge - static_cast<int16_t>(pw));
        font.drawText(canvas, px, static_cast<int16_t>(barY - 2), pctBuf, true);
        const int16_t barW = static_cast<int16_t>(px - contentX - 8);
        if (barW > 18) {
            uikit::drawProgressBar(canvas, {contentX, barY, barW, 8}, pct, 100u, true);
        }
    }

    if (state.readingRunSeconds >= 60u || state.readingRunPages > 0u) {
        char dur[24]{};
        const uint32_t totalMin = state.readingRunSeconds / 60u;
        if (totalMin < 60u) {
            std::snprintf(dur, sizeof(dur), services::i18n::durationMinutesFmt(lang),
                          static_cast<unsigned>(totalMin));
        } else {
            std::snprintf(dur, sizeof(dur), services::i18n::durationHoursMinutesFmt(lang),
                          static_cast<unsigned>(totalMin / 60u),
                          static_cast<unsigned>(totalMin % 60u));
        }
        char runLine[64]{};
        std::snprintf(runLine, sizeof(runLine), "%s %s  %lu",
                      tr(lang, StrId::kReaderReadingTimeLabel), dur,
                      static_cast<unsigned long>(state.readingRunPages));
        font.drawTextEllipsis(canvas, contentX,
                              static_cast<int16_t>(bodyTop + (large ? 52 : 34)),
                              static_cast<uint16_t>(contentW > 12 ? contentW : 12), runLine, true);
    }

    canvas.drawDottedHLine(marginX, bottomRuleY, static_cast<int16_t>(vp.w - marginX * 2), 2, true);
    const int16_t footIconY = static_cast<int16_t>(bottomRuleY + (bottomFooterH - 16) / 2);
    canvas.drawBitmap1BppProgmem(marginX, footIconY,
                                 gfx::icons::kMoon16, 16, 16, true);
    font.drawTextEllipsis(canvas, static_cast<int16_t>(marginX + 20),
                          static_cast<int16_t>(bottomRuleY + (bottomFooterH - 12) / 2),
                          static_cast<uint16_t>(vp.w - marginX * 2 - 20),
                          tr(lang, StrId::kStandbyWakeHint), true);
    font.setTargetPixelSize(prevPx);
}

}  // namespace apps

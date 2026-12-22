#include "apps_registry.h"
#include "fhs_paths.h"
#include "files_screen.h"
#include "i18n_generated.h"
#include "icons.h"
#include "launcher_screen.h"
#include "memo_slip.h"
#include "reader_screen.h"
#include "record_store.h"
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
    rt.registerApp({core::AppId::kReader, "Read", gfx::icons::kBookOpen24, core::kCapNone, false, &gReader});
    rt.registerApp({core::AppId::kClock, "Clock", gfx::icons::kClock24, core::kCapNone, true, &gClock});
    rt.registerApp({core::AppId::kWeather, "Weather", gfx::icons::kWeather24, core::kCapNone, true, &gWeather});
    rt.registerApp({core::AppId::kTransfer, "Sync", gfx::icons::kTransfer24, core::kCapWifi, true, &gTransfer});
    rt.registerApp({core::AppId::kSettings, "Setup", gfx::icons::kSettings24, core::kCapNone, true, &gSettings});
}

namespace {
void drawStandbyHeader(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect vp,
                       const char* title, const runtime::AppState& state) {
    const int16_t h = vp.h >= 200 ? 22 : 18;
    const int16_t marginX = vp.w >= 360 ? 10 : 6;
    const int16_t textY = static_cast<int16_t>((h - 2 - 12) / 2);
    int16_t rightEdge = static_cast<int16_t>(vp.w - marginX);

    if (state.batteryValid) {
        const uint8_t pct = state.batteryPct > 100u ? 100u : state.batteryPct;
        char pctBuf[8];
        std::snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(pct));
        const uint16_t pw = font.measureText(pctBuf);
        const int16_t batX = static_cast<int16_t>(rightEdge - 18);
        const int16_t px = static_cast<int16_t>(batX - 3 - static_cast<int16_t>(pw));
        if (px > marginX + 24) {
            uikit::drawBatteryIcon(canvas, batX, static_cast<int16_t>((h - 2 - 9) / 2), pct, true);
            font.drawText(canvas, px, textY, pctBuf, true);
            rightEdge = static_cast<int16_t>(px - 6);
        }
    }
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
    drawStandbyHeader(canvas, font, vp, title, state);

    const int16_t top = static_cast<int16_t>((vp.h >= 200 ? 22 : 18) + 6);
    const int16_t contentH = static_cast<int16_t>(vp.h - top - 6);
    const bool hasQr = slip.qrPayload[0] != '\0';
    const int16_t qrW = hasQr ? (contentH < vp.w / 3 ? contentH : static_cast<int16_t>(vp.w / 3)) : 0;
    const int16_t textW = hasQr ? static_cast<int16_t>(vp.w - qrW - 22) : static_cast<int16_t>(vp.w - 16);

    uikit::drawTextBlock(canvas, font,
                         {8, top, static_cast<int16_t>(textW > 16 ? textW : 16), contentH},
                         slip.body, true, vp.h >= 200 ? 14u : 6u);
    if (hasQr) {
        const int16_t divX = static_cast<int16_t>(vp.w - qrW - 10);
        canvas.drawVLine(divX, top, contentH, true);
        uikit::drawQrCard(canvas, font,
                          {static_cast<int16_t>(divX + 4), top, qrW, contentH},
                          slip.qrPayload, nullptr, cfg.invertDisplay);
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

    const int16_t headerH = vp.h >= 200 ? 22 : 18;
    const int16_t bottomRuleY = static_cast<int16_t>(vp.h - (vp.h >= 200 ? 34 : 26));

    if (reason == core::SleepReason::kLowBattery) {
        canvas.clear(true);
        drawStandbyHeader(canvas, font, vp, tr(lang, StrId::kStandbyLowBatTitle), state);
        const int16_t midY = static_cast<int16_t>(headerH + (bottomRuleY - headerH) / 2);
        canvas.drawBitmap1BppProgmem(12, static_cast<int16_t>(midY - 12),
                                     gfx::icons::kBatteryLow24, 24, 24, true);
        font.drawTextEllipsis(canvas, 44, static_cast<int16_t>(midY - 6),
                              static_cast<uint16_t>(vp.w - 52),
                              tr(lang, StrId::kStandbyLowBatMsg), true);
        canvas.drawDottedHLine(8, bottomRuleY, static_cast<int16_t>(vp.w - 16), 2, true);
        canvas.drawBitmap1BppProgmem(8, static_cast<int16_t>(bottomRuleY + 5),
                                     gfx::icons::kMoon16, 16, 16, true);
        font.drawTextEllipsis(canvas, 28, static_cast<int16_t>(bottomRuleY + 7),
                              static_cast<uint16_t>(vp.w - 36),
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
    drawStandbyHeader(canvas, font, vp, tr(lang, StrId::kStandbyHeader), state);

    const bool large = (vp.h >= 200);
    const int16_t iconX = large ? 14 : 10;
    const int16_t contentX = static_cast<int16_t>(iconX + 32);
    const int16_t contentW = static_cast<int16_t>(vp.w - contentX - 10);
    const int16_t bodyTop = static_cast<int16_t>(headerH + (large ? 36 : 14));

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
        const int16_t px = static_cast<int16_t>(vp.w - 10 - static_cast<int16_t>(pw));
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
                              static_cast<int16_t>(bodyTop + (large ? 54 : 38)),
                              static_cast<uint16_t>(contentW > 12 ? contentW : 12), runLine, true);
    }

    canvas.drawDottedHLine(8, bottomRuleY, static_cast<int16_t>(vp.w - 16), 2, true);
    canvas.drawBitmap1BppProgmem(8, static_cast<int16_t>(bottomRuleY + 5),
                                 gfx::icons::kMoon16, 16, 16, true);
    font.drawTextEllipsis(canvas, 28, static_cast<int16_t>(bottomRuleY + 7),
                          static_cast<uint16_t>(vp.w - 36),
                          tr(lang, StrId::kStandbyWakeHint), true);
    font.setTargetPixelSize(prevPx);
}

}  // namespace apps

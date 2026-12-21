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
#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
bool renderMemoSlipStandby(gfx::Canvas& canvas, const gfx::FontRenderer& font,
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

    canvas.clear(true);
    canvas.drawRect(vp.inset(4), true);
    const bool hasQr = slip.qrPayload[0] != '\0';
    const int16_t qrW = hasQr ? (vp.h - 16 < vp.w / 3 ? static_cast<int16_t>(vp.h - 16)
                                                       : static_cast<int16_t>(vp.w / 3))
                              : 0;
    const core::Rect textArea{10, 10, static_cast<int16_t>(vp.w - 20 - qrW),
                              static_cast<int16_t>(vp.h - 20)};
    font.drawTextEllipsis(canvas, textArea.x, textArea.y,
                          static_cast<uint16_t>(textArea.w), slip.title, true);
    canvas.drawHLine(textArea.x, static_cast<int16_t>(textArea.y + 15), textArea.w, true);
    uikit::drawTextBlock(canvas, font,
                         {textArea.x, static_cast<int16_t>(textArea.y + 20),
                          textArea.w, static_cast<int16_t>(textArea.h - 22)},
                         slip.body, true, 6);
    if (hasQr) {
        uikit::drawQrCard(canvas, font,
                          {static_cast<int16_t>(vp.w - qrW - 6), 8, qrW,
                           static_cast<int16_t>(vp.h - 16)},
                          slip.qrPayload);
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

    if (reason == core::SleepReason::kLowBattery) {
        canvas.clear(true);
        canvas.drawBitmap1BppProgmem(static_cast<int16_t>((vp.w - 24) / 2),
                                     static_cast<int16_t>(vp.h / 2 - 28),
                                     gfx::icons::kBatteryLow24, 24, 24, true);
        font.drawTextCentered(canvas, 8, static_cast<int16_t>(vp.h / 2 + 2),
                              static_cast<uint16_t>(vp.w - 16), tr(lang, StrId::kStandbyLowBatTitle), true);
        font.drawTextCentered(canvas, 8, static_cast<int16_t>(vp.h / 2 + 20),
                              static_cast<uint16_t>(vp.w - 16), tr(lang, StrId::kStandbyWakeHint), true);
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
        renderMemoSlipStandby(canvas, font, vfs, vp)) {
        font.setTargetPixelSize(prevPx);
        return;
    }

    // Default: ProgressCard standby screen
    canvas.clear(true);
    canvas.drawRoundRect(6, 6, static_cast<int16_t>(vp.w - 12), static_cast<int16_t>(vp.h - 12), 2, true);
    font.drawTextCentered(canvas, 12, 16, static_cast<uint16_t>(vp.w - 24),
                          tr(lang, StrId::kStandbyHeader), true);
    const char* bookName = cfg.lastBookPath[0] ? vfs::baseName(cfg.lastBookPath)
                                               : tr(lang, StrId::kStandbyNoRecentBook);
    font.drawTextCentered(canvas, 12, static_cast<int16_t>(vp.h / 2 - 12),
                          static_cast<uint16_t>(vp.w - 24), bookName, true);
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
        font.drawTextCentered(canvas, 12, static_cast<int16_t>(vp.h / 2 + 6),
                              static_cast<uint16_t>(vp.w - 24), runLine, true);
    }
    char status[64];
    if (state.batteryValid) {
        std::snprintf(status, sizeof(status), tr(lang, StrId::kStandbyBatWakeFmt),
                      static_cast<unsigned>(state.batteryPct));
    } else {
        std::snprintf(status, sizeof(status), "%s", tr(lang, StrId::kStandbyWakeHint));
    }
    font.drawTextCentered(canvas, 12, static_cast<int16_t>(vp.h - 24),
                          static_cast<uint16_t>(vp.w - 24), status, true);
    font.setTargetPixelSize(prevPx);
}

}  // namespace apps

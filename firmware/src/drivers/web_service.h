#pragma once

#include <cstdint>
#include "app_info.h"
#include "book_upload.h"
#include "bookmark_store.h"
#include "canvas.h"
#include "transfer_session.h"
#include "bus_manager.h"
#include "config_store.h"
#include "fs_storage.h"
#include "platform/platform_hal.h"
#include "reading_stats.h"
#include "refresh_scheduler.h"
#include "sd_library.h"
#include "sensor_driver.h"
#include "sleep_note.h"
#include "weather_cache.h"

namespace drivers {

#if INKSLIP_TARGET_EMBEDDED

// On-demand mutually-exclusive Wi-Fi + Web management service.
// Only runs while user is in Transfer (Sync) mode; fully powers down Wi-Fi on exit.
class WebTransferService {
public:
    WebTransferService(BusManager& bus, StorageManager& storage,
                       FsBookLibrary& library, SensorDriver& sensors, telemetry::Clock& clock,
                       services::ReaderConfig& cfg, hal::IIndexStore& cfgStore);

    // Start STA (if SSID configured, 8s timeout) or AP ("InkSlip", 192.168.4.1).
    bool start(uint8_t batteryPct);
    void setBattery(uint8_t pct) { batteryPct_ = pct; }
    void stop();
    void handleClient();

    bool isRunning() const { return session_.state() != State::Off; }
    bool connecting() const { return session_.state() == State::Connecting; }
    bool consumeFontChanged() {
        const bool v = fontChanged_;
        fontChanged_ = false;
        return v;
    }
    const char* password() const { return pin_; }
    const char* pin() const { return pin_; }
    const char* ssid() const { return isApMode() ? app_info::kApSsid : cfg_.wifiSsid; }
    const char* hotspotKey() const { return isApMode() ? hotspot_ : ""; }
    bool idle(uint32_t now) const { return session_.expired(now); }
    bool consumeConfigChanged() {
        const bool v = configChanged_;
        configChanged_ = false;
        return v;
    }

    enum class DeviceAction : uint8_t {
        kNone = 0,
        kFullRefresh,
        kExitTransfer,
        kSleep,
        kStorageClear,
        kReboot,
    };

    void bindWeather(services::WeatherSnapshot* weather, hal::IIndexStore* store) {
        weather_ = weather;
        weatherStore_ = store;
    }
    void bindSleepAssets(services::SleepNote* note, hal::IIndexStore* noteStore,
                         hal::IIndexStore* wallpaperStore) {
        sleepNote_ = note;
        sleepNoteStore_ = noteStore;
        sleepWallpaperStore_ = wallpaperStore;
    }
    void bindDiagnostics(const display_sched::RefreshScheduler* scheduler,
                         const services::ReadingStats* stats,
                         const char* indoorTemp, const char* indoorHumi) {
        scheduler_ = scheduler;
        stats_ = stats;
        indoorTemp_ = indoorTemp;
        indoorHumi_ = indoorHumi;
    }
    void bindScreenAndTime(const gfx::Canvas* canvas,
                           const char* timeText,
                           const char* dateText,
                           const char* lunarText,
                           reader::BookmarkStore* activeBookmarks) {
        canvas_ = canvas;
        timeText_ = timeText;
        dateText_ = dateText;
        lunarText_ = lunarText;
        activeBookmarks_ = activeBookmarks;
    }

    DeviceAction consumeDeviceAction();

    bool consumeWeatherChanged() {
        const bool v = weatherChanged_;
        weatherChanged_ = false;
        return v;
    }
    bool consumeLiveRefreshNeeded() {
        const bool v = liveRefreshNeeded_;
        liveRefreshNeeded_ = false;
        return v;
    }

    const char* ipString() const { return ipBuf_; }
    bool isApMode() const { return session_.state() == State::Hotspot; }

private:
    using RouteFn = void (WebTransferService::*)();
    void registerRoutes();
    bool authorized(bool respond = true, bool cacheable = false);
    bool parseStorageAndPath(bool& isSd, char* pathOut, size_t pathCap,
                             const char* requiredExt = nullptr,
                             bool requireStorageReady = true,
                             const char* pathArg = "path");
    bool resolveBookFileSize(bool isSd, const char* path, uint32_t& outSize);

    // Route handlers (dispatched via single MemberCallback functor to avoid 30 std::function instantiations)
    void routeIndex();
    void routeFavicon();
    void routeAuth();
    void routeStatus();
    void routeBooks();
    void routeFonts();
    void routeSelectFont();
    void routeDeleteBook();
    void routeRestoreBook();
    void routeWeather();
    void routeConfig();
    void routeTime();
    void routeConfigReset();
    void routeUploadDone();
    void routeUploadQuick() { handleUpload(false); }
    void routeUploadFs() { handleUpload(true); }
    void routeFsList();
    void routeFsDownload();
    void routeFsPreview();
    void routeFsMkdir();
    void routeFsRename();
    void routeFsDelete();
    void routeWifiScan();
    void routeOtaDone();
    void routeOtaUpload() { handleOtaUpload(); }
    void routeGetBookmarks();
    void routeDeleteBookmarks();
    void routeResetProgress();
    void routeScreen();
    void routeDeviceAction();
    void routeGetSleepNote();
    void routeSaveSleepNote();
    void routeWallpaperDone();
    void routeWallpaperUpload() { handleWallpaperUpload(); }
    void routeDeleteWallpaper();

    void handleUpload(bool fromFileManager);
    void cancelUpload();
    void handleOtaUpload();
    void cancelOta();
    void handleWallpaperUpload();
    void cancelWallpaperUpload(bool resetStatus = true);
    void commitConfig(const services::ReaderConfig& next, bool font = false);
    bool isActiveFontPath(const char* path, bool isSd = true) const;

    BusManager& bus_;
    StorageManager& storage_;
    FsBookLibrary& library_;
    SensorDriver& sensors_;
    telemetry::Clock& clock_;
    bool syncUtc(const telemetry::DateTime& date);
    services::ReaderConfig& cfg_;
    hal::IIndexStore& cfgStore_;

    using State = services::TransferSession::State;
    services::TransferSession session_;
    bool startListener();
    bool ntpReady_ = false;
    bool ntpSynced_ = false;
    uint8_t batteryPct_ = 0;
    char ipBuf_[24] = "192.168.4.1";

    bool fontChanged_ = false;
    bool configChanged_ = false;
    bool weatherChanged_ = false;
    bool liveRefreshNeeded_ = false;
    bool routesRegistered_ = false;
    services::WeatherSnapshot* weather_ = nullptr;
    hal::IIndexStore* weatherStore_ = nullptr;
    services::SleepNote* sleepNote_ = nullptr;
    hal::IIndexStore* sleepNoteStore_ = nullptr;
    hal::IIndexStore* sleepWallpaperStore_ = nullptr;
    File wallFile_{};
    int wallStatus_ = 400;
    size_t wallBytes_ = 0;
    const display_sched::RefreshScheduler* scheduler_ = nullptr;
    const services::ReadingStats* stats_ = nullptr;
    const char* indoorTemp_ = "--.-C";
    const char* indoorHumi_ = "--.-%";
    const gfx::Canvas* canvas_ = nullptr;
    const char* timeText_ = "";
    const char* dateText_ = "";
    const char* lunarText_ = "";
    reader::BookmarkStore* activeBookmarks_ = nullptr;
    DeviceAction pendingAction_ = DeviceAction::kNone;
    uint32_t pendingActionAtMs_ = 0;
    char pin_[7]{};
    char sessionToken_[25]{};
    char hotspot_[13]{};
    uint8_t authFailures_ = 0;
    uint32_t authLockUntilMs_ = 0;
    services::BookUpload upload_;
    int uploadStatus_ = 400;
    File uploadFile_{};
    bool uploadToSd_ = false;
    bool otaActive_ = false;
    bool otaSawHeader_ = false;
    int otaStatus_ = 400;
    char otaError_[48]{};
    uint32_t otaRebootAtMs_ = 0;
};

#endif  // INKSLIP_TARGET_EMBEDDED

}  // namespace drivers

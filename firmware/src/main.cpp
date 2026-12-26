#include "app_runtime.h"
#include "apps_registry.h"
#include "canvas.h"
#include "emergency_font.h"
#include "fhs_paths.h"
#include "font_renderer.h"
#include "memo_slip.h"
#include "mount_table.h"
#include "record_store.h"
#include "telemetry.h"
#include "weather_cache.h"

#if defined(FIRMWARE_TARGET_NATIVE)
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

class SimMemBackend final : public core::IVfsBackend {
public:
    static constexpr size_t kMaxNodes = 24;
    static constexpr size_t kMaxBytes = 4096;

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
        if (n > kMaxBytes) return false;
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
        w_.begin(this, p);
        return &w_;
    }
    bool mkdir(const char* p) override {
        if (find(p) >= 0) return true;
        const int i = alloc();
        if (i < 0) return false;
        nodes_[i].used = true;
        nodes_[i].isDir = true;
        std::snprintf(nodes_[i].path, sizeof(nodes_[i].path), "%s", p);
        return true;
    }
    bool remove(const char* p) override {
        const int i = find(p);
        if (i < 0) return false;
        nodes_[i] = {};
        return true;
    }
    bool rename(const char* a, const char* b) override {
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
        void begin(SimMemBackend* o, const char* p) {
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
        SimMemBackend* o_ = nullptr;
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

class SimPanel final : public core::IPanel {
public:
    bool init() override { return true; }
    bool flush(const uint8_t*, uint16_t, uint16_t, bool, core::RefreshMode mode, core::Rect dirty) override {
        ++flushes;
        lastMode = mode;
        lastDirty = dirty;
        return true;
    }
    void setInverted(bool inv) override { inverted = inv; }
    void powerOff() override {}
    core::Status hibernate() override { return core::Status::Ok(); }
    uint32_t flushes = 0;
    core::RefreshMode lastMode = core::RefreshMode::kNone;
    core::Rect lastDirty{};
    bool inverted = false;
};

bool writePbm(const char* path, const gfx::Canvas& canvas) {
    FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    const uint16_t w = canvas.width();
    const uint16_t h = canvas.height();
    std::fprintf(f, "P4\n%u %u\n", static_cast<unsigned>(w), static_cast<unsigned>(h));
    const uint16_t rb = static_cast<uint16_t>((w + 7u) / 8u);
    uint8_t row[64]{};
    for (uint16_t y = 0; y < h; ++y) {
        std::memset(row, 0, rb);
        for (uint16_t x = 0; x < w; ++x) {
            if (canvas.getPixel(static_cast<int16_t>(x), static_cast<int16_t>(y))) {
                row[x >> 3] |= static_cast<uint8_t>(0x80u >> (x & 7u));
            }
        }
        std::fwrite(row, 1, rb, f);
    }
    std::fclose(f);
    return true;
}

SimMemBackend gSimFlash;
gfx::StaticFramebuffer<400, 300> gSimFb;
vfs::MountTable gSimVfs;
runtime::AppRuntime gSimRuntime;
gfx::EmergencyFont gSimFont;

gfx::FontRenderer makeSimFont() {
    const gfx::IFontSource* ui = gSimRuntime.uiFontSource();
    return gfx::FontRenderer(ui ? ui : static_cast<const gfx::IFontSource*>(&gSimFont), &gSimFont);
}

}  // namespace

int main(int argc, char** argv) {
    uint16_t vpW = 296, vpH = 128;
    const char* script = "";
    const char* outPbm = "sim_preview.pbm";

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--viewport") == 0 && i + 1 < argc) {
            unsigned w = 0, h = 0;
            if (std::sscanf(argv[++i], "%ux%u", &w, &h) == 2 && w >= 128 && w <= 400 && h >= 128 && h <= 300) {
                vpW = static_cast<uint16_t>(w);
                vpH = static_cast<uint16_t>(h);
            }
        } else if (std::strcmp(argv[i], "--script") == 0 && i + 1 < argc) {
            script = argv[++i];
        } else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc) {
            outPbm = argv[++i];
        }
    }

    gSimVfs.mount("/", &gSimFlash, false);
    const char* demoBook =
        "Chapter 1 Welcome\n"
        "InkSlip v2 runs the exact same AppRuntime on ESP8266, ESP32, and native_sim.\n"
        "Every Screen and UIKit widget adapts cleanly to 296x128 and 400x300 viewports.\n"
        "Chapter 2 Zero-Heap Design\n"
        "Single-frame Canvas, 4-layer Compositor, and WorkArena keep RAM predictable.\n";
    gSimVfs.writeAll("/books/welcome.txt",
                     reinterpret_cast<const uint8_t*>(demoBook), std::strlen(demoBook));

    services::WeatherSnapshot wsnap{};
    wsnap.tempTenths = 225;
    wsnap.minTenths = 170;
    wsnap.maxTenths = 250;
    wsnap.humidityPct = 55;
    wsnap.condCode = static_cast<uint8_t>(services::WeatherCondCode::kClear);
    wsnap.forecastCount = 3;
    std::snprintf(wsnap.city, sizeof(wsnap.city), "Shanghai");
    std::snprintf(wsnap.condition, sizeof(wsnap.condition), "Clear");
    std::snprintf(wsnap.days[0].label, sizeof(wsnap.days[0].label), "Today");
    wsnap.days[0].lowC = 17;
    wsnap.days[0].highC = 25;
    std::snprintf(wsnap.days[1].label, sizeof(wsnap.days[1].label), "Tmrw");
    wsnap.days[1].lowC = 16;
    wsnap.days[1].highC = 24;
    std::snprintf(wsnap.days[2].label, sizeof(wsnap.days[2].label), "Day3");
    wsnap.days[2].lowC = 15;
    wsnap.days[2].highC = 22;
    vfs::VfsRecordStore weatherRec(gSimVfs, vfs::kWeatherStatePath);
    services::WeatherStore::save(weatherRec, wsnap);

    gSimRuntime.init(&gSimVfs, core::kCapWifi | core::kCapRtc | core::kCapTempHumi | core::kCapSd);
    apps::registerAllApps(gSimRuntime);
    runtime::BoardInfo simBoard;
    simBoard.boardName = "native_sim";
    simBoard.mcuName = "Host CPU";
    simBoard.panelDriver = "IL3820";
    simBoard.buildTime = "Dec 26 2026 12:00";
    simBoard.flashBytes = 4u * 1024u * 1024u;
    simBoard.flashSpeedHz = 80u * 1000u * 1000u;
    simBoard.cpuFreqMhz = 160u;
    simBoard.panelWidth = static_cast<uint16_t>(vpW);
    simBoard.panelHeight = static_cast<uint16_t>(vpH);
    simBoard.panelPhysWidth = static_cast<uint16_t>(vpH);
    simBoard.panelPhysHeight = static_cast<uint16_t>(vpW);
    simBoard.hwFeatures = runtime::kHwSdSlot | runtime::kHwRtc | runtime::kHwTempHumi | runtime::kHwBatteryAdc;
    gSimRuntime.setBoardInfo(simBoard);

    auto& st = gSimRuntime.mutableState();
    st.timeValid = true;
    st.utcSeconds = telemetry::DateTime{2026, 12, 21, 13, 25, 0}.seconds();
    st.batteryValid = true;
    st.batteryPct = 86;
    st.indoorValid = true;
    st.indoorTempC = 23.4f;
    st.indoorHumiPct = 48.0f;
    gSimRuntime.config().utcOffsetMinutes = 480;

    gfx::Canvas canvas(gSimFb.bytes, vpW, vpH);
    canvas.clear(true);
    gfx::FontRenderer font = makeSimFont();
    SimPanel panel;

    uint32_t nowMs = 1000u;
    gSimRuntime.start(canvas.bounds(), nowMs);
    gSimRuntime.render(canvas, font, panel);

    // Execute scripted semantic actions (comma-separated).
    const char* p = script;
    while (p && *p) {
        const char* comma = std::strchr(p, ',');
        const size_t len = comma ? static_cast<size_t>(comma - p) : std::strlen(p);
        char tok[32]{};
        if (len > 0u && len < sizeof(tok)) {
            std::memcpy(tok, p, len);
            nowMs += 250u;
            if (std::strcmp(tok, "next") == 0) {
                gSimRuntime.dispatchEvent(core::Event::makeAction(core::Action::kNext, nowMs));
            } else if (std::strcmp(tok, "prev") == 0) {
                gSimRuntime.dispatchEvent(core::Event::makeAction(core::Action::kPrev, nowMs));
            } else if (std::strcmp(tok, "confirm") == 0) {
                gSimRuntime.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, nowMs));
            } else if (std::strcmp(tok, "back") == 0) {
                gSimRuntime.dispatchEvent(core::Event::makeAction(core::Action::kBack, nowMs));
            } else if (std::strcmp(tok, "home") == 0) {
                gSimRuntime.dispatchEvent(core::Event::makeAction(core::Action::kHome, nowMs));
            } else if (std::strcmp(tok, "app:clock") == 0) {
                gSimRuntime.commands().push(core::Command::pushApp(core::AppId::kClock));
                gSimRuntime.processCommands();
            } else if (std::strcmp(tok, "app:weather") == 0) {
                gSimRuntime.commands().push(core::Command::pushApp(core::AppId::kWeather));
                gSimRuntime.processCommands();
            } else if (std::strcmp(tok, "app:transfer") == 0) {
                gSimRuntime.commands().push(core::Command::pushApp(core::AppId::kTransfer));
                gSimRuntime.processCommands();
            } else if (std::strcmp(tok, "app:settings") == 0) {
                gSimRuntime.commands().push(core::Command::pushApp(core::AppId::kSettings));
                gSimRuntime.processCommands();
            } else if (std::strcmp(tok, "settings:hw") == 0 || std::strcmp(tok, "settings:sw") == 0) {
                const int itemIndex = std::strcmp(tok, "settings:hw") == 0 ? 11 : 12;
                gSimRuntime.commands().push(core::Command::pushApp(core::AppId::kSettings));
                gSimRuntime.processCommands();
                // Group 4 -> System, item 11/12 = Hardware / Software Info.
                for (int i = 0; i < 4; ++i) {
                    nowMs += 50u;
                    gSimRuntime.dispatchEvent(core::Event::makeAction(core::Action::kNext, nowMs));
                }
                nowMs += 50u;
                gSimRuntime.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, nowMs));
                for (int i = 0; i < itemIndex; ++i) {
                    nowMs += 50u;
                    gSimRuntime.dispatchEvent(core::Event::makeAction(core::Action::kNext, nowMs));
                }
                nowMs += 50u;
                gSimRuntime.dispatchEvent(core::Event::makeAction(core::Action::kConfirm, nowMs));
                gSimRuntime.processCommands();
            }
            gSimRuntime.tick(nowMs);
            gSimRuntime.render(canvas, font, panel);
        }
        p = comma ? (comma + 1) : nullptr;
    }

    if (outPbm && outPbm[0]) {
        (void)writePbm(outPbm, canvas);
    }

    uint32_t ink = 0;
    for (uint16_t y = 0; y < canvas.height(); ++y) {
        for (uint16_t x = 0; x < canvas.width(); ++x) {
            if (canvas.getPixel(static_cast<int16_t>(x), static_cast<int16_t>(y))) ++ink;
        }
    }
    const uint32_t frameHash = core::checksum32(canvas.data(), canvas.bufferBytes());
    const uint8_t appId = gSimRuntime.topScreen()
                              ? static_cast<uint8_t>(gSimRuntime.topScreen()->appId())
                              : 255u;

    std::printf(
        "{\"viewport\":\"%ux%u\",\"activeApp\":%u,\"flushes\":%lu,\"lastMode\":%u,"
        "\"lastDirty\":[%d,%d,%d,%d],\"inkPixels\":%lu,\"frameHash\":\"%08lx\"}\n",
        static_cast<unsigned>(canvas.width()), static_cast<unsigned>(canvas.height()),
        static_cast<unsigned>(appId), static_cast<unsigned long>(panel.flushes),
        static_cast<unsigned>(panel.lastMode),
        static_cast<int>(panel.lastDirty.x), static_cast<int>(panel.lastDirty.y),
        static_cast<int>(panel.lastDirty.w), static_cast<int>(panel.lastDirty.h),
        static_cast<unsigned long>(ink), static_cast<unsigned long>(frameHash));
    return 0;
}

#else
// --- Embedded Assembly Entrypoint (< 120 lines, zero business logic) ---
#include <Arduino.h>
#include "boards/board_select.h"
#include "drivers/bus_manager.h"
#include "drivers/input_driver.h"
#include "drivers/sensor_driver.h"
#include "drivers/vfs_littlefs.h"
#include "drivers/vfs_sd.h"
#include "net/transfer_server.h"
#include "net/weather_sync.h"
#include "panels/panel_il3820.h"
#include "platform/platform_hal.h"
#include "platform/runtime_telemetry.h"
#include "progmem.h"
#include "config_store.h"
#if defined(INKSLIP_BRINGUP) && defined(FIRMWARE_TARGET_ESP8266)
#include "platform/bringup_esp8266.h"
#endif

#if defined(FIRMWARE_TARGET_ESP8266)
#define INKSLIP_LOGF(fmt, ...) Serial.printf_P(PSTR(fmt), ##__VA_ARGS__)
#else
#define INKSLIP_LOGF(fmt, ...) Serial.printf(fmt, ##__VA_ARGS__)
#endif

namespace {

// All large buffers zero-initialized in .bss (ADR-0011).
gfx::StaticFramebuffer<board::kDisplayWidth, board::kDisplayHeight> gFb;
drivers::BusManager gBus;
drivers::VfsLittleFs gLittleFs;
drivers::VfsSd gSd(gBus);
drivers::SensorDriver gSensors(gBus);
drivers::InputDriver gInput(gBus);
panels::PanelIl3820 gPanel(gBus);
vfs::MountTable gVfs;
runtime::AppRuntime gRuntime;
platform::RuntimeTelemetry gTelemetry;
gfx::EmergencyFont gEmergencyFont;
telemetry::Clock gClock;
telemetry::BatteryFilter gBatFilter;

gfx::FontRenderer makeFont() {
    const gfx::IFontSource* ui = gRuntime.uiFontSource();
    return gfx::FontRenderer(ui ? ui : static_cast<const gfx::IFontSource*>(&gEmergencyFont),
                             &gEmergencyFont);
}

inline uint8_t batteryPercentFromVolts(float v) {
    if (v <= 3.30f) return 0u;
    if (v >= 4.15f) return 100u;
    return static_cast<uint8_t>(((v - 3.30f) * 100.0f) / (4.15f - 3.30f));
}

bool applyBatterySample(runtime::AppState& st, const services::Config& cfg, float rawVolts) {
    if (!(rawVolts > 0.5f)) return false;
    const float volts = rawVolts + static_cast<float>(cfg.batteryCalibrationMv) / 1000.0f;
    st.batteryVolts = volts;
    st.batteryPct = batteryPercentFromVolts(volts);
    st.batteryValid = true;
    return true;
}

uint32_t gLastBatMs = 0;
uint32_t gLastSensorMs = 0;
bool gTransferStartPending = false;
bool gTransferStopPending = false;
bool gSdConfigured = false;
bool gAppliedSdEnabled = true;
uint8_t gAppliedSdMaxFreq = 0u;

uint32_t sdMaxFreqHz(uint8_t choice) {
    switch (static_cast<services::SdMaxFrequency>(choice)) {
        case services::SdMaxFrequency::k1MHz: return board::kSdFreqMidHz;
        case services::SdMaxFrequency::k400kHz: return board::kSdFreqLowHz;
        case services::SdMaxFrequency::k4MHz:
        default: return board::kSdFreqHighHz;
    }
}

void applySdConfiguration() {
    const services::Config& cfg = gRuntime.config();
    gSd.configure(gVfs, cfg.sdEnabled, sdMaxFreqHz(cfg.sdMaxFrequency), true);
    gSdConfigured = true;
    gAppliedSdEnabled = cfg.sdEnabled;
    gAppliedSdMaxFreq = cfg.sdMaxFrequency;
}
#if !defined(FIRMWARE_TARGET_ESP8266)
bool gLowPowerActive = false;
#endif

void handleEnterTransfer(void*) {
    // Defer network startup out of dispatchEvent/processCommands stack frames to loop() top level.
    gTransferStartPending = true;
    gTransferStopPending = false;
}

void handleExitTransfer(void*) {
    gTransferStartPending = false;
    gTransferStopPending = true;
}

bool syncUtcSeconds(void*, uint32_t utcSeconds) {
    const telemetry::DateTime utc = telemetry::DateTime::fromSeconds(utcSeconds);
    if (!utc.valid()) return false;
    const bool rtcOk = gSensors.writeRtcUtc(utc);
    gClock.sync(utc, rtcOk, platform::millisNow());
    // Keep the software clock usable, but report failed RTC persistence to the caller.
    return !board::kHasRtc || rtcOk;
}

bool screenSnapshot(void*, const uint8_t*& data, size_t& bytes, uint16_t& width, uint16_t& height) {
    gfx::Canvas canvas = gFb.makeCanvas();
    data = canvas.data();
    bytes = canvas.bufferBytes();
    width = canvas.physWidth();
    height = canvas.physHeight();
    return true;
}

core::Status prepareStandby(core::SleepReason reason, bool clearScreen) {
    // A long press can still be holding GPIO5 when it requests sleep.
    if (!gBus.waitSharedKeysReleased(1500u)) return core::Status::Fail(core::ErrorCode::kBusy);
    if (!gPanel.waitIdle(4500u)) return core::Status::Fail(core::ErrorCode::kTimeout);
    gfx::Canvas canvas = gFb.makeCanvas();
    if (clearScreen) {
        canvas.clear(true);
    } else {
        gfx::FontRenderer font = makeFont();
        apps::renderStandbyScreen(canvas, font, gRuntime.config(), gRuntime.state(), gVfs, reason);
    }
    if (!gPanel.flush(canvas.data(), canvas.physWidth(), canvas.physHeight(), false,
                      core::RefreshMode::kFullClean, canvas.bounds())) {
        return core::Status::Fail(core::ErrorCode::kIoError);
    }
    return gPanel.hibernate();  // Includes bounded completion of both RAM writes.
}

core::Status handleSleep(void*, core::SleepReason reason, bool clearScreen) {
    gLittleFs.finishReads();
    gTransferStartPending = false;
    gTransferStopPending = false;
    net::abortWeatherSync(gRuntime);
    net::stopTransfer();
    gSd.setReadOnly(true);
    auto status = prepareStandby(reason, clearScreen);
    if (!status.ok() && reason == core::SleepReason::kLowBattery) {
        (void)gPanel.hibernate();  // Last bounded attempt before emergency sleep.
    }
    if ((status.ok() || reason == core::SleepReason::kLowBattery) && !gSd.end()) {
        status = core::Status::Fail(core::ErrorCode::kBusy);
    }
    if (!status.ok()) {
        Serial.println(F("standby failed"));
        if (reason != core::SleepReason::kLowBattery) return status;
        gRuntime.recordError(status);
    }
    gBus.stopSpi();
    gTelemetry.report(gRuntime, gPanel, gSd, millis(), true);
    Serial.flush();
    platform::deepSleepForever();
    return core::Status::Ok();
}

void handleReboot(void*) { platform::reboot(); }

void handleConfigChanged(void*) {
    gInput.setRightKeyMode(gRuntime.config().rightKeyPin);
}

}  // namespace

void setup() {
    platform::earlyInit();
    platform::initSerial(board::kSerialTxOnly ? 74880u : 115200u, board::kSerialTxOnly);
#if defined(FIRMWARE_TARGET_ESP8266)
    Serial.printf_P(PSTR("InkSlip reset=%s flashHz=%u mode=%u sketch=%u ota=%u\n"),
                    services::resetReasonTag(static_cast<services::ResetReason>(platform::resetReasonCode())),
                    ESP.getFlashChipSpeed(), ESP.getFlashChipMode(), ESP.getSketchSize(), ESP.getFreeSketchSpace());
#endif
    gBus.init(0u);

    if (gLittleFs.begin()) gVfs.mount("/", &gLittleFs, false);

    runtime::RuntimeHooks hooks{};
    hooks.microsNow = []() -> uint32_t { return micros(); };
    hooks.onSleep = handleSleep;
    hooks.onEnterTransfer = handleEnterTransfer;
    hooks.onExitTransfer = handleExitTransfer;
    hooks.onSyncUtcSeconds = syncUtcSeconds;
    hooks.onScreenSnapshot = screenSnapshot;
    hooks.onReboot = handleReboot;
    hooks.onConfigChanged = handleConfigChanged;
    hooks.onRequestWeatherSync = [](void*, bool manual) {
        net::requestWeatherSync(gRuntime, manual, platform::millisNow());
    };

    gRuntime.init(&gVfs, board::kBoardCaps, hooks);
    gRuntime.setTelemetry(&gTelemetry);
    gRuntime.setSdStorage(&gSd);
    runtime::BoardInfo boardInfo;
    platform::fillBoardInfo(boardInfo);
    gRuntime.setBoardInfo(boardInfo);
    const uint32_t sdStart = millis();
    applySdConfiguration();
    const uint32_t sdMs = millis() - sdStart;
    (void)gRuntime.reloadUiFont(true);  // pick up a UI font stored on SD if initial open failed
    const bool fresh = gLittleFs.isMounted() && !gVfs.exists(vfs::kConfigPath) &&
                       !gVfs.exists(vfs::kConfigBackupPath);
    const bool configOk = fresh ? services::ConfigStore::save(gVfs, gRuntime.config())
                                : gRuntime.loadedConfig();
    INKSLIP_LOGF("fs=%u new=%u config=%u sd=%u parts=%u sdHz=%u sdInitMs=%u fontBytes=%u\n",
                 gLittleFs.isMounted(), fresh, configOk, gSd.anyMounted(),
                 unsigned(gSd.partitionCount()), unsigned(gSd.mountHz()), unsigned(sdMs),
                 unsigned(gVfs.stat(vfs::kSystemDefaultFont).size));
    gTelemetry.report(gRuntime, gPanel, gSd, millis(), true);
    gRuntime.setResetReason(static_cast<services::ResetReason>(platform::resetReasonCode()));
    apps::registerAllApps(gRuntime);
    gInput.setRightKeyMode(gRuntime.config().rightKeyPin);

    telemetry::DateTime rtcUtc{};
    const uint32_t nowMs = platform::millisNow();
    if (gSensors.readRtcUtc(rtcUtc)) {
        gClock.sync(rtcUtc, true, nowMs);
    }

    const bool panelOk = gPanel.init();
    INKSLIP_LOGF("rtc=%u panelInit=%u\n", gClock.onRtc(), panelOk);

    // Populate all status sources before the first draw so e-ink renders the
    // complete SystemBar/ReaderStatusBar once instead of revealing items across
    // later refreshes as clock ticks and battery samples arrive.
    {
        auto& st = gRuntime.mutableState();
        gClock.advance(nowMs);
        st.sdMounted = gSd.anyMounted();
        st.timeValid = gClock.valid();
        st.rtcBacked = gClock.onRtc();
        if (st.timeValid) st.utcSeconds = gClock.now().seconds();
        float bootBattery = 0.0f;
        if (gSensors.readBatteryVolts(bootBattery) &&
            applyBatterySample(st, gRuntime.config(), bootBattery)) {
            // Seed the averaging filter with the displayed sample so the next
            // published value needs two scheduled samples instead of three.
            float discarded = 0.0f;
            (void)gBatFilter.add(bootBattery, discarded);
        }
        float bootTemp = 0.0f, bootHumi = 0.0f;
        const bool bootIndoorOk = gSensors.readIndoor(bootTemp, bootHumi);
        gRuntime.recordIndoorReading(bootIndoorOk, bootTemp, bootHumi);
    }

    gfx::Canvas canvas = gFb.makeCanvas();
    canvas.clear(true);
    gRuntime.start(canvas.bounds(), nowMs);
    if (!configOk) {
        char cfgMsg[28];
        INKSLIP_PGM_STRNCPY(cfgMsg, INKSLIP_PSTR("Check LittleFS / config"), sizeof(cfgMsg) - 1u);
        cfgMsg[sizeof(cfgMsg) - 1u] = '\0';
        gRuntime.compositor().showToast(cfgMsg, nowMs, 4000u);
    }
    gfx::FontRenderer font = makeFont();
    gRuntime.render(canvas, font, gPanel);
    gLittleFs.finishReads();
    gTelemetry.report(gRuntime, gPanel, gSd, millis(), true);
}

void loop() {
    const uint32_t nowMs = platform::millisNow();
#if defined(INKSLIP_BRINGUP) && defined(FIRMWARE_TARGET_ESP8266)
    platform::runBringupStep(gRuntime, gVfs, gSd, nowMs);
#endif
    bool keyDown = false;
    const core::Action act = gInput.poll(nowMs, keyDown);
    if (act != core::Action::kNone) {
        INKSLIP_LOGF("action=%u rightPin=%u\n", unsigned(act), gBus.rightKeyPin());
        gRuntime.dispatchEvent(core::Event::makeAction(act, nowMs));
    }

    auto& st = gRuntime.mutableState();
    st.sdMounted = gSd.anyMounted();
    gClock.advance(nowMs);
    st.timeValid = gClock.valid();
    st.rtcBacked = gClock.onRtc();
    if (st.timeValid) st.utcSeconds = gClock.now().seconds();

    if (gTransferStopPending) {
        gTransferStopPending = false;
        gSd.setReadOnly(true);
        net::stopTransfer();
    } else if (gTransferStartPending) {
        gTransferStartPending = false;
        net::abortWeatherSync(gRuntime);
        gSd.refresh();
        gSd.setReadOnly(false);
        (void)net::startTransfer(gRuntime, nowMs);  // failure toasts and queues kExitTransfer
    }
    gSd.retryPendingAbort();
    net::tickTransfer(nowMs);
    net::tickWeatherSync(gRuntime, nowMs);
    if (!gTransferStartPending && !gTransferStopPending && !net::transferActive()) {
        const services::Config& cfg = gRuntime.config();
        if (!gSdConfigured || gAppliedSdEnabled != cfg.sdEnabled ||
            gAppliedSdMaxFreq != cfg.sdMaxFrequency) {
            applySdConfiguration();
        }
    }

    const bool panelBusy = gPanel.isBusy();
    const services::IdlePowerPlan plan = gRuntime.computePowerPlan(nowMs, keyDown || panelBusy);
    if (!panelBusy && nowMs - gLastBatMs >= plan.batteryIntervalMs) {
        gLastBatMs = nowMs;
        float rawV = 0.0f, avgV = 0.0f;
        if (gSensors.readBatteryVolts(rawV) && gBatFilter.add(rawV, avgV) &&
            applyBatterySample(st, gRuntime.config(), avgV)) {
            if (st.batteryVolts < board::kBatteryLowSleepVolt) {
                gRuntime.commands().push(core::Command::sleep(core::SleepReason::kLowBattery));
                gRuntime.processCommands();
            }
        }
    }
    if (!panelBusy && nowMs - gLastSensorMs >= plan.sensorIntervalMs) {
        gLastSensorMs = nowMs;
        float t = 0.0f, h = 0.0f;
        const bool ok = gSensors.readIndoor(t, h);
        gRuntime.recordIndoorReading(ok, t, h);
    }

    gRuntime.tick(nowMs);
    gfx::Canvas canvas = gFb.makeCanvas();
    gfx::FontRenderer font = makeFont();
    // A failed BUSY wait must not trigger back-to-back reset/refresh cycles.
    static uint32_t failedAt = 0;
    static bool retryPending = false;
    core::RefreshMode refresh = core::RefreshMode::kNone;
    const bool wasBusy = gPanel.isBusy();
    if (!keyDown && (!retryPending || nowMs - failedAt >= 5000u)) {
        const auto failures = gRuntime.compositor().flushFailureCount();
        refresh = gRuntime.render(canvas, font, gPanel);
        retryPending = failures != gRuntime.compositor().flushFailureCount();
        if (retryPending) failedAt = millis();
    }
    const bool busyDone = wasBusy && !gPanel.isBusy();
    const bool changed = refresh != core::RefreshMode::kNone || act != core::Action::kNone || busyDone;
#if defined(INKSLIP_BRINGUP) && defined(FIRMWARE_TARGET_ESP8266)
    if (changed && gRuntime.currentPhase() == core::RuntimePhase::kReading) {
        auto* reader = static_cast<apps::ReaderScreen*>(gRuntime.topScreen());
        Serial.printf_P(PSTR("offset=%u readError=%u ext=%u\n"), reader->currentOffset(),
                        reader->hasReadError(), gRuntime.arena().reader()->externalFont.isOpen());
    }
#endif
    gLittleFs.finishReads();
    const bool stillBusy = gPanel.isBusy() || net::weatherSyncActive();
#if defined(FIRMWARE_TARGET_ESP8266)
    // Core 3.1.2 restores F_CPU before every loop(). Slow only the idle wait,
    // after all timing-sensitive SPI, I2C, panel and filesystem work is done.
    if (plan.cpuLowPower && !stillBusy) platform::setCpuLowPower(true);
#else
    const bool wantLowPower = plan.cpuLowPower && !stillBusy;
    if (wantLowPower != gLowPowerActive) {
        gLowPowerActive = wantLowPower;
        platform::setCpuLowPower(gLowPowerActive);
    }
#endif
    gTelemetry.report(gRuntime, gPanel, gSd, nowMs, changed);
    platform::delayMs(stillBusy ? 10u : plan.pollDelayMs);
}
#endif

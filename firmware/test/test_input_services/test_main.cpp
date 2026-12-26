#include <unity.h>

#include <cstdio>
#include <cstring>

#include "auto_turn.h"
#include "config_store.h"
#include "fhs_paths.h"
#include "i18n_generated.h"
#include "key_state_machine.h"
#include "keymap.h"
#include "lunar_calendar.h"
#include "memo_slip.h"
#include "mount_table.h"
#include "power_policy.h"
#include "reading_run.h"
#include "record_store.h"
#include "resource_package.h"
#include "telemetry.h"
#include "weather_cache.h"
#include "weather_provider.h"
#include "api_codecs.h"
#include "wifi_history.h"

namespace {

// Reusable zero-heap in-memory VFS backend for streaming ConfigStore & RecordStore tests.
class MemVfs final : public core::IVfsBackend {
public:
    static constexpr size_t kMaxNodes = 16;
    static constexpr size_t kMaxBytes = 2048;
    bool failConfigPublish = false;

    bool isMounted() const override { return true; }
    bool isReadOnly() const override { return false; }

    core::VfsStat stat(const char* relPath) const override {
        const int idx = find(relPath);
        if (idx < 0) return {};
        return {nodes_[idx].size, true, false, false};
    }

    size_t readAt(const char* relPath, uint32_t offset, uint8_t* dst, size_t len) const override {
        const int idx = find(relPath);
        if (idx < 0 || offset >= nodes_[idx].size) return 0u;
        const size_t avail = nodes_[idx].size - offset;
        const size_t n = len < avail ? len : avail;
        std::memcpy(dst, nodes_[idx].data + offset, n);
        return n;
    }

    bool writeAll(const char* relPath, const uint8_t* data, size_t len) override {
        if (len > kMaxBytes) return false;
        int idx = find(relPath);
        if (idx < 0) {
            idx = alloc();
            if (idx < 0) return false;
            std::snprintf(nodes_[idx].path, sizeof(nodes_[idx].path), "%s", relPath);
        }
        nodes_[idx].used = true;
        nodes_[idx].size = static_cast<uint32_t>(len);
        if (len > 0u) std::memcpy(nodes_[idx].data, data, len);
        return true;
    }

    core::IStreamWriter* openWriteStream(const char* relPath) override {
        writer_.begin(this, relPath);
        return &writer_;
    }

    bool mkdir(const char*) override { return true; }
    bool remove(const char* relPath) override {
        const int idx = find(relPath);
        if (idx < 0) return false;
        nodes_[idx] = {};
        return true;
    }

    bool rename(const char* oldRelPath, const char* newRelPath) override {
        if (failConfigPublish && std::strcmp(oldRelPath, vfs::kConfigTmpPath) == 0 &&
            std::strcmp(newRelPath, vfs::kConfigPath) == 0) return false;
        const int idx = find(oldRelPath);
        if (idx < 0) return false;
        const int dst = find(newRelPath);
        if (dst >= 0 && dst != idx) nodes_[dst] = {};
        std::snprintf(nodes_[idx].path, sizeof(nodes_[idx].path), "%s", newRelPath);
        return true;
    }

    size_t listDir(const char*, core::VfsDirEntry*, size_t) const override { return 0u; }
    core::StorageStats storageStats() const override { return {kMaxNodes * kMaxBytes, 0u, true, false}; }

private:
    struct Node {
        bool used = false;
        uint32_t size = 0;
        char path[96]{};
        uint8_t data[kMaxBytes]{};
    };

    class Writer final : public core::IStreamWriter {
    public:
        void begin(MemVfs* owner, const char* path) {
            owner_ = owner;
            len_ = 0;
            active_ = true;
            std::snprintf(path_, sizeof(path_), "%s", path);
        }
        bool write(const uint8_t* data, size_t len) override {
            if (!active_ || len_ + len > kMaxBytes) return false;
            std::memcpy(buf_ + len_, data, len);
            len_ += len;
            return true;
        }
        bool commit() override {
            if (!active_ || !owner_) return false;
            active_ = false;
            return owner_->writeAll(path_, buf_, len_);
        }
        void abort() override {
            active_ = false;
            len_ = 0;
        }

    private:
        MemVfs* owner_ = nullptr;
        char path_[96]{};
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
    Writer writer_{};
};

}  // namespace

void setUp() {}
void tearDown() {}

void test_input_state_machine_and_keymaps() {
    input::KeyStateMachine sm;
    const input::Keymap dual = input::Keymap::dualKeyBoard();

    // 1. Short bounce (< 25ms) is ignored
    TEST_ASSERT_FALSE(sm.update(input::RawKeyId::kMid, true, 100u).valid());
    TEST_ASSERT_FALSE(sm.update(input::RawKeyId::kMid, false, 115u).valid());
    TEST_ASSERT_FALSE(sm.update(input::RawKeyId::kMid, false, 150u).valid());

    // 2. Short press (100ms) -> dualKeyBoard translates to Action::kPrev
    TEST_ASSERT_FALSE(sm.update(input::RawKeyId::kMid, true, 200u).valid());
    TEST_ASSERT_FALSE(sm.update(input::RawKeyId::kMid, true, 230u).valid());  // debounced down
    TEST_ASSERT_TRUE(sm.isKeyDown(input::RawKeyId::kMid));
    TEST_ASSERT_FALSE(sm.update(input::RawKeyId::kMid, false, 330u).valid());
    const auto evShort = sm.update(input::RawKeyId::kMid, false, 360u);  // debounced up
    TEST_ASSERT_TRUE(evShort.valid());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(input::RawPressKind::kShort),
                            static_cast<uint8_t>(evShort.kind));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::Action::kPrev),
                            static_cast<uint8_t>(dual.translate(evShort)));

    // 3. Long press (900ms) -> Action::kConfirm on Right key
    TEST_ASSERT_FALSE(sm.update(input::RawKeyId::kRight, true, 1000u).valid());
    TEST_ASSERT_FALSE(sm.update(input::RawKeyId::kRight, true, 1030u).valid());
    TEST_ASSERT_FALSE(sm.update(input::RawKeyId::kRight, false, 1900u).valid());
    const auto evLong = sm.update(input::RawKeyId::kRight, false, 1930u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(input::RawPressKind::kLong),
                            static_cast<uint8_t>(evLong.kind));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::Action::kConfirm),
                            static_cast<uint8_t>(dual.translate(evLong)));

    // 4. Hold2s fires immediately at >= 2000ms without re-firing on release
    TEST_ASSERT_FALSE(sm.update(input::RawKeyId::kRight, true, 3000u).valid());
    TEST_ASSERT_FALSE(sm.update(input::RawKeyId::kRight, true, 3030u).valid());
    const auto evHold = sm.update(input::RawKeyId::kRight, true, 5040u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(input::RawPressKind::kHold2s),
                            static_cast<uint8_t>(evHold.kind));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::Action::kQuickHold),
                            static_cast<uint8_t>(dual.translate(evHold)));
    TEST_ASSERT_FALSE(sm.update(input::RawKeyId::kRight, false, 5100u).valid());
    TEST_ASSERT_FALSE(sm.update(input::RawKeyId::kRight, false, 5140u).valid());

    // 5. Four-key board maps Aux1 Short -> kConfirm
    const input::Keymap four = input::Keymap::fourKeyBoard();
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(core::Action::kConfirm),
        static_cast<uint8_t>(four.translate({input::RawKeyId::kAux1, input::RawPressKind::kShort, 0u})));
}

void test_streaming_config_store_roundtrip_and_backup_recovery() {
    MemVfs backend;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &backend, false));

    services::Config cfg{};
    services::configInitDefaults(cfg);
    cfg.readingFontSizePx = 18;
    cfg.readingOrientation = static_cast<uint8_t>(services::Orientation::kPortrait);
    cfg.utcOffsetMinutes = 480;
    std::snprintf(cfg.wifiSsid, sizeof(cfg.wifiSsid), "HomeWiFi");
    std::snprintf(cfg.lastBookPath, sizeof(cfg.lastBookPath), "/mnt/mmcblk0p1/books/three-body.txt");
    cfg.lastBookOffset = 12345u;

    // Save v1, then save v2 so .bak holds v1
    TEST_ASSERT_TRUE(services::ConfigStore::save(vfs, cfg));

    services::Config loaded{};
    TEST_ASSERT_TRUE(services::ConfigStore::load(vfs, loaded));
    TEST_ASSERT_EQUAL_UINT8(18u, loaded.readingFontSizePx);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::Orientation::kPortrait), loaded.readingOrientation);
    TEST_ASSERT_EQUAL_INT16(480, loaded.utcOffsetMinutes);
    TEST_ASSERT_EQUAL_STRING("HomeWiFi", loaded.wifiSsid);
    TEST_ASSERT_EQUAL_STRING("/mnt/mmcblk0p1/books/three-body.txt", loaded.lastBookPath);
    TEST_ASSERT_EQUAL_UINT32(12345u, loaded.lastBookOffset);

    // Save modified copy so previous valid copy moves to /etc/config.cfg.bak
    cfg.readingFontSizePx = 20;
    TEST_ASSERT_TRUE(services::ConfigStore::save(vfs, cfg));

    // Corrupt primary /etc/config.cfg -> must transparently recover readingFontSizePx=18 from .bak
    const uint8_t junk[] = "# version=2\nreadingFontSizePx=24\n# crc=deadbeef\n";
    TEST_ASSERT_TRUE(vfs.writeAll(vfs::kConfigPath, junk, sizeof(junk) - 1u));

    services::Config recovered{};
    TEST_ASSERT_TRUE(services::ConfigStore::load(vfs, recovered));
    TEST_ASSERT_EQUAL_UINT8(18u, recovered.readingFontSizePx);
}

void test_config_save_preserves_backup_when_primary_has_invalid_fields() {
    MemVfs backend;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &backend, false));

    services::Config good{};
    services::configInitDefaults(good);
    good.readingFontSizePx = 18;
    TEST_ASSERT_TRUE(services::ConfigStore::save(vfs, good));
    good.readingFontSizePx = 20;
    TEST_ASSERT_TRUE(services::ConfigStore::save(vfs, good));

    // The primary has a valid CRC but an invalid schema value. It must not
    // replace the last loadable backup if publishing the next config fails.
    constexpr char kInvalidData[] = "# version=5\nreadingFontSizePx=13\n";
    uint32_t crc = 2166136261u;
    for (const char ch : kInvalidData) {
        if (ch == '\0') break;
        crc ^= static_cast<uint8_t>(ch);
        crc *= 16777619u;
    }
    char invalidConfig[96]{};
    const int len = std::snprintf(invalidConfig, sizeof(invalidConfig),
                                  "%s# crc=%08lx\n", kInvalidData,
                                  static_cast<unsigned long>(crc));
    TEST_ASSERT_GREATER_THAN_INT(0, len);
    TEST_ASSERT_TRUE(vfs.writeAll(vfs::kConfigPath,
                                  reinterpret_cast<const uint8_t*>(invalidConfig),
                                  static_cast<size_t>(len)));

    backend.failConfigPublish = true;
    good.readingFontSizePx = 24;
    TEST_ASSERT_FALSE(services::ConfigStore::save(vfs, good));
    backend.failConfigPublish = false;

    services::Config recovered{};
    TEST_ASSERT_TRUE(services::ConfigStore::load(vfs, recovered));
    TEST_ASSERT_EQUAL_UINT8(18u, recovered.readingFontSizePx);
}

void test_weather_and_memo_slip_dual_copy_stores() {
    MemVfs backend;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &backend, false));

    // WeatherStore
    vfs::VfsRecordStore weatherRec(vfs, vfs::kWeatherStatePath);
    services::WeatherSnapshot snap{};
    snap.tempTenths = 235;
    snap.minTenths = 180;
    snap.maxTenths = 260;
    snap.humidityPct = 62;
    snap.condCode = static_cast<uint8_t>(services::WeatherCondCode::kClear);
    std::snprintf(snap.city, sizeof(snap.city), "Shanghai");
    std::snprintf(snap.condition, sizeof(snap.condition), "Clear");
    TEST_ASSERT_TRUE(services::WeatherStore::save(weatherRec, snap));

    services::WeatherSnapshot loadedSnap{};
    TEST_ASSERT_TRUE(services::WeatherStore::load(weatherRec, loadedSnap));
    TEST_ASSERT_EQUAL_INT16(235, loadedSnap.tempTenths);
    TEST_ASSERT_EQUAL_STRING("Shanghai", loadedSnap.city);

    char sumBuf[64];
    char detBuf[96];
    services::WeatherStore::formatSummary(loadedSnap, sumBuf, sizeof(sumBuf), false, nullptr);
    services::WeatherStore::formatDetail(loadedSnap, detBuf, sizeof(detBuf), false, nullptr);
    TEST_ASSERT_TRUE(std::strstr(sumBuf, "24\xC2\xB0" "C") != nullptr);
    TEST_ASSERT_TRUE(std::strstr(detBuf, "18~26\xC2\xB0" "C") != nullptr);

    // MemoSlipStore
    vfs::VfsRecordStore memoRec(vfs, vfs::kMemoSlipStatePath);
    services::MemoSlip slip{};
    std::snprintf(slip.title, sizeof(slip.title), "Desk Note");
    std::snprintf(slip.body, sizeof(slip.body), "Back at 14:30");
    std::snprintf(slip.qrPayload, sizeof(slip.qrPayload), "https://example.com");
    TEST_ASSERT_TRUE(services::MemoSlipStore::save(memoRec, slip));

    services::MemoSlip loadedSlip{};
    TEST_ASSERT_TRUE(services::MemoSlipStore::load(memoRec, loadedSlip));
    TEST_ASSERT_EQUAL_STRING("Desk Note", loadedSlip.title);
    TEST_ASSERT_EQUAL_STRING("Back at 14:30", loadedSlip.body);
    TEST_ASSERT_EQUAL_STRING("https://example.com", loadedSlip.qrPayload);
}

void test_lunar_telemetry_and_power_policy() {
    // Chinese Spring Festival 2026-02-17 (Lunar 2026-01-01)
    telemetry::DateTime cny{};
    cny.year = 2026;
    cny.month = 2;
    cny.day = 17;
    const services::LunarDate lunar = services::gregorianToLunar(cny);
    TEST_ASSERT_TRUE(lunar.valid);
    TEST_ASSERT_EQUAL_UINT8(1u, lunar.month);
    TEST_ASSERT_EQUAL_UINT8(1u, lunar.day);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::LunarFestivalId::kSpring),
                            static_cast<uint8_t>(services::lunarFestivalOf(lunar)));

    // SHT30 CRC + decoding
    const uint16_t rawT = 0x6666u;  // ~25 C
    const uint16_t rawH = 0x8000u;  // 50 %RH
    const uint8_t frame[6] = {
        static_cast<uint8_t>(rawT >> 8), static_cast<uint8_t>(rawT & 0xFF),
        telemetry::shtCrc(static_cast<uint8_t>(rawT >> 8), static_cast<uint8_t>(rawT & 0xFF)),
        static_cast<uint8_t>(rawH >> 8), static_cast<uint8_t>(rawH & 0xFF),
        telemetry::shtCrc(static_cast<uint8_t>(rawH >> 8), static_cast<uint8_t>(rawH & 0xFF)),
    };
    const auto env = telemetry::decodeSht(frame);
    TEST_ASSERT_TRUE(env.valid);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 25.0f, env.tempC);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 50.0f, env.humiPct);

    // PowerPolicy timeout & idle plan
    TEST_ASSERT_EQUAL_UINT32(0u, services::idleTimeoutMs(core::SleepPolicy::kDesk, 10u));
    TEST_ASSERT_EQUAL_UINT32(0u, services::idleTimeoutMs(core::SleepPolicy::kTransfer, 10u));
    TEST_ASSERT_EQUAL_UINT32(600000u, services::idleTimeoutMs(core::SleepPolicy::kReader, 10u));
    TEST_ASSERT_EQUAL_UINT32(300000u, services::idleTimeoutMs(core::SleepPolicy::kFiles, 10u));
    TEST_ASSERT_EQUAL_UINT32(180000u, services::idleTimeoutMs(core::SleepPolicy::kMenu, 10u));

    const auto plan = services::computeIdlePowerPlan(core::SleepPolicy::kDesk, 65000u,
                                                     true, false, false, false);
    TEST_ASSERT_TRUE(plan.cpuLowPower);
    TEST_ASSERT_EQUAL_UINT16(25u, plan.pollDelayMs);
    TEST_ASSERT_EQUAL_UINT32(60000u, plan.sensorIntervalMs);
}

void test_resource_package_validation_space_and_atomic_recovery() {
    MemVfs backend;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &backend, false));

    // Build a minimal valid 1-glyph .rfnt v1 package in RAM
    uint8_t rfnt[sizeof(gfx::RfntHeader) + sizeof(gfx::RfntGlyphEntry) + 12u]{};
    gfx::RfntHeader hdr{};
    std::memcpy(hdr.magic, "RFNT", 4);
    hdr.version = 1u;
    hdr.pixelSize = 12u;
    hdr.lineHeight = 14u;
    hdr.ascent = 12u;
    hdr.glyphCount = 1u;
    std::memcpy(rfnt, &hdr, sizeof(hdr));
    gfx::RfntGlyphEntry ent{};
    ent.codepoint = 'A';
    ent.bitmapOffset = sizeof(gfx::RfntHeader) + sizeof(gfx::RfntGlyphEntry);
    ent.width = 6u;
    ent.height = 12u;
    ent.advanceX = 6u;
    ent.offsetY = 0;
    std::memcpy(rfnt + sizeof(hdr), &ent, sizeof(ent));
    const uint32_t validCrc = core::checksum32(rfnt, sizeof(rfnt));

    // 1. Space pre-flight check catches oversized payloads before writing
    const core::Status tooBig = services::ResourcePackageValidator::checkUploadSpace(
        vfs, "/", static_cast<uint32_t>(MemVfs::kMaxNodes * MemVfs::kMaxBytes));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::ErrorCode::kNoSpace),
                            static_cast<uint8_t>(tooBig.code));
    TEST_ASSERT_TRUE(services::ResourcePackageValidator::checkUploadSpace(vfs, "/", sizeof(rfnt)).ok());

    // 2. Valid staged font validates and activates atomically
    TEST_ASSERT_TRUE(vfs.writeAll("/usr/fonts/.fusion12.tmp", rfnt, sizeof(rfnt)));
    TEST_ASSERT_TRUE(services::ResourcePackageValidator::installValidatedFont(
                         vfs, "/usr/fonts/.fusion12.tmp", vfs::kSystemDefaultFont, sizeof(rfnt), validCrc)
                         .ok());
    TEST_ASSERT_TRUE(vfs.exists(vfs::kSystemDefaultFont));
    TEST_ASSERT_FALSE(vfs.exists("/usr/fonts/.fusion12.tmp"));

    // 3. Corrupt / wrong-CRC staged upload is rejected, cleaned up, and preserves existing font!
    uint8_t badRfnt[sizeof(rfnt)];
    std::memcpy(badRfnt, rfnt, sizeof(rfnt));
    badRfnt[sizeof(rfnt) - 1u] ^= 0xFFu;
    TEST_ASSERT_TRUE(vfs.writeAll("/usr/fonts/.fusion12.tmp", badRfnt, sizeof(badRfnt)));
    const core::Status badSt = services::ResourcePackageValidator::installValidatedFont(
        vfs, "/usr/fonts/.fusion12.tmp", vfs::kSystemDefaultFont, sizeof(rfnt), validCrc);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(core::ErrorCode::kCorrupted),
                            static_cast<uint8_t>(badSt.code));
    TEST_ASSERT_FALSE(vfs.exists("/usr/fonts/.fusion12.tmp"));
    // Existing valid target font must still pass CRC validation!
    TEST_ASSERT_TRUE(services::ResourcePackageValidator::validateRfntFile(
                         vfs, vfs::kSystemDefaultFont, sizeof(rfnt), validCrc)
                         .ok());
}

void test_i18n_catalog_lookup_and_locale_helpers() {
    using namespace services::i18n;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(Lang::kZhCn),
                            static_cast<uint8_t>(langFromLocale("zh-CN")));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(Lang::kZhCn),
                            static_cast<uint8_t>(langFromLocale("zh_TW")));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(Lang::kEn),
                            static_cast<uint8_t>(langFromLocale("en-US")));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(Lang::kZhCn),
                            static_cast<uint8_t>(langFromLocale("fr-FR")));
    TEST_ASSERT_EQUAL_STRING("zh-CN", localeCode(Lang::kZhCn));
    TEST_ASSERT_EQUAL_STRING("en", localeCode(Lang::kEn));
    TEST_ASSERT_TRUE(localeShowLunar(Lang::kZhCn));
    TEST_ASSERT_FALSE(localeShowLunar(Lang::kEn));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(Lang::kEn),
                            static_cast<uint8_t>(nextLang(Lang::kZhCn)));
    TEST_ASSERT_EQUAL_STRING("设置", tr(Lang::kZhCn, StrId::kSettingsTitle));
    TEST_ASSERT_EQUAL_STRING("Settings", tr(Lang::kEn, StrId::kSettingsTitle));
    TEST_ASSERT_EQUAL_STRING("晴", weatherConditionName(Lang::kZhCn, 1u));
    TEST_ASSERT_EQUAL_STRING("Clear", weatherConditionName(Lang::kEn, 1u));
    TEST_ASSERT_EQUAL_STRING("今天", weatherDaySlotName(Lang::kZhCn, 1u));
    TEST_ASSERT_EQUAL_STRING("Today", weatherDaySlotName(Lang::kEn, 1u));

    uint8_t buf[32]{};
    const size_t n = readSampleBookBody(Lang::kEn, 0u, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_UINT(sizeof(buf), n);
}

void test_config_v4_migrates_to_v5_with_legacy_keys() {
    MemVfs backend;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &backend, false));

    char body[256];
    std::snprintf(body, sizeof(body),
                  "# version=4\n"
                  "fontPixelSize=18\n"
                  "activeFontPath=/fonts/legacy.rfnt\n"
                  "layout=compact\n"
                  "showSystemBar=false\n"
                  "timeRegion=Europe/Berlin\n"
                  "wifiPass=legacy-secret\n");
    uint32_t crc = 2166136261u;
    for (const char* p = body; *p; ++p) {
        crc ^= static_cast<uint8_t>(*p);
        crc *= 16777619u;
    }
    char full[320];
    const int n = std::snprintf(full, sizeof(full), "%s# crc=%08lx\n",
                                body, static_cast<unsigned long>(crc));
    TEST_ASSERT_GREATER_THAN_INT(0, n);
    TEST_ASSERT_TRUE(vfs.writeAll(vfs::kConfigPath,
                                  reinterpret_cast<const uint8_t*>(full),
                                  static_cast<size_t>(n)));

    services::Config loaded{};
    TEST_ASSERT_TRUE(services::ConfigStore::load(vfs, loaded));
    TEST_ASSERT_EQUAL_UINT8(18u, loaded.readingFontSizePx);
    TEST_ASSERT_EQUAL_STRING("/fonts/legacy.rfnt", loaded.readingFontPath);
    TEST_ASSERT_EQUAL_STRING("", loaded.uiFontPath);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::LayoutPreset::kCompact), loaded.readingLayout);
    TEST_ASSERT_FALSE(loaded.readerStatusBarEnabled);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::TimeRegion::kBerlin), loaded.timeRegion);
    TEST_ASSERT_EQUAL_STRING("legacy-secret", loaded.wifiPassword);
    TEST_ASSERT_TRUE(loaded.sdEnabled);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::SdMaxFrequency::k4MHz), loaded.sdMaxFrequency);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::FileManagerMode::kSimple),
                            loaded.fileManagerMode);

    TEST_ASSERT_TRUE(services::ConfigStore::save(vfs, loaded));
    char header[16]{};
    TEST_ASSERT_EQUAL_UINT(sizeof(header), vfs.readAt(vfs::kConfigPath, 0u,
                                                      reinterpret_cast<uint8_t*>(header),
                                                      sizeof(header)));
    TEST_ASSERT_EQUAL_INT(0, std::strncmp(header, "# version=5", 11));
}

void test_wifi_history_limit_selection_forget_and_record_persistence() {
    services::WifiHistory h;
    h.reset();
    TEST_ASSERT_TRUE(h.structureValid());
    TEST_ASSERT_TRUE(h.remember("Alpha", "passA"));
    TEST_ASSERT_TRUE(h.remember("Bravo", ""));
    TEST_ASSERT_TRUE(h.remember("Charlie", "passC"));
    TEST_ASSERT_TRUE(h.remember("Delta", "passD"));
    TEST_ASSERT_EQUAL_UINT8(4u, h.count);
    TEST_ASSERT_TRUE(h.select("Charlie"));
    TEST_ASSERT_EQUAL_STRING("Charlie", h.active()->ssid);
    TEST_ASSERT_EQUAL_STRING("passC", h.active()->pass);

    // Adding a fifth network evicts the oldest non-active entry, never the selected one.
    TEST_ASSERT_TRUE(h.remember("Echo", "passE"));
    TEST_ASSERT_EQUAL_UINT8(4u, h.count);
    TEST_ASSERT_EQUAL_INT(-1, h.find("Alpha"));
    TEST_ASSERT_TRUE(h.find("Echo") >= 0);
    TEST_ASSERT_EQUAL_STRING("Charlie", h.active()->ssid);
    TEST_ASSERT_TRUE(h.remember("Delta", "newD"));
    TEST_ASSERT_EQUAL_UINT8(4u, h.count);  // still four entries, updated in place
    TEST_ASSERT_EQUAL_STRING("newD", h.entries[h.find("Delta")].pass);
    TEST_ASSERT_FALSE(h.select("Missing"));
    TEST_ASSERT_FALSE(h.forget("Missing"));
    TEST_ASSERT_TRUE(h.forget("Charlie"));
    TEST_ASSERT_EQUAL_UINT8(services::WifiHistory::kNoActive, h.activeIndex);
    TEST_ASSERT_TRUE(h.active() == nullptr);
    TEST_ASSERT_FALSE(h.remember("bad\nssid", "x"));
    TEST_ASSERT_FALSE(h.remember("ok", "bad\npass"));

    // Evicting when full with kNoActive must keep activeIndex == kNoActive and structureValid().
    services::WifiHistory noActive;
    noActive.reset();
    TEST_ASSERT_TRUE(noActive.remember("N1", "p1"));
    TEST_ASSERT_TRUE(noActive.remember("N2", "p2"));
    TEST_ASSERT_TRUE(noActive.remember("N3", "p3"));
    TEST_ASSERT_TRUE(noActive.remember("N4", "p4"));
    TEST_ASSERT_EQUAL_UINT8(services::WifiHistory::kNoActive, noActive.activeIndex);
    TEST_ASSERT_TRUE(noActive.remember("N5", "p5"));
    TEST_ASSERT_EQUAL_UINT8(services::WifiHistory::kNoActive, noActive.activeIndex);
    TEST_ASSERT_TRUE(noActive.structureValid());
    TEST_ASSERT_EQUAL_INT(-1, noActive.find("N1"));
    TEST_ASSERT_TRUE(noActive.find("N5") >= 0);

    // Persist and recover from the primary copy; corrupt primary falls back to .bak.
    MemVfs backend;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &backend, false));
    vfs::VfsRecordStore store(vfs, vfs::kWifiHistoryStatePath);
    TEST_ASSERT_TRUE(services::WifiHistoryStore::save(store, h));
    TEST_ASSERT_TRUE(services::WifiHistory::validSsid("Echo"));
    services::WifiHistory loaded;
    loaded.reset();
    TEST_ASSERT_TRUE(services::WifiHistoryStore::load(store, loaded));
    TEST_ASSERT_EQUAL_UINT8(h.count, loaded.count);
    TEST_ASSERT_EQUAL_INT(-1, loaded.find("Charlie"));
    TEST_ASSERT_EQUAL_STRING("newD", loaded.entries[loaded.find("Delta")].pass);

    TEST_ASSERT_TRUE(h.remember("Foxtrot", "passF"));
    TEST_ASSERT_TRUE(services::WifiHistoryStore::save(store, h));
    const uint8_t junk[] = "not a wifi record";
    TEST_ASSERT_TRUE(vfs.writeAll(vfs::kWifiHistoryStatePath, junk, sizeof(junk) - 1u));
    services::WifiHistory backupLoaded;
    backupLoaded.reset();
    TEST_ASSERT_TRUE(services::WifiHistoryStore::load(store, backupLoaded));
    TEST_ASSERT_TRUE(backupLoaded.find("Delta") >= 0);
    TEST_ASSERT_EQUAL_INT(-1, backupLoaded.find("Foxtrot"));
}

void test_wifi_history_legacy_config_migration_and_policy() {
    services::Config cfg{};
    services::configInitDefaults(cfg);
    TEST_ASSERT_TRUE(cfg.wifiAutoConnectEnabled);
    std::snprintf(cfg.wifiSsid, sizeof(cfg.wifiSsid), "HomeWiFi");
    std::snprintf(cfg.wifiPassword, sizeof(cfg.wifiPassword), "Secret123");

    // Old config without a history record seeds the first saved entry.
    services::WifiHistory h;
    h.reset();
    TEST_ASSERT_TRUE(h.syncWithConfig(cfg.wifiSsid, cfg.wifiPassword));
    TEST_ASSERT_EQUAL_UINT8(1u, h.count);
    TEST_ASSERT_EQUAL_STRING("HomeWiFi", h.active()->ssid);
    TEST_ASSERT_EQUAL_STRING("Secret123", h.active()->pass);
    TEST_ASSERT_FALSE(h.syncWithConfig(cfg.wifiSsid, cfg.wifiPassword));  // idempotent
    TEST_ASSERT_TRUE(services::shouldStartWifiSta(cfg.wifiAutoConnectEnabled, cfg.wifiSsid));
    TEST_ASSERT_FALSE(services::shouldStartWifiSta(false, cfg.wifiSsid));
    TEST_ASSERT_FALSE(services::shouldStartWifiSta(true, ""));

    // Selecting another migrated config credential keeps the previous network saved.
    std::snprintf(cfg.wifiSsid, sizeof(cfg.wifiSsid), "Office");
    std::snprintf(cfg.wifiPassword, sizeof(cfg.wifiPassword), "WorkPass");
    TEST_ASSERT_TRUE(h.syncWithConfig(cfg.wifiSsid, cfg.wifiPassword));
    TEST_ASSERT_EQUAL_UINT8(2u, h.count);
    TEST_ASSERT_EQUAL_STRING("Office", h.active()->ssid);
    TEST_ASSERT_TRUE(h.find("HomeWiFi") >= 0);

    // Clearing the active config SSID clears selection but keeps the history list.
    TEST_ASSERT_TRUE(h.syncWithConfig("", ""));
    TEST_ASSERT_EQUAL_UINT8(services::WifiHistory::kNoActive, h.activeIndex);
    TEST_ASSERT_EQUAL_UINT8(2u, h.count);
}

void test_auto_turn_and_reading_run_services() {
    services::AutoTurnController at;
    TEST_ASSERT_EQUAL_UINT16(0u, at.intervalSeconds());
    at.setIntervalSeconds(5u, 1000u);  // below 10s clamps to 0
    TEST_ASSERT_EQUAL_UINT16(0u, at.intervalSeconds());
    at.setIntervalSeconds(15u, 1000u);
    TEST_ASSERT_EQUAL_UINT16(15u, at.intervalSeconds());
    TEST_ASSERT_FALSE(at.poll(1000u, true, false));  // enters reader
    TEST_ASSERT_TRUE(at.isRunning());
    TEST_ASSERT_FALSE(at.poll(15000u, true, false));  // 14s elapsed
    TEST_ASSERT_TRUE(at.poll(16000u, true, false));   // 15s elapsed -> turn!
    TEST_ASSERT_FALSE(at.poll(20000u, false, false)); // paused outside reader
    TEST_ASSERT_FALSE(at.isRunning());
    // Re-enter and hit EOF -> stops cleanly
    TEST_ASSERT_FALSE(at.poll(21000u, true, false));
    TEST_ASSERT_FALSE(at.poll(22000u, true, true));
    TEST_ASSERT_TRUE(at.stoppedByEof());
    TEST_ASSERT_FALSE(at.isRunning());
    // Manual interaction clears EOF & hits 30m cap
    at.onManualInteraction(30000u);
    TEST_ASSERT_FALSE(at.stoppedByEof());
    TEST_ASSERT_FALSE(at.poll(30000u + services::AutoTurnController::kMaxContinuousMs, true, false));
    TEST_ASSERT_TRUE(at.stoppedByCap());

    services::ReadingRun rr;
    rr.onEnterReader(1000u);
    rr.tick(61000u);  // +60s
    TEST_ASSERT_EQUAL_UINT32(60u, rr.activeSeconds());
    // Idle past 3-minute cutoff (180s): only remaining 120s credited
    rr.tick(301000u);
    TEST_ASSERT_EQUAL_UINT32(180u, rr.activeSeconds());
    // Page turn resumes active accumulation
    rr.onPageTurn(302000u, 1u);
    rr.tick(362000u);
    TEST_ASSERT_EQUAL_UINT32(240u, rr.activeSeconds());
    TEST_ASSERT_EQUAL_UINT32(1u, rr.pagesTurned());
    char dur[24]{};
    rr.formatDurationWith(dur, sizeof(dur), "%um", "%uh%02um");
    TEST_ASSERT_EQUAL_STRING("4m", dur);
    rr.onLeaveReader(362000u);
    TEST_ASSERT_FALSE(rr.inReader());
}

void test_weather_provider_requests_parsers_and_backoff() {
    // 1. Exponential backoff: 0 -> interval, 1 -> 5m, 2 -> 15m, >=3 -> 60m (capped by interval)
    TEST_ASSERT_EQUAL_UINT32(60u * 60000u, services::weatherSyncRetryDelayMs(60u, 0u));
    TEST_ASSERT_EQUAL_UINT32(5u * 60000u, services::weatherSyncRetryDelayMs(60u, 1u));
    TEST_ASSERT_EQUAL_UINT32(15u * 60000u, services::weatherSyncRetryDelayMs(60u, 2u));
    TEST_ASSERT_EQUAL_UINT32(60u * 60000u, services::weatherSyncRetryDelayMs(60u, 3u));
    TEST_ASSERT_EQUAL_UINT32(30u * 60000u, services::weatherSyncRetryDelayMs(30u, 3u));

    // 2. Request building & UTF-8 URL encoding & HTTPS rejection
    services::HttpRequestSpec req{};
    services::WeatherSyncError err = services::WeatherSyncError::kNone;
    TEST_ASSERT_TRUE(services::buildWeatherRequest(
        services::WeatherProvider::kSeniverse, "\xE5\x8C\x97\xE4\xBA\xAC", "demo_key", 0u, req, err));
    TEST_ASSERT_EQUAL_STRING("api.seniverse.com", req.host);
    TEST_ASSERT_EQUAL_UINT16(80u, req.port);
    TEST_ASSERT_TRUE(std::strstr(req.path, "/v3/weather/now.json?key=demo_key&location=%E5%8C%97%E4%BA%AC") != nullptr);

    TEST_ASSERT_TRUE(services::buildWeatherRequest(
        services::WeatherProvider::kAmap, "110000", "amap_key", 1u, req, err));
    TEST_ASSERT_EQUAL_STRING("restapi.amap.com", req.host);
    TEST_ASSERT_TRUE(std::strstr(req.path, "extensions=all") != nullptr);

    TEST_ASSERT_FALSE(services::buildWeatherRequest(
        services::WeatherProvider::kCustomHttp, "https://example.com/w.json", "", 0u, req, err));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::WeatherSyncError::kHttpsUnsupported),
                            static_cast<uint8_t>(err));

    TEST_ASSERT_TRUE(services::buildWeatherRequest(
        services::WeatherProvider::kCustomHttp, "http://192.168.1.5:8080/weather?c=sh", "", 0u, req, err));
    TEST_ASSERT_EQUAL_STRING("192.168.1.5", req.host);
    TEST_ASSERT_EQUAL_UINT16(8080u, req.port);
    TEST_ASSERT_EQUAL_STRING("/weather?c=sh", req.path);

    // 3. Seniverse now + daily atomic parse
    services::WeatherSnapshot snap = services::WeatherSnapshot::empty();
    snap.humidityPct = 0xFFu;
    const char* senNow =
        R"({"results":[{"location":{"id":"WX4FBXXFKE4F","name":"北京","country":"CN"},"now":{"text":"多云","code":"4","temperature":"23","wind_scale":"4"},"last_update":"2026-06-06T12:00:00+08:00"}]})";
    const char* senDaily =
        R"({"results":[{"location":{"name":"北京"},"daily":[{"date":"2026-06-06","text_day":"多云","code_day":"4","high":"28","low":"18","humidity":"65","pop":"10"},{"date":"2026-06-07","text_day":"小雨","code_day":"13","high":"24","low":"17","humidity":"80","pop":"80"},{"date":"2026-06-08","text_day":"晴","code_day":"0","high":"30","low":"19","humidity":"45"}]}]})";
    TEST_ASSERT_TRUE(services::parseSeniverseNow(senNow, snap));
    TEST_ASSERT_TRUE(services::parseSeniverseDaily(senDaily, snap));
    TEST_ASSERT_TRUE(services::finalizeSyncedWeather(snap, 123456u));
    TEST_ASSERT_EQUAL_STRING("北京", snap.city);
    TEST_ASSERT_EQUAL_INT16(230, snap.tempTenths);
    TEST_ASSERT_EQUAL_INT16(180, snap.minTenths);
    TEST_ASSERT_EQUAL_INT16(280, snap.maxTenths);
    TEST_ASSERT_EQUAL_UINT8(65u, snap.humidityPct);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::WeatherCondCode::kCloudy), snap.condCode);
    TEST_ASSERT_EQUAL_UINT8(3u, snap.forecastCount);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::WeatherCondCode::kDrizzle), snap.dayCondCodes[1]);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::WeatherDaySlot::kTomorrow), snap.dayLabelSlots[1]);
    TEST_ASSERT_EQUAL_UINT8(4u, snap.windScale);
    TEST_ASSERT_EQUAL_UINT8(10u, snap.dayPopPct[0]);
    TEST_ASSERT_EQUAL_UINT8(80u, snap.dayPopPct[1]);
    TEST_ASSERT_EQUAL_UINT8(0xFFu, snap.dayPopPct[2]);

    // 4. AMap live + forecast parse
    services::WeatherSnapshot amap = services::WeatherSnapshot::empty();
    amap.humidityPct = 0xFFu;
    const char* amapLive =
        R"({"status":"1","count":"1","info":"OK","lives":[{"province":"上海","city":"上海市","adcode":"310000","weather":"雷阵雨","temperature":"26","temperature_float":"26.4","humidity":"78","windpower":"3-4级"}]})";
    const char* amapFc =
        R"({"status":"1","forecasts":[{"city":"上海市","casts":[{"date":"2026-06-06","dayweather":"雷阵雨","daytemp":"29","nighttemp":"21"},{"date":"2026-06-07","dayweather":"阴","daytemp":"25","nighttemp":"20"},{"date":"2026-06-08","dayweather":"晴","daytemp":"31","nighttemp":"22"}]}]})";
    TEST_ASSERT_TRUE(services::parseAmapLive(amapLive, amap));
    TEST_ASSERT_TRUE(services::parseAmapForecast(amapFc, amap));
    TEST_ASSERT_TRUE(services::finalizeSyncedWeather(amap, 0u));  // !timeValid allowed
    TEST_ASSERT_EQUAL_INT16(264, amap.tempTenths);
    TEST_ASSERT_EQUAL_UINT8(78u, amap.humidityPct);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::WeatherCondCode::kStorm), amap.condCode);
    TEST_ASSERT_EQUAL_UINT8(3u, amap.forecastCount);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(services::WeatherCondCode::kOvercast), amap.dayCondCodes[1]);
    TEST_ASSERT_FALSE(amap.isStale(999999u));  // updatedUtcSec == 0 is not falsely marked stale
    TEST_ASSERT_EQUAL_UINT8(3u, amap.windScale);

    // 5. writeWeatherStatusJson serialization
    services::IndoorRangeTracker range;
    range.observe(100u, 22.4f, 48.0f);
    range.observe(100u, 25.1f, 54.0f);
    services::WeatherSyncStatus st{};
    st.state = services::WeatherSyncState::kOk;
    st.lastAttemptUtcSec = 123456u;
    st.lastSuccessUtcSec = 123456u;
    struct BufCtx {
        char data[768]{};
        size_t len = 0u;
    } outBuf{};
    auto sink = [](void* ctx, const char* chunk, size_t len) -> bool {
        auto* b = static_cast<BufCtx*>(ctx);
        if (b->len + len >= sizeof(b->data)) return false;
        std::memcpy(b->data + b->len, chunk, len);
        b->len += len;
        b->data[b->len] = '\0';
        return true;
    };
    services::ChunkedJsonWriter<128> w;
    w.begin(sink, &outBuf);
    TEST_ASSERT_TRUE(services::writeWeatherStatusJson(snap, false, true, true, 245, 51u, range, st, w));
    TEST_ASSERT_TRUE(w.finish());
    TEST_ASSERT_TRUE(std::strstr(outBuf.data, "\"hasWeather\":true") != nullptr);
    TEST_ASSERT_TRUE(std::strstr(outBuf.data, "\"indoorMinTempTenths\":224") != nullptr);
    TEST_ASSERT_TRUE(std::strstr(outBuf.data, "\"syncState\":\"ok\"") != nullptr);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_input_state_machine_and_keymaps);
    RUN_TEST(test_streaming_config_store_roundtrip_and_backup_recovery);
    RUN_TEST(test_config_save_preserves_backup_when_primary_has_invalid_fields);
    RUN_TEST(test_config_v4_migrates_to_v5_with_legacy_keys);
    RUN_TEST(test_wifi_history_limit_selection_forget_and_record_persistence);
    RUN_TEST(test_wifi_history_legacy_config_migration_and_policy);
    RUN_TEST(test_weather_and_memo_slip_dual_copy_stores);
    RUN_TEST(test_weather_provider_requests_parsers_and_backoff);
    RUN_TEST(test_lunar_telemetry_and_power_policy);
    RUN_TEST(test_resource_package_validation_space_and_atomic_recovery);
    RUN_TEST(test_i18n_catalog_lookup_and_locale_helpers);
    RUN_TEST(test_auto_turn_and_reading_run_services);
    return UNITY_END();
}

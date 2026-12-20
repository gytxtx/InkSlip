#include <cstring>
#include <unity.h>
#include "auto_turn.h"
#include "font_resolver.h"
#include "lunar_calendar.h"
#include "path_util.h"
#include "reading_stats.h"
#include "sleep_note.h"
#include "telemetry.h"
#include "weather_cache.h"

using namespace telemetry;

void calendar_and_rollover() {
    for (uint32_t day = 0; day < 29220; ++day) {
        const auto utc = DateTime::fromSeconds(day * 86400u + 86399);
        TEST_ASSERT_TRUE(utc.valid());
        TEST_ASSERT_EQUAL_UINT32(day * 86400u + 86399, utc.seconds());
        TEST_ASSERT_EQUAL_UINT8((day + 3) % 7, utc.weekday());
    }
    Clock clock;
    TEST_ASSERT_FALSE(clock.valid());
    const DateTime leap{2024, 2, 29, 23, 59, 59};
    clock.sync(leap, true, 0xFFFFFF00u);
    clock.advance(743);
    TEST_ASSERT_EQUAL_UINT8(29, clock.now().day);
    clock.advance(744);
    TEST_ASSERT_EQUAL_UINT8(3, clock.now().month);
    TEST_ASSERT_EQUAL_UINT8(1, clock.now().day);
    clock.sync({2099,12,31,23,59,59}, true, 1000);
    clock.advance(2000);
    TEST_ASSERT_FALSE(clock.valid());
}

void utc_offsets_are_display_only() {
    const DateTime utc{2026,12,19,16,0,0};
    ClockText display;
    TEST_ASSERT_TRUE(display.update(utc, 480));
    TEST_ASSERT_EQUAL_STRING("00:00", display.time);
    TEST_ASSERT_EQUAL_STRING("2026-12-20 Sun", display.date);
    TEST_ASSERT_TRUE(display.update(utc, 480, "周日"));
    TEST_ASSERT_EQUAL_STRING("2026-12-20 周日", display.date);
    TEST_ASSERT_TRUE(display.update(utc, 480));
    TEST_ASSERT_FALSE(display.update({2026,12,19,16,0,59}, 480));
    TEST_ASSERT_TRUE(display.update(utc, 0));
    TEST_ASSERT_EQUAL_STRING("16:00", display.time);
    TEST_ASSERT_TRUE(display.update({}, 480));
    TEST_ASSERT_EQUAL_STRING("--:--", display.time);
    const auto local = shifted(utc, 480);
    TEST_ASSERT_EQUAL_UINT8(20, local.day);
    TEST_ASSERT_EQUAL_UINT8(0, local.weekday());
    TEST_ASSERT_EQUAL_UINT8(0, local.hour);
    TEST_ASSERT_EQUAL_UINT8(16, utc.hour);
    const auto west = shifted({2024,3,1,0,0,1}, -210);
    TEST_ASSERT_EQUAL_UINT8(29, west.day);
    TEST_ASSERT_EQUAL_UINT8(20, west.hour);
    TEST_ASSERT_EQUAL_UINT8(30, west.minute);
    TEST_ASSERT_EQUAL_UINT8(45, shifted(utc, 345).minute);
    TEST_ASSERT_EQUAL_UINT16(2019, shifted({2020,1,1}, -720).year);
    TEST_ASSERT_EQUAL_UINT16(2100, shifted({2099,12,31,10}, 840).year);
    int16_t result = 0;
    TEST_ASSERT_TRUE(parseOffset("-720", result));
    TEST_ASSERT_EQUAL_INT16(-720, result);
    TEST_ASSERT_TRUE(parseOffset("840", result));
    TEST_ASSERT_EQUAL_INT16(840, result);
    const char* bad[] = {"", "-", "14:00", "-735", "855", "1", "15x", "65536"};
    for (const char* value : bad) TEST_ASSERT_FALSE(parseOffset(value, result));
}

void reject_invalid_web_dates_before_narrowing() {
    const char* fields[] = {"2024","02","29","23","59","59"};
    DateTime out{};
    TEST_ASSERT_TRUE(parseDateTime(fields, out));
    fields[0] = "2025";
    TEST_ASSERT_FALSE(parseDateTime(fields, out));
    fields[1] = "257";
    TEST_ASSERT_FALSE(parseDateTime(fields, out));
    fields[1] = "1";
    fields[3] = "24";
    TEST_ASSERT_FALSE(parseDateTime(fields, out));
    fields[3] = "-1";
    TEST_ASSERT_FALSE(parseDateTime(fields, out));
    fields[3] = "bad";
    TEST_ASSERT_FALSE(parseDateTime(fields, out));
}

void rtc_layout_flags_and_migration() {
    uint8_t frame[16] = {0,0,0,0,0x20,0x12,0x26};
    const DateTime utc{2026,12,19,16,0,0};
    TEST_ASSERT_TRUE(matchesWrite(utc, decodeRtc(frame, 0)));
    uint8_t data[8]{};
    encodeRtc(utc, data);
    TEST_ASSERT_EQUAL_HEX8(0x40, data[3]); // Saturday
    std::memcpy(frame, data, 8);
    TEST_ASSERT_TRUE(matchesWrite(utc, decodeRtc(frame, 0)));
    uint8_t rotated[16]{};
    std::memcpy(rotated+8, data, 8);
    TEST_ASSERT_TRUE(matchesWrite(utc, decodeRtc(rotated, 8)));
    rotated[6] = 2;
    TEST_ASSERT_TRUE(decodeRtc(rotated, 8).status == RtcStatus::LostPower);
    frame[14] = 1;
    TEST_ASSERT_TRUE(decodeRtc(frame, 0).status == RtcStatus::Ok);
    frame[15] = 1;
    TEST_ASSERT_TRUE(decodeRtc(frame, 0).status == RtcStatus::Stopped);
    frame[15] = 0;
    frame[0] = 0x2a;
    TEST_ASSERT_TRUE(decodeRtc(frame, 0).status == RtcStatus::Invalid);
    frame[0] = 0;
    frame[5] = 0x02;
    frame[4] = 0x29;
    TEST_ASSERT_TRUE(decodeRtc(frame, 0).status == RtcStatus::Invalid);
    const DateTime end{2026,12,31,23,59,59};
    TEST_ASSERT_TRUE(matchesWrite(end, {{2027,1,1},RtcStatus::Ok}));
    TEST_ASSERT_FALSE(matchesWrite(end, {{2027,1,1,0,0,1},RtcStatus::Ok}));
}

void clock_survives_bad_rtc_and_rejoins() {
    Clock clock;
    clock.observe({}, 42);
    TEST_ASSERT_FALSE(clock.valid());
    clock.observe({{2026,1,1},RtcStatus::Ok}, 1000);
    TEST_ASSERT_TRUE(clock.onRtc());
    clock.observe({}, 31000);
    TEST_ASSERT_FALSE(clock.onRtc());
    TEST_ASSERT_EQUAL_UINT8(30, clock.now().second);
    clock.sync({2026,12,20}, false, 32000);
    clock.observe({{2026,1,1},RtcStatus::Ok}, 62000);
    TEST_ASSERT_FALSE(clock.onRtc());
    TEST_ASSERT_EQUAL_UINT8(12, clock.now().month);
    clock.observe({{2026,12,20,0,1},RtcStatus::Ok}, 92000);
    TEST_ASSERT_TRUE(clock.onRtc());
    clock.observe({{2026,12,20,0,1},RtcStatus::Ok}, 122000);
    TEST_ASSERT_FALSE(clock.onRtc());
    TEST_ASSERT_EQUAL_UINT8(30, clock.now().second);
}

void sht_verifies_both_words_and_battery_batches() {
    TEST_ASSERT_EQUAL_HEX8(0x92, shtCrc(0xBE, 0xEF));
    uint8_t b[] = {0x66,0x66,shtCrc(0x66,0x66),0x80,0, shtCrc(0x80,0)};
    const auto env = decodeSht(b);
    TEST_ASSERT_TRUE(env.valid);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 25, env.tempC);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 50, env.humiPct);
    b[2] ^= 1;
    TEST_ASSERT_FALSE(decodeSht(b).valid);
    b[2] ^= 1;
    b[5] ^= 1;
    TEST_ASSERT_FALSE(decodeSht(b).valid);
    BatteryFilter filter;
    float volts = 0;
    TEST_ASSERT_FALSE(filter.add(4, volts));
    TEST_ASSERT_FALSE(filter.add(0, volts));
    TEST_ASSERT_FALSE(filter.add(3.2f, volts));
    TEST_ASSERT_FALSE(filter.add(3.3f, volts));
    TEST_ASSERT_TRUE(filter.add(3.4f, volts));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 3.3f, volts);
}

void lunar_calendar_dates_leap_and_festivals() {
    // 2020-01-24 = 2019 腊月三十 (除夕)
    auto l = services::gregorianToLunar({2020, 1, 24, 12, 0, 0});
    TEST_ASSERT_TRUE(l.valid);
    TEST_ASSERT_EQUAL_UINT16(2019, l.year);
    TEST_ASSERT_EQUAL_UINT8(12, l.month);
    TEST_ASSERT_EQUAL_UINT8(30, l.day);
    TEST_ASSERT_TRUE(l.isEve);
    char buf[24]{};
    services::formatLunar(l, buf, sizeof(buf), false);
    TEST_ASSERT_EQUAL_STRING("除夕", buf);

    // 2020-01-25 = 2020 春节
    l = services::gregorianToLunar({2020, 1, 25, 0, 0, 0});
    TEST_ASSERT_TRUE(l.valid);
    TEST_ASSERT_EQUAL_UINT16(2020, l.year);
    TEST_ASSERT_EQUAL_UINT8(1, l.month);
    TEST_ASSERT_EQUAL_UINT8(1, l.day);
    services::formatLunar(l, buf, sizeof(buf), false);
    TEST_ASSERT_EQUAL_STRING("春节", buf);

    // 2023-03-22 = 2023 闰二月初一 (leap month 2)
    l = services::gregorianToLunar({2023, 3, 22, 0, 0, 0});
    TEST_ASSERT_TRUE(l.valid);
    TEST_ASSERT_EQUAL_UINT16(2023, l.year);
    TEST_ASSERT_EQUAL_UINT8(2, l.month);
    TEST_ASSERT_EQUAL_UINT8(1, l.day);
    TEST_ASSERT_TRUE(l.isLeap);
    services::formatLunar(l, buf, sizeof(buf), false);
    TEST_ASSERT_EQUAL_STRING("闰二月初一", buf);
    services::formatLunar(l, buf, sizeof(buf), true);
    TEST_ASSERT_EQUAL_STRING("L02*01", buf);

    // 2026-09-25 = 2026 中秋节 (农历八月十五)
    l = services::gregorianToLunar({2026, 9, 25, 0, 0, 0});
    TEST_ASSERT_TRUE(l.valid);
    TEST_ASSERT_EQUAL_UINT8(8, l.month);
    TEST_ASSERT_EQUAL_UINT8(15, l.day);
    TEST_ASSERT_FALSE(l.isLeap);
    services::formatLunar(l, buf, sizeof(buf), false);
    TEST_ASSERT_EQUAL_STRING("中秋节", buf);

    // 2026-12-20 = 2026 冬月十二
    l = services::gregorianToLunar({2026, 12, 20, 16, 0, 0});
    TEST_ASSERT_TRUE(l.valid);
    TEST_ASSERT_EQUAL_UINT8(11, l.month);
    TEST_ASSERT_EQUAL_UINT8(12, l.day);
    services::formatLunar(l, buf, sizeof(buf), false);
    TEST_ASSERT_EQUAL_STRING("冬月十二", buf);

    // 2099-12-31 remains valid
    l = services::gregorianToLunar({2099, 12, 31, 0, 0, 0});
    TEST_ASSERT_TRUE(l.valid);
}

void weather_cache_persistence_backup_and_indoor_range() {
    class Store : public hal::IIndexStore {
    public:
        uint32_t size() const override { return len_; }
        size_t readAt(uint32_t off, uint8_t* dst, size_t n) const override {
            if (off >= len_) return 0;
            const size_t avail = len_ - off;
            const size_t k = n < avail ? n : avail;
            std::memcpy(dst, buf_ + off, k);
            return k;
        }
        bool writeAt(uint32_t off, const uint8_t* src, size_t n) override {
            if (off + n > sizeof(buf_)) return false;
            std::memcpy(buf_ + off, src, n);
            if (off + n > len_) len_ = static_cast<uint32_t>(off + n);
            return true;
        }
        bool truncate(uint32_t sz) override { len_ = sz; return true; }
        size_t previous(uint8_t* dst, size_t n) const override {
            if (!bakLen_) return 0;
            const size_t k = n < bakLen_ ? n : bakLen_;
            std::memcpy(dst, bak_, k);
            return k;
        }
        bool replace(const uint8_t* src, size_t n) override {
            if (len_ > 0) {
                std::memcpy(bak_, buf_, len_);
                bakLen_ = len_;
            }
            return truncate(0) && writeAt(0, src, n);
        }
        uint8_t buf_[512]{};
        uint8_t bak_[512]{};
        uint32_t len_ = 0;
        uint32_t bakLen_ = 0;
    } store;

    services::WeatherSnapshot s{};
    std::strcpy(s.city, "Shanghai");
    std::strcpy(s.condition, "Clear");
    s.condCode = static_cast<uint8_t>(services::WeatherCondCode::kClear);
    s.tempTenths = 146;
    s.minTenths = 82;
    s.maxTenths = 174;
    s.humidityPct = 55;
    s.updatedUtcSec = 100000u;
    s.forecastCount = 2;
    std::strcpy(s.days[0].label, "Mon");
    std::strcpy(s.days[0].cond, "Sunny");
    s.days[0].lowC = 8;
    s.days[0].highC = 17;
    s.dayLabelSlots[0] = static_cast<uint8_t>(services::WeatherDaySlot::kToday);
    s.dayCondCodes[0] = static_cast<uint8_t>(services::WeatherCondCode::kClear);
    std::strcpy(s.days[1].label, "Tue");
    std::strcpy(s.days[1].cond, "Rain");
    s.days[1].lowC = 6;
    s.days[1].highC = 12;
    s.dayLabelSlots[1] = static_cast<uint8_t>(services::WeatherDaySlot::kTomorrow);
    s.dayCondCodes[1] = static_cast<uint8_t>(services::WeatherCondCode::kRain);

    TEST_ASSERT_TRUE(services::WeatherStore::save(store, s));
    services::WeatherSnapshot loaded{};
    TEST_ASSERT_TRUE(services::WeatherStore::load(store, loaded));
    TEST_ASSERT_EQUAL_STRING("Shanghai", loaded.city);
    TEST_ASSERT_EQUAL_INT16(146, loaded.tempTenths);
    TEST_ASSERT_EQUAL_UINT8(2, loaded.forecastCount);
    TEST_ASSERT_EQUAL_UINT8(1, loaded.condCode);
    TEST_ASSERT_EQUAL_UINT8(1, loaded.dayLabelSlots[0]);
    TEST_ASSERT_EQUAL_UINT8(6, loaded.dayCondCodes[1]);
    TEST_ASSERT_FALSE(loaded.isStale(120000u));
    TEST_ASSERT_TRUE(loaded.isStale(121600u));

    // Save a second valid version, then corrupt primary -> must recover previous!
    s.tempTenths = 180;
    TEST_ASSERT_TRUE(services::WeatherStore::save(store, s));
    store.buf_[10] ^= 0xFFu;
    TEST_ASSERT_TRUE(services::WeatherStore::load(store, loaded));
    TEST_ASSERT_EQUAL_INT16(146, loaded.tempTenths);

    char text[64]{};
    services::WeatherStore::formatSummary(loaded, text, sizeof(text), false);
    TEST_ASSERT_EQUAL_STRING("Clear 15C", text);
    services::WeatherStore::formatSummary(loaded, text, sizeof(text), false, "晴");
    TEST_ASSERT_EQUAL_STRING("晴 15C", text);
    services::WeatherStore::formatDetail(loaded, text, sizeof(text), true);
    TEST_ASSERT_EQUAL_STRING("Shanghai Clear 15C (8~17C) *", text);
    services::WeatherStore::formatDetail(loaded, text, sizeof(text), false, "晴");
    TEST_ASSERT_EQUAL_STRING("Shanghai 晴 15C (8~17C)", text);

    // Verify v1 -> v2 WeatherSnapshot migration preserves data with custom codes = 0
    {
        services::WeatherSnapshot v1{};
        v1.version = 1;
        std::strcpy(v1.city, "Nanjing");
        std::strcpy(v1.condition, "Cloudy");
        v1.tempTenths = 200;
        constexpr size_t v1Prefix = offsetof(services::WeatherSnapshot, condCode);
        uint8_t rawV1[v1Prefix + 4]{};
        std::memcpy(rawV1, &v1, v1Prefix);
        const uint32_t csum = hal::checksum32(rawV1, v1Prefix);
        std::memcpy(rawV1 + v1Prefix, &csum, sizeof(csum));
        store.replace(rawV1, sizeof(rawV1));

        services::WeatherSnapshot migrated{};
        TEST_ASSERT_TRUE(services::WeatherStore::load(store, migrated));
        TEST_ASSERT_EQUAL_UINT16(services::WeatherSnapshot::kVersion, migrated.version);
        TEST_ASSERT_EQUAL_STRING("Nanjing", migrated.city);
        TEST_ASSERT_EQUAL_UINT8(0, migrated.condCode);
    }

    services::IndoorRangeTracker indoor;
    indoor.observe(100, 22.5f, 45.0f);
    indoor.observe(100, 25.0f, 40.0f);
    indoor.observe(100, 21.0f, 52.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 21.0f, indoor.minTemp());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 25.0f, indoor.maxTemp());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 40.0f, indoor.minHumi());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 52.0f, indoor.maxHumi());
    // Day rolls over -> resets daily min/max
    indoor.observe(101, 23.0f, 48.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 23.0f, indoor.minTemp());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 23.0f, indoor.maxTemp());
}

void reading_stats_auto_turn_and_font_resolver() {
    services::ReadingStats stats;
    stats.onEnterReader(0xFFFF0000u);
    stats.tick(0xFFFF0000u + 120000u);  // +2 min active
    TEST_ASSERT_EQUAL_UINT32(120u, stats.activeSeconds());
    // Idle 5 minutes without page turn -> only 1 more minute credited (3-min cutoff)
    stats.tick(0xFFFF0000u + 420000u);
    TEST_ASSERT_EQUAL_UINT32(180u, stats.activeSeconds());
    stats.onPageTurn(0xFFFF0000u + 420000u, 2);
    stats.tick(0xFFFF0000u + 480000u);  // +1 min active -> 240s = 4m
    TEST_ASSERT_EQUAL_UINT32(240u, stats.activeSeconds());
    TEST_ASSERT_EQUAL_UINT32(2u, stats.sessionPages());
    char dur[24]{};
    stats.formatDuration(dur, sizeof(dur), true);
    TEST_ASSERT_EQUAL_STRING("4m", dur);
    stats.formatDuration(dur, sizeof(dur), false);
    TEST_ASSERT_EQUAL_STRING("4分", dur);

    services::AutoTurnController at;
    at.setIntervalSeconds(30, 1000);
    TEST_ASSERT_FALSE(at.poll(1000, true, false));   // Enters reader
    TEST_ASSERT_TRUE(at.isRunning());
    TEST_ASSERT_FALSE(at.poll(30999, true, false));
    TEST_ASSERT_TRUE(at.poll(31000, true, false));   // 30s elapsed
    // Manual interaction resets countdown
    at.onManualInteraction(50000);
    TEST_ASSERT_FALSE(at.poll(79999, true, false));
    TEST_ASSERT_TRUE(at.poll(80000, true, false));
    // Leaving reader pauses without firing
    TEST_ASSERT_FALSE(at.poll(120000, false, false));
    TEST_ASSERT_FALSE(at.isRunning());
    // Re-entering reader starts fresh countdown
    TEST_ASSERT_FALSE(at.poll(130000, true, false));
    // 30-min safety cap stops automatic turns
    TEST_ASSERT_FALSE(at.poll(130000 + 1800000u, true, false));
    TEST_ASSERT_TRUE(at.stoppedByCap());
    TEST_ASSERT_FALSE(at.isRunning());
    // EOF stops auto-turn
    at.setIntervalSeconds(15, 0);
    TEST_ASSERT_FALSE(at.poll(0, true, false));
    TEST_ASSERT_FALSE(at.poll(15000, true, true));
    TEST_ASSERT_FALSE(at.isRunning());

    char cands[4][64]{};
    uint8_t px = 0;
    TEST_ASSERT_EQUAL_UINT8(0, services::resolveFontCandidates("", 18, cands, px));
    TEST_ASSERT_EQUAL_UINT8(18, px);
    const uint8_t n = services::resolveFontCandidates("/fonts/kai16.rfnt", 20, cands, px);
    TEST_ASSERT_EQUAL_UINT8(20, px);
    TEST_ASSERT_EQUAL_UINT8(2, n);
    TEST_ASSERT_EQUAL_STRING("/fonts/kai20.rfnt", cands[0]);
    TEST_ASSERT_EQUAL_STRING("/fonts/kai16.rfnt", cands[1]);
}

void weather_tenths_sleep_note_backup_and_path_util() {
    // 1) Fixed-point temperature tenths parsing & formatting (including (-1.0, 0.0) sign!)
    int16_t t = 0;
    TEST_ASSERT_TRUE(services::WeatherStore::parseTenths("0", t));
    TEST_ASSERT_EQUAL_INT16(0, t);
    TEST_ASSERT_TRUE(services::WeatherStore::parseTenths("-0.5", t));
    TEST_ASSERT_EQUAL_INT16(-5, t);
    char fmt[16]{};
    services::WeatherStore::formatTenths(t, fmt, sizeof(fmt), "C");
    TEST_ASSERT_EQUAL_STRING("-0.5C", fmt);
    TEST_ASSERT_TRUE(services::WeatherStore::parseTenths(" +23.45 ", t));
    TEST_ASSERT_EQUAL_INT16(235, t);
    services::WeatherStore::formatTenths(t, fmt, sizeof(fmt));
    TEST_ASSERT_EQUAL_STRING("23.5", fmt);
    TEST_ASSERT_TRUE(services::WeatherStore::parseTenths("-12.44", t));
    TEST_ASSERT_EQUAL_INT16(-124, t);
    TEST_ASSERT_FALSE(services::WeatherStore::parseTenths("", t));
    TEST_ASSERT_FALSE(services::WeatherStore::parseTenths("abc", t));
    TEST_ASSERT_FALSE(services::WeatherStore::parseTenths("12.3x", t));
    TEST_ASSERT_FALSE(services::WeatherStore::parseTenths("71.0", t));
    TEST_ASSERT_FALSE(services::WeatherStore::parseTenths("-61.0", t));

    // 2) SleepNoteStore falls back to backup on primary corruption
    struct DualStore : hal::IIndexStore {
        uint8_t cur[512]{};
        size_t curLen = 0;
        uint8_t bak[512]{};
        size_t bakLen = 0;
        uint32_t size() const override { return static_cast<uint32_t>(curLen); }
        size_t readAt(uint32_t off, uint8_t* dst, size_t len) const override {
            if (off >= curLen) return 0;
            const size_t n = (len < curLen - off) ? len : (curLen - off);
            std::memcpy(dst, cur + off, n);
            return n;
        }
        bool writeAt(uint32_t, const uint8_t*, size_t) override { return false; }
        bool truncate(uint32_t) override { return false; }
        bool replace(const uint8_t* src, size_t len) override {
            if (len > sizeof(cur)) return false;
            std::memcpy(bak, cur, curLen);
            bakLen = curLen;
            std::memcpy(cur, src, len);
            curLen = len;
            return true;
        }
        size_t previous(uint8_t* dst, size_t len) const override {
            const size_t n = (len < bakLen) ? len : bakLen;
            std::memcpy(dst, bak, n);
            return n;
        }
    } noteStore;

    services::SleepNote note1{};
    std::strcpy(note1.title, "Desk Note");
    std::strcpy(note1.body, "Back at 15:00");
    TEST_ASSERT_TRUE(services::SleepNoteStore::save(noteStore, note1));
    services::SleepNote note2{};
    std::strcpy(note2.title, "Second");
    TEST_ASSERT_TRUE(services::SleepNoteStore::save(noteStore, note2));
    // Corrupt primary copy; loader must recover note1 from previous().
    noteStore.cur[12] ^= 0x55u;
    services::SleepNote loaded{};
    TEST_ASSERT_TRUE(services::SleepNoteStore::load(noteStore, loaded));
    TEST_ASSERT_EQUAL_STRING("Desk Note", loaded.title);
    TEST_ASSERT_EQUAL_STRING("Back at 15:00", loaded.body);

    // 3) Case-insensitive protected path & hidden dir checks
    TEST_ASSERT_TRUE(services::PathUtil::isProtectedPath("/System"));
    TEST_ASSERT_TRUE(services::PathUtil::isProtectedPath("/System/foo"));
    TEST_ASSERT_TRUE(services::PathUtil::isProtectedPath("/CONFIG/reader.cfg"));
    TEST_ASSERT_FALSE(services::PathUtil::isProtectedPath("/books/System.txt"));
    TEST_ASSERT_TRUE(services::PathUtil::isHiddenOrSystemDirName("FOUND.000"));
    TEST_ASSERT_TRUE(services::PathUtil::isHiddenOrSystemDirName("System"));
    TEST_ASSERT_FALSE(services::PathUtil::isHiddenOrSystemDirName("books"));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(calendar_and_rollover);
    RUN_TEST(utc_offsets_are_display_only);
    RUN_TEST(reject_invalid_web_dates_before_narrowing);
    RUN_TEST(rtc_layout_flags_and_migration);
    RUN_TEST(clock_survives_bad_rtc_and_rejoins);
    RUN_TEST(sht_verifies_both_words_and_battery_batches);
    RUN_TEST(lunar_calendar_dates_leap_and_festivals);
    RUN_TEST(weather_cache_persistence_backup_and_indoor_range);
    RUN_TEST(reading_stats_auto_turn_and_font_resolver);
    RUN_TEST(weather_tenths_sleep_note_backup_and_path_util);
    return UNITY_END();
}

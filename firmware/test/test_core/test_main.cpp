#include "transfer_session.h"
#include "book_upload.h"
#include <map>
#include <string>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <unity.h>

#include "app_controller.h"
#include "builtin_ascii_font.h"
#include "builtin_full_cjk_font.h"
#include "builtin_ui_cjk_font.h"
#include "canvas.h"
#include "config_store.h"
#include "font_format.h"
#include "font_renderer.h"
#include "font_resolver.h"
#include "i18n.h"
#include "icons.h"
#include "input_state_machine.h"
#include "navigation_router.h"
#include "qr_code.h"
#include "refresh_scheduler.h"
#include "weather_cache.h"
#include "widgets.h"
#include "utf8.h"

void test_canvas_buffer_budget_and_drawing() {
    TEST_ASSERT_EQUAL_UINT32(4736u, gfx::Canvas::kBufferSize);

    gfx::Canvas canvas;
    canvas.clear(true);
    canvas.clearDirty();
    TEST_ASSERT_FALSE(canvas.isDirty());
    TEST_ASSERT_FALSE(canvas.getPixel(10, 10));

    canvas.fillRect(10, 12, 5, 4, true);
    TEST_ASSERT_TRUE(canvas.getPixel(10, 12));
    TEST_ASSERT_TRUE(canvas.getPixel(14, 15));
    TEST_ASSERT_FALSE(canvas.getPixel(15, 15));

    const hal::Rect aligned = canvas.dirtyRectAligned();
    TEST_ASSERT_EQUAL_INT16(8, aligned.x);
    TEST_ASSERT_EQUAL_INT16(8, aligned.y);
    TEST_ASSERT_EQUAL_INT16(8, aligned.w);
    TEST_ASSERT_EQUAL_INT16(8, aligned.h);

    canvas.invertRect(10, 12, 5, 4);
    TEST_ASSERT_FALSE(canvas.getPixel(10, 12));
}

void test_utf8_decoder_valid_and_malformed() {
    // ASCII
    const auto a = gfx::decodeUtf8("A", 1);
    TEST_ASSERT_TRUE(a.valid);
    TEST_ASSERT_EQUAL_UINT32('A', a.codepoint);
    TEST_ASSERT_EQUAL_UINT8(1, a.bytesConsumed);

    // 3-byte CJK: '中' = U+4E2D (E4 B8 AD)
    const char cjk[] = "\xE4\xB8\xAD";
    const auto c = gfx::decodeUtf8(cjk, 3);
    TEST_ASSERT_TRUE(c.valid);
    TEST_ASSERT_EQUAL_UINT32(0x4E2Du, c.codepoint);
    TEST_ASSERT_EQUAL_UINT8(3, c.bytesConsumed);

    // Truncated / malformed sequence safely advances 1 byte with U+FFFD
    const char bad[] = "\xE4\xB8";
    const auto b = gfx::decodeUtf8(bad, 2);
    TEST_ASSERT_FALSE(b.valid);
    TEST_ASSERT_EQUAL_UINT32(0xFFFDu, b.codepoint);
    TEST_ASSERT_EQUAL_UINT8(1, b.bytesConsumed);
}

void test_font_renderer_and_rfnt_binary_lookup() {
    // Construct a minimal in-memory .rfnt v1 containing '中' (U+4E2D)
    uint8_t rfntBuf[sizeof(gfx::RfntHeader) + sizeof(gfx::RfntGlyphEntry) + 2]{};
    gfx::RfntHeader hdr{};
    std::memcpy(hdr.magic, "RFNT", 4);
    hdr.version = 1;
    hdr.pixelSize = 16;
    hdr.lineHeight = 18;
    hdr.ascent = 14;
    hdr.glyphCount = 1;
    std::memcpy(rfntBuf, &hdr, sizeof(hdr));

    gfx::RfntGlyphEntry entry{};
    entry.codepoint = 0x4E2Du;
    entry.bitmapOffset = sizeof(gfx::RfntHeader) + sizeof(gfx::RfntGlyphEntry);
    entry.width = 8;
    entry.height = 2;
    entry.advanceX = 16;
    entry.offsetY = 0;
    std::memcpy(rfntBuf + sizeof(hdr), &entry, sizeof(entry));
    rfntBuf[entry.bitmapOffset] = 0xFF;
    rfntBuf[entry.bitmapOffset + 1] = 0x81;

    gfx::MemoryRfntFont memFont;
    TEST_ASSERT_TRUE(memFont.open(rfntBuf, sizeof(rfntBuf)));

    gfx::BuiltinAsciiFont ascii(16, 18);
    gfx::FontRenderer renderer(&memFont, &ascii);

    gfx::Canvas canvas;
    canvas.clear(true);
    // Draws '中' from primary .rfnt, 'A' from fallback ASCII, and '文' as missing-box '□'
    const uint16_t adv = renderer.drawText(canvas, 0, 0, "\xE4\xB8\xAD" "A" "\xE6\x96\x87");
    TEST_ASSERT_EQUAL_UINT16(16 + 7 + 16, adv);
    TEST_ASSERT_TRUE(canvas.getPixel(0, 0));   // From '中' bitmap
    TEST_ASSERT_TRUE(canvas.getPixel(24, 1));  // Missing-box '□' top-left border for '文'
}

void test_input_middle_three_tier_press() {
    input::InputStateMachine sm;

    // 1) Short press (< 500ms) fires on release
    TEST_ASSERT_EQUAL_INT(static_cast<int>(input::InputEvent::kNone),
                          static_cast<int>(sm.update(input::ButtonId::kMid, true, 0)));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(input::InputEvent::kNone),
                          static_cast<int>(sm.update(input::ButtonId::kMid, true, 30)));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(input::InputEvent::kNone),
                          static_cast<int>(sm.update(input::ButtonId::kMid, false, 200)));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(input::InputEvent::kMidShort),
                          static_cast<int>(sm.update(input::ButtonId::kMid, false, 230)));

    // 2) Normal long press (500ms..1999ms) fires on release
    sm.update(input::ButtonId::kMid, true, 1000);
    sm.update(input::ButtonId::kMid, true, 1030);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(input::InputEvent::kNone),
                          static_cast<int>(sm.update(input::ButtonId::kMid, true, 1700)));
    sm.update(input::ButtonId::kMid, false, 1800);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(input::InputEvent::kMidLong),
                          static_cast<int>(sm.update(input::ButtonId::kMid, false, 1830)));

    // 3) 2-second hold fires immediately once at >=2000ms; release produces no extra event
    sm.update(input::ButtonId::kMid, true, 3000);
    sm.update(input::ButtonId::kMid, true, 3030);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(input::InputEvent::kNone),
                          static_cast<int>(sm.update(input::ButtonId::kMid, true, 5029)));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(input::InputEvent::kMidHold2s),
                          static_cast<int>(sm.update(input::ButtonId::kMid, true, 5030)));
    sm.update(input::ButtonId::kMid, false, 5600);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(input::InputEvent::kNone),
                          static_cast<int>(sm.update(input::ButtonId::kMid, false, 5630)));
}

void test_refresh_scheduler_policy_and_coalescing() {
    display_sched::RefreshScheduler sched({.fullCleanEveryPages = 3});
    const hal::Rect fullRect{0, 0, 296, 128};

    TEST_ASSERT_EQUAL_INT(static_cast<int>(hal::RefreshMode::kPartialFull),
                          static_cast<int>(sched.decide(display_sched::RefreshHint::kPageTurn, fullRect)));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(hal::RefreshMode::kPartialFull),
                          static_cast<int>(sched.decide(display_sched::RefreshHint::kPageTurn, fullRect)));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(hal::RefreshMode::kFullClean),
                          static_cast<int>(sched.decide(display_sched::RefreshHint::kPageTurn, fullRect)));
    TEST_ASSERT_EQUAL_UINT16(0, sched.partialCountSinceClean());

    sched.enqueuePageDelta(1);
    sched.enqueuePageDelta(1);
    sched.enqueuePageDelta(1);
    TEST_ASSERT_TRUE(sched.hasPendingPageDelta());
    TEST_ASSERT_EQUAL_INT16(3, sched.consumePendingPageDelta());
    TEST_ASSERT_FALSE(sched.hasPendingPageDelta());
}

void test_home_lucide_icons_and_focus_inversion() {
    gfx::Canvas canvas;
    gfx::BuiltinAsciiFont ascii(12, 14);
    gfx::BuiltinUiCjkFont cjk(12, 14);
    gfx::FontRenderer font(&cjk, &ascii);
    display_sched::RefreshScheduler sched;
    ui::AppController app(canvas, font, sched);
    const uint8_t* const icons[] = {
        ui::icons::kFolder24, ui::icons::kClock24, ui::icons::kWeather24,
        ui::icons::kTransfer24, ui::icons::kSettings24};

    auto frame = app.init(ui::PageId::kModeSelect);
    // No book open -> starts at focus 0 (Files), five tiles, Resume bar (5), then back to Files.
    for (int step = 0; step <= 6; ++step) {
        if (step > 0) frame = app.handleEvent(input::InputEvent::kRightShort);
        TEST_ASSERT_EQUAL_UINT16(step % 6, frame.focusIndex);
        for (int tile = 0; tile < 5; ++tile) {
            const int left = 21 + 57 * tile;
            const auto* icon = icons[tile];
            const bool selected = tile == frame.focusIndex;
            for (int y = 0; y < 24; ++y) {
                for (int x = 0; x < 24; ++x) {
                    const bool ink = (icon[y * 3 + x / 8] & (0x80 >> (x % 8))) != 0;
                    TEST_ASSERT_EQUAL(ink != selected, canvas.getPixel(left + x, 36 + y));
                }
            }
        }
    }
    // Verify backward wrap with MidShort (0 -> 5 -> 4).
    frame = app.handleEvent(input::InputEvent::kMidShort);
    TEST_ASSERT_EQUAL_UINT16(5, frame.focusIndex);
    frame = app.handleEvent(input::InputEvent::kMidShort);
    TEST_ASSERT_EQUAL_UINT16(4, frame.focusIndex);

    // When a last book is configured, Home defaults directly to Resume bar (focus 5).
    services::ReaderConfig cfg{};
    cfg.setLastBook("/books/demo.txt", true);
    app.bindConfig(&cfg);
    auto withBook = app.init(ui::PageId::kModeSelect);
    TEST_ASSERT_EQUAL_UINT16(5, withBook.focusIndex);
}

void test_reader_menu_lucide_icons_spacing_and_close() {
    gfx::Canvas canvas;
    gfx::BuiltinAsciiFont ascii(12, 14);
    gfx::BuiltinUiCjkFont cjk(12, 14);
    gfx::FontRenderer font(&cjk, &ascii);
    display_sched::RefreshScheduler sched;
    ui::AppController app(canvas, font, sched);
    const uint8_t* const icons[] = {
        ui::icons::kToc20, ui::icons::kProgress20, ui::icons::kLayout20,
        ui::icons::kBook20, ui::icons::kBookmark20};

    (void)app.init(ui::PageId::kReader);
    auto frame = app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_EQUAL(ui::PageId::kReaderMenu, frame.activePage);

    for (int step = 0; step <= 5; ++step) {
        if (step > 0) frame = app.handleEvent(input::InputEvent::kRightShort);
        TEST_ASSERT_EQUAL(ui::PageId::kReaderMenu, frame.activePage);
        TEST_ASSERT_EQUAL_UINT16(step % 5, frame.focusIndex);

        // 3px white margin above divider (y=74..76), 2px divider (y=77..78),
        // 3px gap below divider (y=79..81), and 4px bottom margin (y=124..127).
        for (int x = 0; x < gfx::Canvas::kWidth; ++x) {
            for (int y = 74; y <= 76; ++y) TEST_ASSERT_FALSE(canvas.getPixel(x, y));
            for (int y = 77; y <= 78; ++y) TEST_ASSERT_TRUE(canvas.getPixel(x, y));
            for (int y = 79; y <= 81; ++y) TEST_ASSERT_FALSE(canvas.getPixel(x, y));
            for (int y = 124; y <= 127; ++y) TEST_ASSERT_FALSE(canvas.getPixel(x, y));
        }

        for (int tile = 0; tile < 5; ++tile) {
            const int left = 22 + 58 * tile;
            const auto* icon = icons[tile];
            const bool selected = tile == frame.focusIndex;
            for (int y = 0; y < 20; ++y) {
                for (int x = 0; x < 20; ++x) {
                    const bool ink = (icon[y * 3 + x / 8] & (0x80 >> (x % 8))) != 0;
                    TEST_ASSERT_EQUAL(ink != selected, canvas.getPixel(left + x, 86 + y));
                }
            }
        }
    }

    auto closed = app.handleEvent(input::InputEvent::kMidLong);
    TEST_ASSERT_EQUAL(ui::PageId::kReader, closed.activePage);
    TEST_ASSERT_EQUAL(hal::RefreshMode::kFullClean, closed.refreshMode);
    // Status bar divider at y=112 restored and full-width menu divider at y=77 cleared.
    TEST_ASSERT_TRUE(canvas.getPixel(ui::layout::kReaderMarginX, ui::layout::kStatusBarY));
    TEST_ASSERT_FALSE(canvas.getPixel(0, 77));
}

void test_list_row_right_font_renders_cjk_tag_without_ext_font() {
    gfx::Canvas actual;
    gfx::Canvas expected;
    gfx::BuiltinAsciiFont ascii(12, 14);
    gfx::BuiltinUiCjkFont cjk(12, 14);
    gfx::FontRenderer bodyFont(&ascii);          // No external .rfnt loaded
    gfx::FontRenderer uiFont(&cjk, &ascii);
    const char* dirTag = ui::tr(ui::Lang::kZhCn, ui::StrId::kFileDirTag);

    actual.clear(true);
    ui::drawListRow(actual, bodyFont, 24, 22, "[system]", dirTag, false, &uiFont);

    expected.clear(true);
    const uint16_t rw = uiFont.measureText(dirTag);
    const int16_t rx = static_cast<int16_t>(gfx::Canvas::kWidth - ui::layout::kMarginX - 4 - rw);
    const int16_t ry = static_cast<int16_t>(24 + (22 - uiFont.pixelSize()) / 2);
    uiFont.drawText(expected, rx, ry, dirTag, true);

    // Every pixel in the right-side "目录" tag must match uiFont (not ASCII tofu boxes).
    for (int y = 24; y < 46; ++y) {
        for (int x = rx; x < rx + static_cast<int>(rw); ++x) {
            TEST_ASSERT_EQUAL(expected.getPixel(x, y), actual.getPixel(x, y));
        }
    }
}

void test_app_controller_navigation_and_partial_dirty_rect() {
    gfx::Canvas canvas;
    gfx::BuiltinAsciiFont ascii(12, 14);
    gfx::FontRenderer font(&ascii);
    display_sched::RefreshScheduler sched({.fullCleanEveryPages = 2});
    ui::AppController app(canvas, font, sched);

    // Boot -> ModeSelect FULL_CLEAN
    const auto r0 = app.init(ui::PageId::kModeSelect);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(hal::RefreshMode::kFullClean), static_cast<int>(r0.refreshMode));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ui::PageId::kModeSelect), static_cast<int>(r0.activePage));

    // Focus move in ModeSelect -> PARTIAL_RECT smaller than full screen
    const auto r1 = app.handleEvent(input::InputEvent::kRightShort);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(hal::RefreshMode::kPartialRect), static_cast<int>(r1.refreshMode));
    TEST_ASSERT_EQUAL_UINT16(1, r1.focusIndex);
    TEST_ASSERT_TRUE(r1.dirtyRect.w < gfx::Canvas::kWidth);

    // Enter Clock via RightLong -> FULL_CLEAN
    const auto r2 = app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ui::PageId::kClock), static_cast<int>(r2.activePage));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(hal::RefreshMode::kFullClean), static_cast<int>(r2.refreshMode));

    // Mid hold 2s -> back to ModeSelect (focus 0 = Files/Library, focus 5 = Last Read)
    const auto r3 = app.handleEvent(input::InputEvent::kMidHold2s);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ui::PageId::kModeSelect), static_cast<int>(r3.activePage));

    // MidShort wraps backward from focus 0 to focus 5 (Last Read bar) -> Enter Reader via RightLong
    const auto rWrap = app.handleEvent(input::InputEvent::kMidShort);
    TEST_ASSERT_EQUAL_UINT16(5, rWrap.focusIndex);
    const auto rLastRead = app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ui::PageId::kReader), static_cast<int>(rLastRead.activePage));
    const auto p1 = app.handleEvent(input::InputEvent::kRightShort);
    TEST_ASSERT_EQUAL_UINT16(2, app.readerPage());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(hal::RefreshMode::kPartialFull), static_cast<int>(p1.refreshMode));

    const auto p2 = app.handleEvent(input::InputEvent::kRightShort);
    TEST_ASSERT_EQUAL_UINT16(3, app.readerPage());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(hal::RefreshMode::kFullClean), static_cast<int>(p2.refreshMode));
}

void test_config_store_roundtrip_and_corruption_fallback() {
    class SmallMemStore : public hal::IIndexStore {
    public:
        uint32_t size() const override { return len_; }
        size_t readAt(uint32_t off, uint8_t* dst, size_t n) const override {
            if (off >= len_) return 0;
            const size_t k = (n < len_ - off) ? n : (len_ - off);
            std::memcpy(dst, buf_ + off, k);
            return k;
        }
        bool writeAt(uint32_t off, const uint8_t* src, size_t n) override {
            if (off + n > sizeof(buf_)) return false;
            std::memcpy(buf_ + off, src, n);
            if (off + n > len_) len_ = static_cast<uint32_t>(off + n);
            return true;
        }
        bool truncate(uint32_t newSize) override {
            len_ = newSize;
            return true;
        }
        size_t previous(uint8_t* dst, size_t n) const override {
            if (!backupValid || n < sizeof(backup)) return 0;
            std::memcpy(dst, &backup, sizeof(backup));
            return sizeof(backup);
        }
        services::ReaderConfig backup{};
        bool backupValid = false;
        uint8_t buf_[512]{};
        uint32_t len_ = 0;
    } store;

    services::ReaderConfig cfg{};
    cfg.utcOffsetMinutes = -210;
    cfg.fullCleanEveryPages = 5;
    cfg.lastBookOffset = 123456u;
    std::strcpy(cfg.activeFontPath, "/fonts/hei16.rfnt");
    std::strcpy(cfg.wifiSsid, "HomeWiFi");
    TEST_ASSERT_TRUE(services::ConfigStore::save(store, cfg));

    services::ReaderConfig loaded{};
    TEST_ASSERT_TRUE(services::ConfigStore::load(store, loaded));
    TEST_ASSERT_EQUAL_INT16(-210, loaded.utcOffsetMinutes);
    TEST_ASSERT_EQUAL_UINT16(5, loaded.fullCleanEveryPages);
    TEST_ASSERT_EQUAL_UINT32(123456u, loaded.lastBookOffset);
    TEST_ASSERT_EQUAL_STRING("/fonts/hei16.rfnt", loaded.activeFontPath);
    TEST_ASSERT_EQUAL_STRING("HomeWiFi", loaded.wifiSsid);

    // Flip a byte to simulate flash corruption -> must reject and return safe defaults
    store.buf_[10] ^= 0xFFu;
    services::ReaderConfig fallback{};
    TEST_ASSERT_FALSE(services::ConfigStore::load(store, fallback));
    TEST_ASSERT_EQUAL_UINT16(10, fallback.fullCleanEveryPages);

    store.backup = loaded;
    store.backupValid = true;
    TEST_ASSERT_TRUE(services::ConfigStore::load(store, fallback));
    TEST_ASSERT_EQUAL_STRING("HomeWiFi", fallback.wifiSsid);
    store.backupValid = false;
    auto invalid = cfg;
    invalid.rightKeyPin = 4;
    TEST_ASSERT_FALSE(services::ConfigStore::save(store, invalid));
    invalid = cfg;
    invalid.autoSleepMinutes = 65535;
    TEST_ASSERT_FALSE(services::ConfigStore::save(store, invalid));

    // Rebuild a v1 record with the original packed layout and FNV checksum.
    cfg.version = 1;
    constexpr size_t prefix = offsetof(services::ReaderConfig, utcOffsetMinutes);
    std::memcpy(store.buf_, &cfg, prefix);
    uint32_t checksum = 2166136261u;
    for (size_t i = 0; i < prefix; ++i) checksum = (checksum ^ store.buf_[i]) * 16777619u;
    std::memcpy(store.buf_ + prefix, &checksum, sizeof(checksum));
    store.len_ = prefix + sizeof(checksum);
    TEST_ASSERT_TRUE(services::ConfigStore::load(store, fallback));
    TEST_ASSERT_EQUAL_INT16(480, fallback.utcOffsetMinutes);
    TEST_ASSERT_EQUAL_UINT32(123456u, fallback.lastBookOffset);
    TEST_ASSERT_EQUAL_STRING("HomeWiFi", fallback.wifiSsid);
    TEST_ASSERT_TRUE(services::ConfigStore::validate(fallback));
    store.buf_[10] ^= 1;
    TEST_ASSERT_FALSE(services::ConfigStore::load(store, fallback));

    // Rebuild a v2 record (with utcOffsetMinutes, before ntpServer) and verify v2 -> v3 migration.
    cfg.version = 2;
    cfg.utcOffsetMinutes = -300;
    constexpr size_t v2Prefix = offsetof(services::ReaderConfig, ntpServer);
    std::memcpy(store.buf_, &cfg, v2Prefix);
    uint32_t v2Sum = 2166136261u;
    for (size_t i = 0; i < v2Prefix; ++i) v2Sum = (v2Sum ^ store.buf_[i]) * 16777619u;
    std::memcpy(store.buf_ + v2Prefix, &v2Sum, sizeof(v2Sum));
    store.len_ = v2Prefix + sizeof(v2Sum);
    TEST_ASSERT_TRUE(services::ConfigStore::load(store, fallback));
    TEST_ASSERT_EQUAL_UINT16(services::ReaderConfig::kCurrentVersion, fallback.version);
    TEST_ASSERT_EQUAL_INT16(-300, fallback.utcOffsetMinutes);
    TEST_ASSERT_EQUAL_STRING("", fallback.ntpServer);
    std::strcpy(fallback.ntpServer, "time.apple.com");
    TEST_ASSERT_TRUE(services::ConfigStore::save(store, fallback));
    services::ReaderConfig loadedV4{};
    TEST_ASSERT_TRUE(services::ConfigStore::load(store, loadedV4));
    TEST_ASSERT_EQUAL_STRING("time.apple.com", loadedV4.ntpServer);
    TEST_ASSERT_EQUAL_STRING("zh-CN", loadedV4.localeCode());
    std::strcpy(loadedV4.ntpServer, "bad host");
    TEST_ASSERT_FALSE(services::ConfigStore::save(store, loadedV4));

    // Verify v3 -> v4 binary migration preserves legacy language flag into locale[8]
    {
        services::ReaderConfig v3{};
        v3.version = 3;
        v3.flags = static_cast<uint8_t>(v3.flags | services::ReaderConfig::kLangMask);
        std::strcpy(v3.ntpServer, "pool.ntp.org");
        constexpr size_t v3Prefix = offsetof(services::ReaderConfig, locale);
        uint8_t rawV3[v3Prefix + 4]{};
        std::memcpy(rawV3, &v3, v3Prefix);
        const uint32_t csum = hal::checksum32(rawV3, v3Prefix);
        std::memcpy(rawV3 + v3Prefix, &csum, sizeof(csum));
        store.replace(rawV3, sizeof(rawV3));

        services::ReaderConfig migrated{};
        TEST_ASSERT_TRUE(services::ConfigStore::load(store, migrated));
        TEST_ASSERT_EQUAL_UINT16(services::ReaderConfig::kCurrentVersion, migrated.version);
        TEST_ASSERT_EQUAL_STRING("en", migrated.localeCode());
        TEST_ASSERT_EQUAL_UINT8(1, migrated.language());
        TEST_ASSERT_EQUAL_STRING("pool.ntp.org", migrated.ntpServer);
    }

    // Verify bitfield helpers & resetDefaults preserving language/Wi-Fi/book progress
    loaded.setLayoutPreset(2);
    loaded.setLocale("en");
    loaded.setHideStatusBar(true);
    loaded.setKinsokuEnabled(false);
    loaded.setKeepAsciiWords(false);
    loaded.setBootToReader(true);
    loaded.autoSleepMinutes = 30;
    loaded.rtcChipType = 1;
    TEST_ASSERT_EQUAL_UINT8(2, loaded.layoutPreset());
    TEST_ASSERT_EQUAL_UINT8(1, loaded.language());
    TEST_ASSERT_EQUAL_STRING("en", loaded.localeCode());
    TEST_ASSERT_TRUE(loaded.hideStatusBar());
    TEST_ASSERT_FALSE(loaded.kinsokuEnabled());
    TEST_ASSERT_FALSE(loaded.keepAsciiWords());
    TEST_ASSERT_TRUE(loaded.bootToReader());

    services::ConfigStore::resetDefaults(loaded, true);
    TEST_ASSERT_EQUAL_UINT16(10, loaded.fullCleanEveryPages);
    TEST_ASSERT_EQUAL_UINT16(10, loaded.autoSleepMinutes);
    TEST_ASSERT_EQUAL_UINT8(0, loaded.layoutPreset());
    TEST_ASSERT_EQUAL_UINT8(1, loaded.language());
    TEST_ASSERT_EQUAL_STRING("en", loaded.localeCode());
    TEST_ASSERT_FALSE(loaded.hideStatusBar());
    TEST_ASSERT_TRUE(loaded.kinsokuEnabled());
    TEST_ASSERT_TRUE(loaded.keepAsciiWords());
    TEST_ASSERT_FALSE(loaded.bootToReader());
    TEST_ASSERT_EQUAL_UINT8(0, loaded.rtcChipType);
    TEST_ASSERT_EQUAL_UINT32(123456u, loaded.lastBookOffset);
    TEST_ASSERT_EQUAL_STRING("", loaded.activeFontPath);
    TEST_ASSERT_EQUAL_STRING("HomeWiFi", loaded.wifiSsid);

    // Full factory reset (keepNetworkAndBook = false) resets locale back to default zh-CN
    services::ReaderConfig fullReset = loaded;
    services::ConfigStore::resetDefaults(fullReset, false);
    TEST_ASSERT_EQUAL_STRING("zh-CN", fullReset.localeCode());
    TEST_ASSERT_EQUAL_UINT8(0, fullReset.language());

    // Verify lastBookFromSd media distinction (SD vs LittleFS) & 96-byte path support
    const char* longPath = "/books/subfolder_long_name_for_utf8_test/volume_01_chapter_all.txt";
    loaded.setLastBook(longPath, true);
    TEST_ASSERT_TRUE(loaded.matchesLastBook(longPath, true));
    TEST_ASSERT_FALSE(loaded.matchesLastBook(longPath, false));
    TEST_ASSERT_EQUAL_STRING(longPath, loaded.lastBookPath);
}

void test_app_controller_settings_edit_and_reset() {
    gfx::Canvas canvas;
    gfx::BuiltinAsciiFont ascii(12, 14);
    gfx::FontRenderer font(&ascii);
    display_sched::RefreshScheduler sched({.fullCleanEveryPages = 10});
    services::ReaderConfig cfg{};
    TEST_ASSERT_EQUAL_STRING("", cfg.activeFontPath);
    std::strcpy(cfg.activeFontPath, "/fonts/custom16.rfnt");
    std::strcpy(cfg.wifiSsid, "MyNet");

    ui::AppController app(canvas, font, sched);
    app.bindConfig(&cfg);
    app.init(ui::PageId::kSettings);

    // Group 0: Reading & Type (enter group 0)
    app.handleEvent(input::InputEvent::kRightLong);

    // 0: Reader Orientation (Landscape -> Portrait)
    const auto rOrient = app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(hal::RefreshMode::kPartialRect), static_cast<int>(rOrient.refreshMode));
    TEST_ASSERT_TRUE(cfg.readerPortrait());
    TEST_ASSERT_TRUE(app.consumeConfigChanged());

    // 1: Font Size (16 -> 18)
    app.handleEvent(input::InputEvent::kRightShort);
    const auto rFont = app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(hal::RefreshMode::kPartialRect), static_cast<int>(rFont.refreshMode));
    TEST_ASSERT_EQUAL_UINT8(18, cfg.fontPixelSize);
    TEST_ASSERT_TRUE(app.consumeConfigChanged());

    // 2: Active Font (external -> built-in "")
    app.handleEvent(input::InputEvent::kRightShort);
    const auto rFontReset = app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(hal::RefreshMode::kPartialRect), static_cast<int>(rFontReset.refreshMode));
    TEST_ASSERT_EQUAL_STRING("", cfg.activeFontPath);
    TEST_ASSERT_TRUE(app.consumeConfigChanged());
    TEST_ASSERT_TRUE(app.consumeFontChanged());

    // 3: Layout Preset (0 -> 1)
    app.handleEvent(input::InputEvent::kRightShort);
    const auto rLayout = app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(hal::RefreshMode::kPartialRect), static_cast<int>(rLayout.refreshMode));
    TEST_ASSERT_EQUAL_UINT8(1, cfg.layoutPreset());
    TEST_ASSERT_TRUE(app.consumeConfigChanged());

    // 3: Status Bar (Show -> Hide)
    app.handleEvent(input::InputEvent::kRightShort);
    app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_TRUE(cfg.hideStatusBar());

    // 4: CJK Kinsoku (On -> Off)
    app.handleEvent(input::InputEvent::kRightShort);
    app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_FALSE(cfg.kinsokuEnabled());

    // 5: Word Wrap (Keep -> Split)
    app.handleEvent(input::InputEvent::kRightShort);
    app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_FALSE(cfg.keepAsciiWords());

    // 6: Full Clean Every (10 -> 15) and updates RefreshScheduler policy
    app.handleEvent(input::InputEvent::kRightShort);
    app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_EQUAL_UINT16(15, cfg.fullCleanEveryPages);
    TEST_ASSERT_EQUAL_UINT16(15, sched.policy().fullCleanEveryPages);
    TEST_ASSERT_TRUE(app.consumeConfigChanged());

    // Back to Settings root -> Group 1: Power & Keys
    app.handleEvent(input::InputEvent::kMidLong);
    app.handleEvent(input::InputEvent::kRightShort);
    app.handleEvent(input::InputEvent::kRightLong);

    // 0: Auto Sleep (10 -> 15)
    app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_EQUAL_UINT16(15, cfg.autoSleepMinutes);

    // 1: Right Hold 2s (0=Sleep -> 1=Sync)
    app.handleEvent(input::InputEvent::kRightShort);
    app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_EQUAL_UINT8(1, cfg.rightHold2sAction);

    // 2: Boot Page (Modes -> Reader)
    app.handleEvent(input::InputEvent::kRightShort);
    app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_TRUE(cfg.bootToReader());

    // 3: Full Clean Now -> FULL_CLEAN
    app.handleEvent(input::InputEvent::kRightShort);
    const auto rClean = app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(hal::RefreshMode::kFullClean), static_cast<int>(rClean.refreshMode));

    // Test RightHold2s == 1 (WebSync) jumps to Transfer page, then MidLong returns to Settings
    const auto rSync = app.handleEvent(input::InputEvent::kRightHold2s);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ui::PageId::kTransfer), static_cast<int>(rSync.activePage));
    const auto rBack = app.handleEvent(input::InputEvent::kMidLong);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ui::PageId::kSettings), static_cast<int>(rBack.activePage));

    // Back to Settings root -> Group 2: Time & Hardware
    app.handleEvent(input::InputEvent::kMidLong);
    app.handleEvent(input::InputEvent::kRightShort);
    app.handleEvent(input::InputEvent::kRightLong);

    // 0: Zone editing, cancel, save without resyncing the RTC.
    app.handleEvent(input::InputEvent::kRightLong);
    app.handleEvent(input::InputEvent::kMidShort);
    app.handleEvent(input::InputEvent::kMidLong);
    TEST_ASSERT_EQUAL_INT16(0, cfg.utcOffsetMinutes);
    app.handleEvent(input::InputEvent::kRightLong);
    for (int i = 0; i < 5; ++i) app.handleEvent(input::InputEvent::kMidShort);
    app.handleEvent(input::InputEvent::kRightShort);
    app.handleEvent(input::InputEvent::kRightShort);
    app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_EQUAL_INT16(330, cfg.utcOffsetMinutes);
    TEST_ASSERT_TRUE(app.consumeConfigChanged());
    TEST_ASSERT_FALSE(app.consumeTelemetryRefreshRequested());

    // 1: RTC Chip (BL8025T -> RX8025T) + telemetry refresh flag
    app.handleEvent(input::InputEvent::kRightShort);
    app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_EQUAL_UINT8(1, cfg.rtcChipType);
    TEST_ASSERT_TRUE(app.consumeTelemetryRefreshRequested());

    // 2: Right Key Pin (0=Auto -> 3=GPIO3 -> 5=GPIO5)
    app.handleEvent(input::InputEvent::kRightShort);
    app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_EQUAL_UINT8(3, cfg.rightKeyPin);
    app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_EQUAL_UINT8(5, cfg.rightKeyPin);
    TEST_ASSERT_TRUE(app.consumeConfigChanged());

    // Back to Settings root -> Group 3: System & About
    app.handleEvent(input::InputEvent::kMidLong);
    app.handleEvent(input::InputEvent::kRightShort);
    app.handleEvent(input::InputEvent::kRightLong);

    // 0: Language (zh-CN -> en)
    const auto rLang = app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_TRUE(rLang.refreshMode != hal::RefreshMode::kNone);
    TEST_ASSERT_EQUAL_UINT8(1, cfg.language());
    TEST_ASSERT_EQUAL_STRING("en", cfg.localeCode());
    TEST_ASSERT_TRUE(app.consumeConfigChanged());

    // 1: Device Info -> full-screen divider view and dismiss
    app.handleEvent(input::InputEvent::kRightShort);
    const auto rInfo = app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(hal::RefreshMode::kFullClean), static_cast<int>(rInfo.refreshMode));
    TEST_ASSERT_TRUE(canvas.getPixel(166, 40));  // Center vertical divider in Device Info
    const auto rInfoClose = app.handleEvent(input::InputEvent::kRightShort);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(hal::RefreshMode::kFullClean), static_cast<int>(rInfoClose.refreshMode));

    // 2: Reset Config -> default Cancel does not reset; selecting Reset restores defaults
    app.handleEvent(input::InputEvent::kRightShort);
    app.handleEvent(input::InputEvent::kRightLong);   // Open confirm (Cancel focused)
    TEST_ASSERT_TRUE(canvas.getPixel(32, 22));        // Modal outer frame
    app.handleEvent(input::InputEvent::kRightLong);   // Confirm Cancel
    TEST_ASSERT_EQUAL_UINT16(15, cfg.fullCleanEveryPages);

    app.handleEvent(input::InputEvent::kRightLong);   // Open confirm again
    app.handleEvent(input::InputEvent::kRightShort);  // Move focus to Reset
    app.handleEvent(input::InputEvent::kRightLong);   // Confirm Reset
    TEST_ASSERT_EQUAL_UINT16(10, cfg.fullCleanEveryPages);
    TEST_ASSERT_EQUAL_UINT16(10, cfg.autoSleepMinutes);
    TEST_ASSERT_FALSE(cfg.readerPortrait());
    TEST_ASSERT_EQUAL_UINT8(16, cfg.fontPixelSize);
    TEST_ASSERT_EQUAL_UINT8(0, cfg.layoutPreset());
    TEST_ASSERT_EQUAL_UINT8(1, cfg.language());
    TEST_ASSERT_EQUAL_STRING("en", cfg.localeCode());
    TEST_ASSERT_EQUAL_UINT8(0, cfg.rtcChipType);
    TEST_ASSERT_EQUAL_UINT8(0, cfg.rightKeyPin);
    TEST_ASSERT_EQUAL_INT16(0, cfg.utcOffsetMinutes);
    TEST_ASSERT_EQUAL_STRING("MyNet", cfg.wifiSsid);
}

void test_right_key_auto_detector() {
    input::RightKeyAutoDetector det(25);
    bool pressed = false;

    // 1) Short <25ms glitch on GPIO3 (e.g. UART RX noise) must NOT lock
    TEST_ASSERT_EQUAL_UINT8(0, det.update(true, false, 100, pressed));
    TEST_ASSERT_TRUE(pressed);
    TEST_ASSERT_EQUAL_UINT8(0, det.update(true, false, 120, pressed));
    TEST_ASSERT_EQUAL_UINT8(0, det.update(false, false, 124, pressed));
    TEST_ASSERT_FALSE(pressed);
    TEST_ASSERT_EQUAL_UINT8(0, det.lockedPin());

    // 2) Both pins low simultaneously must NOT lock
    TEST_ASSERT_EQUAL_UINT8(0, det.update(true, true, 200, pressed));
    TEST_ASSERT_EQUAL_UINT8(0, det.update(true, true, 250, pressed));
    TEST_ASSERT_EQUAL_UINT8(0, det.lockedPin());

    // 3) Sustained >=25ms press on GPIO3 locks to 3
    TEST_ASSERT_EQUAL_UINT8(0, det.update(true, false, 300, pressed));
    TEST_ASSERT_TRUE(pressed);
    TEST_ASSERT_EQUAL_UINT8(3, det.update(true, false, 325, pressed));
    TEST_ASSERT_EQUAL_UINT8(3, det.lockedPin());

    // Once locked to 3, GPIO5 low is ignored
    TEST_ASSERT_EQUAL_UINT8(0, det.update(false, true, 400, pressed));
    TEST_ASSERT_FALSE(pressed);

    // 4) Reset to Auto (0) and detect GPIO5
    det.setLockedPin(0);
    TEST_ASSERT_EQUAL_UINT8(0, det.lockedPin());
    TEST_ASSERT_EQUAL_UINT8(0, det.update(false, true, 500, pressed));
    TEST_ASSERT_TRUE(pressed);
    TEST_ASSERT_EQUAL_UINT8(5, det.update(false, true, 525, pressed));
    TEST_ASSERT_EQUAL_UINT8(5, det.lockedPin());
    TEST_ASSERT_EQUAL_UINT8(0, det.update(true, false, 600, pressed));
    TEST_ASSERT_FALSE(pressed);
}

void test_library_open_persists_index_bookmarks_and_last_book() {
    class TestMemIndexStore : public hal::IIndexStore {
    public:
        uint32_t size() const override { return len_; }
        size_t readAt(uint32_t off, uint8_t* dst, size_t n) const override {
            if (off >= len_) return 0;
            const size_t k = (n < len_ - off) ? n : (len_ - off);
            std::memcpy(dst, buf_ + off, k);
            return k;
        }
        bool writeAt(uint32_t off, const uint8_t* src, size_t n) override {
            if (off + n > sizeof(buf_)) return false;
            std::memcpy(buf_ + off, src, n);
            if (off + n > len_) len_ = static_cast<uint32_t>(off + n);
            return true;
        }
        bool truncate(uint32_t newSize) override {
            len_ = newSize;
            return true;
        }
        uint8_t buf_[1024]{};
        uint32_t len_ = 0;
    };

    class MockMemLibrary : public hal::IBookLibrary {
    public:
        MockMemLibrary(const char* text0, const char* text1)
            : s0_(text0), s1_(text1) {}
        uint16_t refresh() override { return 2; }
        uint16_t count() const override { return 2; }
        bool getEntry(uint16_t index, hal::BookEntry& out) const override {
            if (index == 0) {
                std::snprintf(out.name, sizeof(out.name), "BookA.txt");
                std::snprintf(out.path, sizeof(out.path), "/books/BookA.txt");
                out.fileSize = s0_.size();
                out.fromSd = true;
                return true;
            }
            if (index == 1) {
                std::snprintf(out.name, sizeof(out.name), "BookB.txt");
                std::snprintf(out.path, sizeof(out.path), "/books/BookB.txt");
                out.fileSize = s1_.size();
                out.fromSd = true;
                return true;
            }
            return false;
        }
        const hal::IReadStream* openBook(uint16_t index) override {
            active_ = index;
            return (index == 0) ? &s0_ : &s1_;
        }
        const hal::IReadStream* openBookByPath(const char* path, bool sd) override {
            if (!sd || std::strcmp(path, "/books/BookA.txt")) return nullptr;
            return openBook(0);
        }
        void closeActiveBook() override { active_ = 0xFFFFu; }
        const hal::IReadStream* activeStream() const override {
            if (active_ == 0) return &s0_;
            if (active_ == 1) return &s1_;
            return nullptr;
        }
        hal::IIndexStore* activeIndexStore() override {
            if (active_ == 0) return &idx0_;
            if (active_ == 1) return &idx1_;
            return nullptr;
        }
        hal::IIndexStore* activeBookmarkStore() override {
            if (active_ == 0) return &bmk0_;
            if (active_ == 1) return &bmk1_;
            return nullptr;
        }

        hal::MemoryReadStream s0_;
        hal::MemoryReadStream s1_;
        TestMemIndexStore idx0_;
        TestMemIndexStore idx1_;
        TestMemIndexStore bmk0_;
        TestMemIndexStore bmk1_;
        uint16_t active_ = 0xFFFFu;
    };

    const char* bookA = "Chapter 1: Alpha\nLine 1\nLine 2\nLine 3\nLine 4\nLine 5\nLine 6\nLine 7\nLine 8\nLine 9\n";
    const char* bookB = "Chapter 1: Beta\nBeta content line.\n";
    MockMemLibrary lib(bookA, bookB);

    gfx::Canvas canvas;
    gfx::BuiltinAsciiFont ascii(12, 14);
    gfx::FontRenderer font(&ascii);
    display_sched::RefreshScheduler sched;
    reader::ReaderEngine engine(font);
    reader::ChapterScanner chapters;
    reader::BookmarkStore bookmarks;
    services::ReaderConfig cfg{};

    ui::AppController app(canvas, font, sched);
    app.bindConfig(&cfg);
    app.bindLibrary(&lib);
    app.bindReader(&engine, "Guide");
    app.bindChapters(&chapters);
    app.bindBookmarks(&bookmarks);

    app.init(ui::PageId::kLibrary);
    // Select BookA (index 0) -> opens File Action Menu (Open & Read focused) -> confirm open
    app.handleEvent(input::InputEvent::kRightLong);
    app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_EQUAL_STRING("/books/BookA.txt", cfg.lastBookPath);
    TEST_ASSERT_TRUE(lib.idx0_.size() >= sizeof(reader::RidxHeader));
    TEST_ASSERT_TRUE(app.consumeConfigChanged());

    // Open Reader Menu -> MidShort wraps backward directly to Bookmark (item 4) -> RightLong toggles bookmark on BookA
    app.handleEvent(input::InputEvent::kRightLong);
    app.handleEvent(input::InputEvent::kMidShort);
    app.handleEvent(input::InputEvent::kRightLong);
    TEST_ASSERT_EQUAL_UINT8(1, bookmarks.count());
    TEST_ASSERT_TRUE(lib.bmk0_.size() > 0u);

    app.handleEvent(input::InputEvent::kRightShort);
    TEST_ASSERT_EQUAL(2, engine.currentPageNumber());
    app.consumeConfigChanged();
    app.tickProgress(0xffffff00u);
    app.tickProgress(59743);
    TEST_ASSERT_FALSE(app.consumeConfigChanged());
    app.tickProgress(59744);
    TEST_ASSERT_TRUE(app.consumeConfigChanged());
    // Return to Library, switch to BookB (index 1) via File Action Menu -> bookmarks cleared for BookB
    app.handleEvent(input::InputEvent::kMidLong);
    app.handleEvent(input::InputEvent::kRightShort);
    app.handleEvent(input::InputEvent::kRightLong);  // Open File Action Menu
    app.handleEvent(input::InputEvent::kRightLong);  // Open & Read
    TEST_ASSERT_EQUAL_STRING("/books/BookB.txt", cfg.lastBookPath);
    TEST_ASSERT_EQUAL_UINT8(0, bookmarks.count());

    // Switch back to BookA via MidShort -> persisted bookmark reloads automatically!
    app.handleEvent(input::InputEvent::kMidLong);
    app.handleEvent(input::InputEvent::kMidShort);
    app.handleEvent(input::InputEvent::kRightLong);  // Open File Action Menu
    app.handleEvent(input::InputEvent::kRightLong);  // Open & Read
    TEST_ASSERT_EQUAL_STRING("/books/BookA.txt", cfg.lastBookPath);
    TEST_ASSERT_EQUAL_UINT8(1, bookmarks.count());
    TEST_ASSERT_EQUAL(2, engine.currentPageNumber());
    cfg.lastBookOffset = 0;
    TEST_ASSERT_TRUE(app.resumeLastBook());
    TEST_ASSERT_EQUAL(2, engine.currentPageNumber());
    for (int i = 0; i < 20; ++i) {
        TEST_ASSERT_TRUE(app.handleEvent(input::InputEvent::kMidLong).activePage == ui::PageId::kLibrary);
        TEST_ASSERT_TRUE(app.handleEvent(input::InputEvent::kRightLong).activePage == ui::PageId::kLibrary);  // Action sheet
        TEST_ASSERT_TRUE(app.handleEvent(input::InputEvent::kRightLong).activePage == ui::PageId::kReader);   // Open
    }
}

void test_i18n_strings_and_embedded_ui_cjk_font() {
    gfx::BuiltinUiCjkFont cjkFont(12, 14);
    uint8_t scratch[gfx::FontRenderer::kScratchSize]{};

    auto assertUiGlyphsCovered = [&](const char* str) {
        TEST_ASSERT_NOT_NULL(str);
        TEST_ASSERT_TRUE(str[0] != '\0');
        const size_t len = std::strlen(str);
        size_t pos = 0;
        while (pos < len) {
            const auto dec = gfx::decodeUtf8(str + pos, len - pos);
            TEST_ASSERT_TRUE(dec.valid);
            if (dec.codepoint >= 0x80u && gfx::BuiltinUiCjkFont::isAvailable()) {
                gfx::GlyphMetrics m{};
                TEST_ASSERT_TRUE(cjkFont.loadGlyph(dec.codepoint, m, scratch, sizeof(scratch)));
            }
            pos += dec.bytesConsumed;
        }
    };

    if (gfx::BuiltinUiCjkFont::isAvailable()) {
        // Native 12px ASCII must be embedded directly in BuiltinUiCjkFont so UI text never
        // falls back to 16->12 nearest-neighbor downscaling.
        for (uint32_t cp = 0x20u; cp <= 0x7Eu; ++cp) {
            uint8_t adv = 0;
            gfx::GlyphMetrics m{};
            TEST_ASSERT_TRUE(cjkFont.measureAdvance(cp, adv));
            TEST_ASSERT_TRUE(adv > 0u && adv <= 16u);
            TEST_ASSERT_TRUE(cjkFont.loadGlyph(cp, m, scratch, sizeof(scratch)));
            TEST_ASSERT_EQUAL_UINT8(adv, m.advanceX);
        }
    }

    // Locale resolution and metadata
    ui::Lang matched = ui::Lang::kZhCn;
    TEST_ASSERT_TRUE(ui::isSupportedLocale("zh-CN", &matched));
    TEST_ASSERT_TRUE(matched == ui::Lang::kZhCn);
    TEST_ASSERT_TRUE(ui::isSupportedLocale("en-US", &matched));
    TEST_ASSERT_TRUE(matched == ui::Lang::kEn);
    TEST_ASSERT_FALSE(ui::isSupportedLocale("xx-ZZ", &matched));
    TEST_ASSERT_TRUE(ui::localeShowLunar(ui::Lang::kZhCn));
    TEST_ASSERT_FALSE(ui::localeShowLunar(ui::Lang::kEn));
    TEST_ASSERT_EQUAL_STRING("zh-CN", ui::localeCode(ui::Lang::kZhCn));
    TEST_ASSERT_EQUAL_STRING("en", ui::localeCode(ui::Lang::kEn));
    assertUiGlyphsCovered(ui::localeNativeName(ui::Lang::kZhCn));
    TEST_ASSERT_EQUAL_STRING("English", ui::localeNativeName(ui::Lang::kEn));

    const uint16_t count = static_cast<uint16_t>(ui::StrId::kCount);
    for (uint16_t i = 0; i < count; ++i) {
        const auto id = static_cast<ui::StrId>(i);
        const char* zh = ui::tr(ui::Lang::kZhCn, id);
        const char* en = ui::tr(ui::Lang::kEn, id);
        assertUiGlyphsCovered(zh);
        TEST_ASSERT_NOT_NULL(en);
        TEST_ASSERT_TRUE(en[0] != '\0');
    }

    // Weekdays, weather conditions/day slots, lunar labels, duration, and sample book
    for (uint8_t d = 0; d < 7; ++d) {
        assertUiGlyphsCovered(ui::weekdayName(ui::Lang::kZhCn, d));
        TEST_ASSERT_TRUE(ui::weekdayName(ui::Lang::kEn, d)[0] != '\0');
    }
    for (uint8_t c = 1; c < static_cast<uint8_t>(services::WeatherCondCode::kCount); ++c) {
        assertUiGlyphsCovered(ui::weatherConditionName(ui::Lang::kZhCn, c));
        TEST_ASSERT_TRUE(ui::weatherConditionName(ui::Lang::kEn, c)[0] != '\0');
        TEST_ASSERT_NOT_NULL(ui::weatherIcon16ByCode(c));
        TEST_ASSERT_NOT_NULL(ui::weatherIcon24ByCode(c));
    }
    for (uint8_t s = 1; s < static_cast<uint8_t>(services::WeatherDaySlot::kCount); ++s) {
        assertUiGlyphsCovered(ui::weatherDaySlotName(ui::Lang::kZhCn, s));
        TEST_ASSERT_TRUE(ui::weatherDaySlotName(ui::Lang::kEn, s)[0] != '\0');
    }
    assertUiGlyphsCovered(ui::sampleBookTitle(ui::Lang::kZhCn));
    TEST_ASSERT_EQUAL_STRING("Guide", ui::sampleBookTitle(ui::Lang::kEn));
    for (uint8_t i = 0; i < 5; ++i) {
        assertUiGlyphsCovered(ui::sampleFallbackLine(ui::Lang::kZhCn, i));
        TEST_ASSERT_TRUE(ui::sampleFallbackLine(ui::Lang::kEn, i)[0] != '\0');
    }
    size_t zhBodyLen = 0, enBodyLen = 0;
    (void)ui::sampleBookBodyRaw(ui::Lang::kZhCn, &zhBodyLen);
    (void)ui::sampleBookBodyRaw(ui::Lang::kEn, &enBodyLen);
    TEST_ASSERT_TRUE(zhBodyLen > 100u);
    TEST_ASSERT_TRUE(enBodyLen > 100u);
    uint8_t head[16]{};
    TEST_ASSERT_EQUAL_UINT32(16u, static_cast<uint32_t>(ui::readSampleBookBody(ui::Lang::kEn, 0, head, 16)));
    TEST_ASSERT_EQUAL_INT(0, std::memcmp(head, "InkSlip - 2.9-in", 16));
}

void test_builtin_full_cjk_font_and_multilevel_fallback() {
    // 1) Font candidate resolver: empty path -> 0 candidates (explicit built-in)
    char cands[4][64]{};
    uint8_t px = 0;
    TEST_ASSERT_EQUAL_UINT8(0u, services::resolveFontCandidates("", 18, cands, px));
    TEST_ASSERT_EQUAL_UINT8(18u, px);
    TEST_ASSERT_EQUAL_UINT8(2u, services::resolveFontCandidates("/fonts/kai16.rfnt", 20, cands, px));
    TEST_ASSERT_EQUAL_STRING("/fonts/kai20.rfnt", cands[0]);
    TEST_ASSERT_EQUAL_STRING("/fonts/kai16.rfnt", cands[1]);

    // 2) Built-in 16px full font lookup & 16->12 UI fallback scaling
    gfx::BuiltinUiCjkFont uiFontSrc(12, 14);
    gfx::BuiltinFullCjkFont fullFontSrc(16, 18);
    gfx::BuiltinAsciiFont asciiSrc(12, 14);

    if (gfx::BuiltinFullCjkFont::isAvailable()) {
        TEST_ASSERT_TRUE(gfx::BuiltinFullCjkFont::glyphCount() >= 8000u);
        TEST_ASSERT_TRUE(gfx::BuiltinFullCjkFont::dataHash() != 0u);
        TEST_ASSERT_TRUE(gfx::BuiltinFullCjkFont::storageBytes() > 100000u);

        uint8_t scratch[gfx::FontRenderer::kScratchSize]{};
        gfx::GlyphMetrics gm{};
        // Native 16px ASCII, GB2312 ('中'), and TGH-2013 extra Hanzi ('镕', '喆', '淼')
        TEST_ASSERT_TRUE(fullFontSrc.loadGlyph('A', gm, scratch, sizeof(scratch)));
        TEST_ASSERT_TRUE(gm.advanceX > 0 && gm.advanceX <= 16);
        TEST_ASSERT_TRUE(fullFontSrc.loadGlyph(0x4E2Du, gm, scratch, sizeof(scratch)));  // 中
        TEST_ASSERT_EQUAL_UINT8(16u, gm.advanceX);
        TEST_ASSERT_TRUE(fullFontSrc.loadGlyph(0x9555u, gm, scratch, sizeof(scratch)));  // 镕 (TGH extra)
        TEST_ASSERT_TRUE(fullFontSrc.loadGlyph(0x5586u, gm, scratch, sizeof(scratch)));  // 喆 (TGH extra)
        TEST_ASSERT_TRUE(fullFontSrc.loadGlyph(0x6DFCu, gm, scratch, sizeof(scratch)));  // 淼 (TGH extra)

        uint8_t adv = 0;
        TEST_ASSERT_TRUE(fullFontSrc.measureAdvance(0x4E2Du, adv));
        TEST_ASSERT_EQUAL_UINT8(16u, adv);

        // Multi-level UI chain: 12px UI -> 16px Full (scaled to 12px) -> ASCII
        gfx::FontRenderer uiRenderer(&uiFontSrc, &fullFontSrc, &asciiSrc);
        TEST_ASSERT_EQUAL_UINT8(12u, uiRenderer.pixelSize());
        // '沪' (U+6CAA, Shanghai) is not in 260-char UI font -> falls back to 16px full & scales to 12px
        TEST_ASSERT_EQUAL_UINT16(12u, uiRenderer.measureText("\xE6\xB2\xAA"));
        gfx::Canvas canvas;
        canvas.clear(true);
        const uint16_t drawn = uiRenderer.drawText(canvas, 4, 4, "\xE6\xB2\xAA" "A");
        TEST_ASSERT_TRUE(drawn >= 12u + 6u);
    }
}

void test_upload_never_replaces_or_removes_existing_data() {
    struct MemoryFs {
        std::map<std::string, std::string> files;
        bool exists(const char* path) { return files.count(path); }
        bool remove(const char* path) { return files.erase(path); }
        bool rename(const char* a, const char* b) {
            files[b] = files.at(a);
            return remove(a);
        }
        struct File {
            std::string* data;
            explicit operator bool() const { return data; }
            size_t size() const { return data->size(); }
            void close() {}
        };
        File open(const char* name, const char*) { return {&files.at(name)}; }
    } fs;
    services::BookUpload upload;
    fs.files["/books/original.txt"] = "original";
    TEST_ASSERT_EQUAL(409, upload.prepare(fs, "original.txt", true, 42));
    upload.cancel(fs);
    TEST_ASSERT_EQUAL_STRING("original", fs.files.at("/books/original.txt").c_str());
    TEST_ASSERT_EQUAL(400, upload.prepare(fs, "../other.txt", true, 42));
    TEST_ASSERT_EQUAL(0, upload.prepare(fs, "new.txt", true, 42));
    fs.files[upload.temp()] = "short";
    TEST_ASSERT_FALSE(upload.finish(fs, 12));
    TEST_ASSERT_EQUAL(1, fs.files.size());
    TEST_ASSERT_EQUAL(0, upload.prepare(fs, "new.txt", true, 43));
    fs.files[upload.temp()] = "complete";
    TEST_ASSERT_TRUE(upload.finish(fs, 8));
    TEST_ASSERT_EQUAL_STRING("complete", fs.files.at("/books/new.txt").c_str());

    // Quick upload routes .rfnt to /fonts/ and rejects unsafe or internal extensions
    TEST_ASSERT_EQUAL(0, upload.prepare(fs, "song16.rfnt", true, 44));
    TEST_ASSERT_EQUAL_STRING("/fonts/song16.rfnt", upload.target());
    fs.files[upload.temp()] = "RFNT";
    TEST_ASSERT_TRUE(upload.finish(fs, 4));
    TEST_ASSERT_EQUAL_STRING("RFNT", fs.files.at("/fonts/song16.rfnt").c_str());
    TEST_ASSERT_EQUAL(400, upload.prepare(fs, "bad.tmp", true, 45));
    TEST_ASSERT_EQUAL(400, upload.prepare(fs, "book.txt.del", true, 45));

    // File manager upload stages safely into subdirectories and blocks protected system dirs
    TEST_ASSERT_EQUAL(400, upload.prepareInDir(fs, "/config", "a.txt", 46));
    TEST_ASSERT_EQUAL(400, upload.prepareInDir(fs, "/idx", "a.txt", 46));
    TEST_ASSERT_EQUAL(400, upload.prepareInDir(fs, "/system/sub", "a.txt", 46));
    TEST_ASSERT_EQUAL(400, upload.prepareInDir(fs, "/books/../idx", "a.txt", 46));
    TEST_ASSERT_EQUAL(0, upload.prepareInDir(fs, "/books/scifi", "notes.md", 47));
    TEST_ASSERT_EQUAL_STRING("/books/scifi/notes.md", upload.target());
    fs.files[upload.temp()] = "# hi";
    TEST_ASSERT_TRUE(upload.finish(fs, 4));
    TEST_ASSERT_EQUAL_STRING("# hi", fs.files.at("/books/scifi/notes.md").c_str());
}

void test_clock_refresh_does_not_spend_reader_clean_budget() {
    gfx::Canvas canvas;
    gfx::BuiltinAsciiFont ascii(12,14);
    gfx::FontRenderer font(&ascii);
    display_sched::RefreshScheduler sched({.fullCleanEveryPages=2});
    ui::AppController app(canvas,font,sched);
    app.init(ui::PageId::kClock);
    app.refreshTelemetryPage();
    TEST_ASSERT_EQUAL(0, sched.partialCountSinceClean());
}

void test_runtime_power_and_burst_policy() {
    using namespace ui;
    TEST_ASSERT_EQUAL(0, idleTimeoutMs(PageId::kClock,10));
    TEST_ASSERT_EQUAL(0, idleTimeoutMs(PageId::kWeather,10));
    TEST_ASSERT_EQUAL(0, idleTimeoutMs(PageId::kTransfer,10));
    TEST_ASSERT_EQUAL(180000, idleTimeoutMs(PageId::kSettings,10));
    TEST_ASSERT_EQUAL(300000, idleTimeoutMs(PageId::kLibrary,10));
    TEST_ASSERT_EQUAL(60000, idleTimeoutMs(PageId::kLibrary,1));
    TEST_ASSERT_EQUAL(0, idleTimeoutMs(PageId::kReader,0));
    display_sched::RefreshScheduler sched;
    sched.enqueuePageDelta(1, 0xffffff80u);
    sched.enqueuePageDelta(1, 0xfffffff0u);
    sched.enqueuePageDelta(1, 60);
    TEST_ASSERT_FALSE(sched.pageTurnDue(100));
    TEST_ASSERT_TRUE(sched.pageTurnDue(240));
    TEST_ASSERT_EQUAL(3,sched.consumePendingPageDelta());
    TEST_ASSERT_FALSE(sched.pageTurnDue(500));
}

void test_reader_jump_to_end_and_back() {
    gfx::Canvas canvas;
    gfx::BuiltinAsciiFont ascii(12,14);
    gfx::FontRenderer font(&ascii);
    display_sched::RefreshScheduler sched;
    ui::AppController app(canvas,font,sched);
    reader::ReaderEngine engine(font);
    std::string text(300, '\n');
    hal::MemoryReadStream stream(text.c_str());
    TEST_ASSERT_TRUE(engine.open(&stream));
    app.bindReader(&engine, "Example");
    app.init(ui::PageId::kReader);
    using E = input::InputEvent;
    auto jump = [&]() {
        app.handleEvent(E::kRightLong);
        app.handleEvent(E::kRightShort);
        app.handleEvent(E::kRightLong);
        TEST_ASSERT_TRUE(app.router().current().page == ui::PageId::kJump);
    };
    jump();
    app.handleEvent(E::kRightLong);  // Enter interactive progress scrubber (at 0%)
    app.handleEvent(E::kMidShort);   // Wrap 0% -> 100%
    app.handleEvent(E::kRightLong);  // Confirm jump to EOF
    TEST_ASSERT_TRUE(engine.currentLayout().reachedEof);
    jump();
    app.handleEvent(E::kMidShort);   // Last quick item = Previous position
    app.handleEvent(E::kRightLong);
    TEST_ASSERT_EQUAL(1, engine.currentPageNumber());
}

void test_library_delete_requires_explicit_opt_in() {
    class Library final : public hal::IBookLibrary {
    public:
        uint16_t refresh() override { return 1; }
        uint16_t count() const override { return 1; }
        bool supportsFileManager() const override { return true; }
        const char* currentLocation() const override { return "SD:/"; }
        bool getEntry(uint16_t i,hal::BookEntry& entry) const override {
            std::strcpy(entry.name,"Example.txt");
            std::strcpy(entry.path,"/Example.txt");
            return i == 0;
        }
        const hal::IReadStream* openBook(uint16_t) override { return nullptr; }
        void closeActiveBook() override {}
        bool deleteEntry(uint16_t i) override { if (!i) ++deleted; return true; }
        int deleted = 0;
    } library;
    gfx::Canvas canvas;
    gfx::BuiltinAsciiFont ascii(12,14);
    gfx::FontRenderer font(&ascii);
    display_sched::RefreshScheduler sched;
    ui::AppController app(canvas,font,sched);
    app.bindLibrary(&library);
    app.init(ui::PageId::kLibrary);
    using E = input::InputEvent;
    // File Action Menu: RightLong opens sheet -> RightShort moves to Delete -> RightLong opens confirm (Cancel default)
    for (int attempt = 0; attempt < 2; ++attempt) {
        app.handleEvent(E::kRightLong);   // Open File Action Menu (0=Open, 1=Delete, 2=Cancel)
        app.handleEvent(E::kRightShort);  // Focus Delete
        app.handleEvent(E::kRightLong);   // Open Delete confirmation dialog (defaults to Cancel)
        if (attempt) app.handleEvent(E::kRightShort);  // Move to Confirm Delete on attempt 1
        app.handleEvent(E::kRightLong);
        TEST_ASSERT_EQUAL(attempt, library.deleted);
    }
}

void test_transfer_lifecycle_cancel_timeout_and_activity() {
    services::TransferSession session;
    using State = services::TransferSession::State;
    session.start(true, 0xffffff00u);
    TEST_ASSERT_EQUAL(State::Connecting, session.state());
    TEST_ASSERT_FALSE(session.poll(false, 7743));
    TEST_ASSERT_TRUE(session.poll(false, 7744));
    TEST_ASSERT_EQUAL(State::Hotspot, session.state());
    session.activity(9000);
    TEST_ASSERT_FALSE(session.expired(608999));
    TEST_ASSERT_TRUE(session.expired(609000));
    session.start(true, 100);
    TEST_ASSERT_TRUE(session.poll(true, 200));
    TEST_ASSERT_EQUAL(State::Station, session.state());
    session.stop();
    TEST_ASSERT_FALSE(session.poll(false, 100000));
    TEST_ASSERT_EQUAL(State::Off, session.state());
    session.start(false, 10);
    TEST_ASSERT_EQUAL(State::Hotspot, session.state());
}

void test_reset_reloads_font_and_router_overflow_safe() {
    gfx::Canvas canvas;
    gfx::BuiltinAsciiFont ascii(12, 14);
    gfx::FontRenderer font(&ascii);
    display_sched::RefreshScheduler sched;
    services::ReaderConfig cfg{};
    cfg.fontPixelSize = 20;
    std::strcpy(cfg.activeFontPath, "/fonts/custom16.rfnt");
    ui::AppController app(canvas, font, sched);
    app.bindConfig(&cfg);
    app.init(ui::PageId::kSettings);
    using E = input::InputEvent;
    // Enter Group 3 (System & About via wrap-around MidShort) -> last item (Reset Config)
    app.handleEvent(E::kMidShort);
    app.handleEvent(E::kRightLong);   // Enter System & About submenu
    app.handleEvent(E::kMidShort);    // Wrap to Reset Config
    app.handleEvent(E::kRightLong);   // Open confirm dialog (defaults to Cancel)
    app.handleEvent(E::kRightShort);  // Move to Reset
    app.handleEvent(E::kRightLong);   // Confirm reset
    TEST_ASSERT_TRUE(app.consumeConfigChanged());
    TEST_ASSERT_TRUE(app.consumeFontChanged());
    TEST_ASSERT_EQUAL_UINT8(16, cfg.fontPixelSize);
    TEST_ASSERT_EQUAL_STRING("", cfg.activeFontPath);

    ui::NavigationRouter router(ui::PageId::kModeSelect);
    for (int i = 0; i < 10; ++i) {
        router.pushOrReplace(ui::PageId::kSettings, static_cast<uint16_t>(i));
    }
    TEST_ASSERT_EQUAL_UINT8(ui::NavigationRouter::kMaxDepth, router.depth());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ui::PageId::kSettings), static_cast<int>(router.current().page));
    router.pushOrReplace(ui::PageId::kTransfer, 0);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ui::PageId::kTransfer), static_cast<int>(router.current().page));
}

void test_chapter_jump_auto_turn_and_enhanced_telemetry_pages() {
    gfx::Canvas canvas;
    gfx::BuiltinAsciiFont ascii(12, 14);
    gfx::FontRenderer font(&ascii);
    display_sched::RefreshScheduler sched;
    reader::ReaderEngine engine(font);
    reader::ChapterScanner chapters;
    std::string book = "Chapter 1: Alpha\n";
    for (int i = 0; i < 20; ++i) book += "Line of chapter one content.\n";
    book += "Chapter 2: Beta\n";
    for (int i = 0; i < 20; ++i) book += "Line of chapter two content.\n";
    hal::MemoryReadStream stream(book.c_str());
    TEST_ASSERT_TRUE(engine.open(&stream));
    chapters.scanAll(stream);
    TEST_ASSERT_EQUAL_UINT16(2, chapters.count());

    ui::AppController app(canvas, font, sched);
    app.bindReader(&engine, "Story");
    app.bindChapters(&chapters);
    app.init(ui::PageId::kReader);

    using E = input::InputEvent;
    // Open Reader Menu -> Jump -> wrap to Next Chapter (last item since at Ch 1)
    app.handleEvent(E::kRightLong);
    app.handleEvent(E::kRightShort);
    app.handleEvent(E::kRightLong);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ui::PageId::kJump), static_cast<int>(app.router().current().page));
    app.handleEvent(E::kMidShort);  // Wrap to Next Chapter
    app.handleEvent(E::kRightLong);
    const uint32_t ch2 = chapters.entry(1).byteOffset;
    TEST_ASSERT_TRUE(engine.currentByteOffset() <= ch2);
    TEST_ASSERT_TRUE(engine.currentLayout().nextOffset > ch2);

    // Open Reader Menu -> Type/Layout -> wrap to Auto Turn (item 7) -> toggle Off -> 15s
    app.handleEvent(E::kRightLong);
    app.handleEvent(E::kRightShort);
    app.handleEvent(E::kRightShort);
    app.handleEvent(E::kRightLong);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ui::PageId::kReaderLayout), static_cast<int>(app.router().current().page));
    app.handleEvent(E::kMidShort);  // Wrap to Auto Turn
    app.handleEvent(E::kRightLong);
    TEST_ASSERT_EQUAL_UINT16(15u, app.autoTurnSeconds());
    app.handleEvent(E::kMidLong);   // Back to Reader

    // Verify sleep screen in reader mode renders cleanly with session time
    ui::SystemTelemetry tel{};
    tel.lunarText = "L11-12";
    tel.outdoorDetail = "Shanghai Clear 15C (8~17C)";
    tel.forecastLines[0] = "Mon Clear 8~17C";
    tel.indoorRange = "21.0~25.0C  40~52%";
    tel.sessionTimeText = "12m";
    tel.freeHeapBytes = 20480u;
    app.setTelemetry(tel);
    const auto sleepRes = app.renderSleepScreen(ui::SleepReason::kManual, true);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(hal::RefreshMode::kFullClean), static_cast<int>(sleepRes.refreshMode));
    TEST_ASSERT_TRUE(sched.totalFullRefreshes() > 0u);
    TEST_ASSERT_TRUE(sched.totalPartialRefreshes() > 0u);

    // Clock <-> Weather short-press seamless switching
    app.init(ui::PageId::kClock);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ui::PageId::kWeather),
                          static_cast<int>(app.handleEvent(E::kRightShort).activePage));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ui::PageId::kClock),
                          static_cast<int>(app.handleEvent(E::kMidShort).activePage));

    // Portrait inline reading flow keeps Reader, ReaderMenu, Jump, TOC, ReaderLayout in 128x296
    services::ReaderConfig portCfg{};
    portCfg.setReaderPortrait(true);
    app.bindConfig(&portCfg);
    app.init(ui::PageId::kReader);
    TEST_ASSERT_EQUAL_UINT16(128u, canvas.width());
    TEST_ASSERT_EQUAL_UINT16(296u, canvas.height());
    app.handleEvent(E::kRightLong);  // Open ReaderMenu in portrait
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ui::PageId::kReaderMenu),
                          static_cast<int>(app.router().current().page));
    TEST_ASSERT_EQUAL_UINT16(128u, canvas.width());
    app.handleEvent(E::kRightShort);  // Focus Jump
    app.handleEvent(E::kRightLong);   // Enter Jump in portrait
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ui::PageId::kJump),
                          static_cast<int>(app.router().current().page));
    TEST_ASSERT_EQUAL_UINT16(128u, canvas.width());
    app.handleEvent(E::kMidLong);     // Back to Reader
    TEST_ASSERT_EQUAL_UINT16(128u, canvas.width());
}

void test_qr_code_encoder_and_wifi_payload() {
    char payload[96]{};
    TEST_ASSERT_TRUE(gfx::QrCode::formatWifiPayload("InkSlip", "K7M3P9W2", payload, sizeof(payload)));
    TEST_ASSERT_EQUAL_STRING("WIFI:T:WPA;S:InkSlip;P:K7M3P9W2;;", payload);

    // Special characters in SSID / password must be backslash-escaped.
    TEST_ASSERT_TRUE(gfx::QrCode::formatWifiPayload("A;B:C\\D", "P,Q\"R", payload, sizeof(payload)));
    TEST_ASSERT_EQUAL_STRING("WIFI:T:WPA;S:A\\;B\\:C\\\\D;P:P\\,Q\\\"R;;", payload);
    TEST_ASSERT_FALSE(gfx::QrCode::formatWifiPayload("", "K7M3P9W2", payload, sizeof(payload)));

    gfx::QrCode qr;
    // Empty and oversized inputs fail cleanly.
    TEST_ASSERT_FALSE(qr.encode(""));
    std::string tooLong(107, 'x');
    TEST_ASSERT_FALSE(qr.encode(tooLong.c_str()));

    // V1 (<=17 bytes): 21x21
    TEST_ASSERT_TRUE(qr.encode("http://1.2.3.4"));
    TEST_ASSERT_EQUAL_UINT8(1u, qr.version());
    TEST_ASSERT_EQUAL_UINT8(21u, qr.size());
    // Top-left finder center (3,3) is dark, ring at (1,1) is light, outer (0,0) is dark.
    TEST_ASSERT_TRUE(qr.module(0, 0));
    TEST_ASSERT_FALSE(qr.module(1, 1));
    TEST_ASSERT_TRUE(qr.module(3, 3));
    // Always-dark module at (8, size - 8)
    TEST_ASSERT_TRUE(qr.module(8, 21 - 8));

    // V2 (18..32 bytes): http://192.168.4.1 -> 25x25
    TEST_ASSERT_TRUE(qr.encode("http://192.168.4.1"));
    TEST_ASSERT_EQUAL_UINT8(2u, qr.version());
    TEST_ASSERT_EQUAL_UINT8(25u, qr.size());
    TEST_ASSERT_TRUE(qr.module(18, 18));  // Alignment pattern center

    // V3 (33..53 bytes): Wi-Fi WPA QR -> 29x29
    TEST_ASSERT_TRUE(qr.encode("WIFI:T:WPA;S:InkSlip;P:K7M3P9W2;;"));
    TEST_ASSERT_EQUAL_UINT8(3u, qr.version());
    TEST_ASSERT_EQUAL_UINT8(29u, qr.size());
    TEST_ASSERT_TRUE(qr.module(22, 22));  // Alignment pattern center
}

void test_transfer_page_qr_layout_and_toggle() {
    gfx::Canvas canvas;
    gfx::BuiltinAsciiFont ascii(12, 14);
    gfx::BuiltinUiCjkFont cjk(12, 14);
    gfx::FontRenderer uiFont(&cjk, &ascii);
    display_sched::RefreshScheduler sched;
    ui::AppController app(canvas, uiFont, sched, &uiFont);

    ui::SystemTelemetry tel{};
    tel.wifiSsid = "InkSlip";
    tel.hotspotKey = "K7M3P9W2";
    tel.webPassword = "482916";
    tel.ipAddress = "192.168.4.1";
    app.setTelemetry(tel);

    app.init(ui::PageId::kTransfer);

    auto countInk = [&](int x0, int y0, int x1, int y1) {
        int n = 0;
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                if (canvas.getPixel(static_cast<int16_t>(x), static_cast<int16_t>(y))) ++n;
            }
        }
        return n;
    };

    // AP mode: left panel has SSID/PASS/URL/PIN, divider at x=186, right 108x108 panel has QR + white quiet zone.
    TEST_ASSERT_TRUE(countInk(6, 20, 184, 126) > 200);
    TEST_ASSERT_TRUE(countInk(196, 28, 286, 118) > 1000);
    // Quiet zone border immediately inside right QR panel must remain pure white.
    TEST_ASSERT_EQUAL_INT(0, countInk(188, 20, 196, 128));
    TEST_ASSERT_EQUAL_INT(0, countInk(288, 20, 296, 128));
    TEST_ASSERT_EQUAL_INT(0, countInk(188, 20, 296, 28));
    TEST_ASSERT_EQUAL_INT(0, countInk(188, 120, 296, 128));

    std::string fbWifi(reinterpret_cast<const char*>(canvas.data()), canvas.size());

    // Short press in AP mode toggles from Wi-Fi QR (1/2) to Web URL QR (2/2) with full clean refresh.
    const auto toggled = app.handleEvent(input::InputEvent::kRightShort);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(hal::RefreshMode::kFullClean), static_cast<int>(toggled.refreshMode));
    std::string fbWeb(reinterpret_cast<const char*>(canvas.data()), canvas.size());
    TEST_ASSERT_TRUE(fbWifi != fbWeb);
    TEST_ASSERT_TRUE(countInk(200, 32, 282, 114) > 800);

    // Toggle back restores exact Wi-Fi QR framebuffer.
    const auto toggledBack = app.handleEvent(input::InputEvent::kMidShort);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(hal::RefreshMode::kFullClean), static_cast<int>(toggledBack.refreshMode));
    std::string fbWifi2(reinterpret_cast<const char*>(canvas.data()), canvas.size());
    TEST_ASSERT_TRUE(fbWifi == fbWifi2);

    // STA mode: shows SSID/URL/PIN + Web URL QR; short press is a no-op.
    tel.wifiSsid = "HomeWiFi";
    tel.hotspotKey = "";
    tel.ipAddress = "192.168.1.36";
    app.setTelemetry(tel);
    app.init(ui::PageId::kTransfer);
    TEST_ASSERT_TRUE(countInk(200, 32, 282, 114) > 800);
    const auto staKey = app.handleEvent(input::InputEvent::kRightShort);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(hal::RefreshMode::kNone), static_cast<int>(staKey.refreshMode));
}

void test_font_renderer_tab_zero_width_and_list_clamping() {
    gfx::BuiltinAsciiFont ascii(16, 18);
    gfx::FontRenderer renderer(&ascii);
    gfx::Canvas canvas;

    // 1) Tab advances 2 * pixelSize with zero ink; zero-width chars advance 0 with zero ink.
    canvas.clear(true);
    const char zwAndTab[] = "\t\xEF\xBB\xBF\xE2\x80\x8B\xE2\x80\x8C\xE2\x80\x8D\xC2\xAD\xE2\x81\xA0";
    TEST_ASSERT_EQUAL_UINT16(32u, renderer.measureText(zwAndTab));
    TEST_ASSERT_EQUAL_UINT16(32u, renderer.drawText(canvas, 4, 4, zwAndTab, true));
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 64; ++x) {
            TEST_ASSERT_FALSE(canvas.getPixel(static_cast<int16_t>(x), static_cast<int16_t>(y)));
        }
    }

    // 2) Mixed text with zero-width chars matches plain text advance.
    TEST_ASSERT_EQUAL_UINT16(renderer.measureText("AB"),
                             renderer.measureText("A\xE2\x80\x8B\xEF\xBB\xBF" "B"));

    // 3) Library row clamps a 24px external font to <= 16px so glyphs never overflow 22px row height.
    constexpr size_t kBmpBytes = 3u * 24u;  // 24x24 solid glyph
    uint8_t rfntBuf[sizeof(gfx::RfntHeader) + sizeof(gfx::RfntGlyphEntry) + kBmpBytes]{};
    gfx::RfntHeader hdr{};
    std::memcpy(hdr.magic, "RFNT", 4);
    hdr.version = 1;
    hdr.pixelSize = 24;
    hdr.lineHeight = 26;
    hdr.ascent = 20;
    hdr.glyphCount = 1;
    std::memcpy(rfntBuf, &hdr, sizeof(hdr));

    gfx::RfntGlyphEntry e0{};
    e0.codepoint = 'A';
    e0.bitmapOffset = sizeof(gfx::RfntHeader) + sizeof(gfx::RfntGlyphEntry);
    e0.width = 24;
    e0.height = 24;
    e0.advanceX = 24;
    e0.offsetY = 0;
    std::memcpy(rfntBuf + sizeof(hdr), &e0, sizeof(e0));
    std::memset(rfntBuf + e0.bitmapOffset, 0xFF, kBmpBytes);

    gfx::MemoryRfntFont bigFont;
    TEST_ASSERT_TRUE(bigFont.open(rfntBuf, sizeof(rfntBuf)));

    class TwoBookLib : public hal::IBookLibrary {
    public:
        uint16_t refresh() override { return 2; }
        uint16_t count() const override { return 2; }
        bool getEntry(uint16_t idx, hal::BookEntry& out) const override {
            if (idx > 1) return false;
            std::strcpy(out.name, idx == 0 ? "AAA.txt" : "AAA2.txt");
            std::strcpy(out.path, idx == 0 ? "/books/AAA.txt" : "/books/AAA2.txt");
            out.fileSize = 128;
            out.fromSd = true;
            return true;
        }
        const hal::IReadStream* openBook(uint16_t) override { return nullptr; }
        void closeActiveBook() override {}
    } lib;

    gfx::BuiltinAsciiFont uiAscii(12, 14);
    gfx::FontRenderer bodyFont(&bigFont, &uiAscii);
    gfx::FontRenderer uiFont(&uiAscii);
    bodyFont.setTargetPixelSize(24);

    gfx::Canvas listCanvas;
    display_sched::RefreshScheduler sched;
    ui::AppController app(listCanvas, bodyFont, sched, &uiFont);
    app.bindLibrary(&lib);
    app.init(ui::PageId::kLibrary);

    // Row 1 (unselected, black ink on white) sits at y = 48..69 (height 22);
    // clamping to 16px keeps ink inside y = 51..66, so y = 47, 48, 69, 70 stay white.
    bool sawInkInsideRow = false;
    for (int x = 10; x < 100; ++x) {
        TEST_ASSERT_FALSE(listCanvas.getPixel(static_cast<int16_t>(x), 47));
        TEST_ASSERT_FALSE(listCanvas.getPixel(static_cast<int16_t>(x), 48));
        TEST_ASSERT_FALSE(listCanvas.getPixel(static_cast<int16_t>(x), 69));
        TEST_ASSERT_FALSE(listCanvas.getPixel(static_cast<int16_t>(x), 70));
        if (listCanvas.getPixel(static_cast<int16_t>(x), 55)) {
            sawInkInsideRow = true;
        }
    }
    TEST_ASSERT_TRUE(sawInkInsideRow);
    // Caller targetPixelSize must be restored after rendering list rows.
    TEST_ASSERT_EQUAL_UINT8(24u, bodyFont.targetPixelSize());
}

void test_font_renderer_justified_cjk_english_and_excessive_slack() {
    gfx::BuiltinAsciiFont ascii(16, 18);
    gfx::FontRenderer renderer(&ascii);
    gfx::Canvas canvas;

    // 1) CJK line ("一二三四" = 64px at 16px) justified to 70px (+2px across 3 gaps).
    canvas.clear(true);
    const char cjk4[] = "\xE4\xB8\x80\xE4\xBA\x8C\xE4\xB8\x89\xE5\x9B\x9B";
    TEST_ASSERT_EQUAL_UINT16(70u, renderer.drawTextJustified(canvas, 0, 0, 70u, cjk4, std::strlen(cjk4), true));

    // 2) Indented CJK ("\t一二三四" = 32 + 64 = 96px) justified to 102px keeps leading tab untouched.
    canvas.clear(true);
    const char indented[] = "\t\xE4\xB8\x80\xE4\xBA\x8C\xE4\xB8\x89\xE5\x9B\x9B";
    TEST_ASSERT_EQUAL_UINT16(102u, renderer.drawTextJustified(canvas, 0, 0, 102u, indented, std::strlen(indented), true));
    // First visible glyph ('一' missing box border starts at x + 1) must still start at x = 33, not shifted.
    TEST_ASSERT_FALSE(canvas.getPixel(32, 1));
    TEST_ASSERT_TRUE(canvas.getPixel(33, 1));

    // 3) Pure ASCII line with trailing space ("ab cd ") trims trailing space and stretches only word space.
    canvas.clear(true);
    const char eng[] = "ab cd ";
    const uint16_t naturalW = renderer.measureText("ab cd", 5);  // 7+7+5+7+7 = 33px
    TEST_ASSERT_EQUAL_UINT16(33u, naturalW);
    TEST_ASSERT_EQUAL_UINT16(39u, renderer.drawTextJustified(canvas, 0, 0, 39u, eng, std::strlen(eng), true));

    // 4) Excessive slack (> maxPerGap * gaps) falls back cleanly to natural left-aligned width.
    canvas.clear(true);
    TEST_ASSERT_EQUAL_UINT16(33u, renderer.drawTextJustified(canvas, 0, 0, 100u, eng, std::strlen(eng), true));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_font_renderer_justified_cjk_english_and_excessive_slack);
    RUN_TEST(test_font_renderer_tab_zero_width_and_list_clamping);
    RUN_TEST(test_qr_code_encoder_and_wifi_payload);
    RUN_TEST(test_transfer_page_qr_layout_and_toggle);
    RUN_TEST(test_reset_reloads_font_and_router_overflow_safe);
    RUN_TEST(test_chapter_jump_auto_turn_and_enhanced_telemetry_pages);
    RUN_TEST(test_transfer_lifecycle_cancel_timeout_and_activity);
    RUN_TEST(test_library_delete_requires_explicit_opt_in);
    RUN_TEST(test_reader_jump_to_end_and_back);
    RUN_TEST(test_runtime_power_and_burst_policy);
    RUN_TEST(test_clock_refresh_does_not_spend_reader_clean_budget);
    RUN_TEST(test_upload_never_replaces_or_removes_existing_data);
    RUN_TEST(test_canvas_buffer_budget_and_drawing);
    RUN_TEST(test_utf8_decoder_valid_and_malformed);
    RUN_TEST(test_font_renderer_and_rfnt_binary_lookup);
    RUN_TEST(test_input_middle_three_tier_press);
    RUN_TEST(test_refresh_scheduler_policy_and_coalescing);
    RUN_TEST(test_home_lucide_icons_and_focus_inversion);
    RUN_TEST(test_reader_menu_lucide_icons_spacing_and_close);
    RUN_TEST(test_list_row_right_font_renders_cjk_tag_without_ext_font);
    RUN_TEST(test_app_controller_navigation_and_partial_dirty_rect);
    RUN_TEST(test_config_store_roundtrip_and_corruption_fallback);
    RUN_TEST(test_app_controller_settings_edit_and_reset);
    RUN_TEST(test_right_key_auto_detector);
    RUN_TEST(test_library_open_persists_index_bookmarks_and_last_book);
    RUN_TEST(test_i18n_strings_and_embedded_ui_cjk_font);
    RUN_TEST(test_builtin_full_cjk_font_and_multilevel_fallback);
    return UNITY_END();
}

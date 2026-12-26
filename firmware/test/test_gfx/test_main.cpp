#include <unity.h>

#include <cstring>

#include "canvas.h"
#include "emergency_font.h"
#include "font_renderer.h"
#include "icons.h"
#include "qr_code.h"
#include "stream_rfnt_font.h"
#include "utf8.h"

namespace {

class MemoryReadStream final : public core::IReadStream {
public:
    MemoryReadStream(const uint8_t* data, size_t len) : data_(data), len_(len) {}
    uint32_t size() const override { return static_cast<uint32_t>(len_); }
    size_t readAt(uint32_t offset, uint8_t* dst, size_t len) const override {
        if (!data_ || !dst || offset >= len_) return 0u;
        const size_t avail = len_ - offset;
        const size_t n = len < avail ? len : avail;
        std::memcpy(dst, data_ + offset, n);
        return n;
    }

private:
    const uint8_t* data_;
    size_t len_;
};

class ShortReadMemoryStream final : public core::IReadStream {
public:
    ShortReadMemoryStream(const uint8_t* data, size_t len) : data_(data), len_(len) {}
    uint32_t size() const override { return static_cast<uint32_t>(len_); }
    size_t readAt(uint32_t offset, uint8_t* dst, size_t len) const override {
        if (!data_ || !dst || offset >= len_) return 0u;
        const size_t avail = len_ - offset;
        if (shortOffset_ == offset && shortOnce_) {
            shortOnce_ = false;
            const size_t partial = len > 1u ? len - 1u : 0u;
            const size_t copied = partial < avail ? partial : avail;
            if (copied > 0u) std::memcpy(dst, data_ + offset, copied);
            return copied;
        }
        const size_t copied = len < avail ? len : avail;
        std::memcpy(dst, data_ + offset, copied);
        return copied;
    }
    void shortReadOnceAt(uint32_t offset) const {
        shortOffset_ = offset;
        shortOnce_ = true;
    }

private:
    const uint8_t* data_;
    size_t len_;
    mutable uint32_t shortOffset_ = UINT32_MAX;
    mutable bool shortOnce_ = false;
};

// Build a valid minimal .rfnt v1 binary buffer with two glyphs ('A' and U+9FA0 rare Han).
size_t buildTestRfnt(uint8_t* out, size_t cap) {
    gfx::RfntHeader hdr{};
    std::memcpy(hdr.magic, "RFNT", 4);
    hdr.version = 1;
    hdr.pixelSize = 16;
    hdr.lineHeight = 18;
    hdr.ascent = 14;
    hdr.glyphCount = 2;

    const uint32_t baseOff = sizeof(gfx::RfntHeader) + 2u * sizeof(gfx::RfntGlyphEntry);
    const uint8_t bmpA[16] = {0x18, 0x24, 0x42, 0x7E, 0x42, 0x42, 0x42, 0x00,
                              0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t bmpHan[32] = {
        0xFF, 0xFF, 0x80, 0x01, 0x80, 0x01, 0x80, 0x01,
        0x80, 0x01, 0x80, 0x01, 0x80, 0x01, 0x80, 0x01,
        0x80, 0x01, 0x80, 0x01, 0x80, 0x01, 0x80, 0x01,
        0x80, 0x01, 0x80, 0x01, 0x80, 0x01, 0xFF, 0xFF,
    };

    gfx::RfntGlyphEntry entries[2]{};
    entries[0] = {0x41u, baseOff, 8, 8, 8, 2};
    entries[1] = {0x9FA0u, baseOff + 8u, 16, 16, 16, 0};

    const size_t total = baseOff + 8u + sizeof(bmpHan);
    if (total > cap) return 0u;
    std::memcpy(out, &hdr, sizeof(hdr));
    std::memcpy(out + sizeof(hdr), entries, sizeof(entries));
    std::memcpy(out + baseOff, bmpA, 8u);
    std::memcpy(out + baseOff + 8u, bmpHan, sizeof(bmpHan));
    return total;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_canvas_dual_viewports_and_clipping() {
    // 2.9" viewport (296x128)
    static gfx::StaticFramebuffer<296, 128> fb29;
    gfx::Canvas c29 = fb29.makeCanvas();
    c29.clear(true);
    TEST_ASSERT_EQUAL_UINT16(296u, c29.width());
    TEST_ASSERT_EQUAL_UINT16(128u, c29.height());

    // Clip rect strictly confines drawing
    c29.setClip({10, 10, 20, 20});
    c29.fillRect(0, 0, 50, 50, true);
    TEST_ASSERT_FALSE(c29.getPixel(9, 10));
    TEST_ASSERT_FALSE(c29.getPixel(30, 10));
    TEST_ASSERT_TRUE(c29.getPixel(10, 10));
    TEST_ASSERT_TRUE(c29.getPixel(29, 29));

    // Portrait mode swaps logical width and height cleanly
    c29.setPortrait(true);
    TEST_ASSERT_EQUAL_UINT16(128u, c29.width());
    TEST_ASSERT_EQUAL_UINT16(296u, c29.height());
    c29.clear(true);
    c29.setPixel(5, 290, true);
    TEST_ASSERT_TRUE(c29.getPixel(5, 290));
    TEST_ASSERT_FALSE(c29.getPixel(6, 290));

    // 4.2" viewport (400x300)
    static gfx::StaticFramebuffer<400, 300> fb42;
    gfx::Canvas c42 = fb42.makeCanvas();
    c42.clear(true);
    TEST_ASSERT_EQUAL_UINT16(400u, c42.width());
    TEST_ASSERT_EQUAL_UINT16(300u, c42.height());
    c42.fillHalftone({0, 0, 16, 16}, 8);  // 50% Bayer halftone
    int dark = 0;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            if (c42.getPixel(x, y)) ++dark;
        }
    }
    TEST_ASSERT_EQUAL_INT(128, dark);
}

void test_stream_rfnt_and_font_renderer_fallback() {
    uint8_t rfntBuf[256] = {};
    const size_t rfntLen = buildTestRfnt(rfntBuf, sizeof(rfntBuf));
    TEST_ASSERT_GREATER_THAN_UINT(0u, rfntLen);

    MemoryReadStream stream(rfntBuf, rfntLen);
    gfx::StreamRfntFont extFont;
    TEST_ASSERT_TRUE(extFont.open(&stream));
    TEST_ASSERT_EQUAL_UINT8(16u, extFont.pixelSize());
    TEST_ASSERT_EQUAL_UINT32(2u, extFont.glyphCount());

    gfx::EmergencyFont emergency;
    gfx::FontRenderer renderer(&extFont, &emergency);

    static gfx::StaticFramebuffer<296, 128> fb;
    gfx::Canvas canvas = fb.makeCanvas();
    canvas.clear(true);

    // Draws 'A' (from extFont), '配' (fallback to emergency, scaled 12->16), and U+9FA0 (from extFont)
    const char* sample = "A\xE9\x85\x8D\xE9\xBE\xA0";
    const uint16_t drawnW = renderer.drawText(canvas, 4, 4, sample, true);
    TEST_ASSERT_EQUAL_UINT16(8u + 16u + 16u, drawnW);

    // Second render of U+9FA0 hits LRU cache
    const uint32_t hitsBefore = extFont.cacheHits();
    uint8_t scratch[72] = {};
    gfx::GlyphMetrics gm{};
    TEST_ASSERT_TRUE(extFont.loadGlyph(0x9FA0u, gm, scratch, sizeof(scratch)));
    TEST_ASSERT_GREATER_THAN_UINT32(hitsBefore, extFont.cacheHits());
}

void test_stream_rfnt_punct_probe_near_table_tail() {
    // Sorted table whose punctuation entries sit just past the last gallop probe.
    // Regression guard for the monotonic lower-bound probe used during open().
    constexpr uint32_t kGlyphCount = 24u;
    constexpr uint32_t kBaseOff = sizeof(gfx::RfntHeader) + kGlyphCount * sizeof(gfx::RfntGlyphEntry);
    static uint8_t buf[kBaseOff]{};
    std::memset(buf, 0, sizeof(buf));

    gfx::RfntHeader hdr{};
    std::memcpy(hdr.magic, "RFNT", 4);
    hdr.version = 1;
    hdr.pixelSize = 16;
    hdr.lineHeight = 18;
    hdr.ascent = 14;
    hdr.glyphCount = kGlyphCount;
    std::memcpy(buf, &hdr, sizeof(hdr));

    gfx::RfntGlyphEntry entries[kGlyphCount]{};
    for (uint32_t i = 0; i < 16; ++i) {
        entries[i] = {0x20u + i, kBaseOff, 0, 0, 5, 0};
    }
    entries[16] = {0x30u, kBaseOff, 0, 0, 6, 0};
    entries[17] = {0x31u, kBaseOff, 0, 0, 7, 0};
    entries[18] = {0x7Fu, kBaseOff, 0, 0, 8, 0};
    entries[19] = {0x80u, kBaseOff, 0, 0, 8, 0};
    entries[20] = {0x81u, kBaseOff, 0, 0, 8, 0};
    entries[21] = {0x82u, kBaseOff, 0, 0, 8, 0};
    entries[22] = {0x2014u, kBaseOff, 0, 0, 9, 0};
    entries[23] = {0x2018u, kBaseOff, 0, 0, 10, 0};
    std::memcpy(buf + sizeof(hdr), entries, sizeof(entries));

    MemoryReadStream stream(buf, sizeof(buf));
    gfx::StreamRfntFont font;
    TEST_ASSERT_TRUE(font.open(&stream));

    uint8_t adv = 0;
    TEST_ASSERT_TRUE(font.measureAdvance(0x30u, adv));
    TEST_ASSERT_EQUAL_UINT8(6u, adv);
    TEST_ASSERT_TRUE(font.measureAdvance(0x2014u, adv));
    TEST_ASSERT_EQUAL_UINT8(9u, adv);
    TEST_ASSERT_TRUE(font.measureAdvance(0x2018u, adv));
    TEST_ASSERT_EQUAL_UINT8(10u, adv);
    TEST_ASSERT_FALSE(font.measureAdvance(0xFF1Fu, adv));
}

void test_stream_rfnt_short_glyph_read_does_not_corrupt_cached_glyph() {
    constexpr uint32_t kGlyphCount = 37u;
    constexpr uint32_t kBitmapOffset = sizeof(gfx::RfntHeader) +
                                       kGlyphCount * sizeof(gfx::RfntGlyphEntry);
    static uint8_t buf[kBitmapOffset + kGlyphCount * 2u]{};
    std::memset(buf, 0, sizeof(buf));

    gfx::RfntHeader header{};
    std::memcpy(header.magic, "RFNT", 4);
    header.version = 1u;
    header.pixelSize = 16u;
    header.lineHeight = 18u;
    header.ascent = 14u;
    header.glyphCount = kGlyphCount;
    std::memcpy(buf, &header, sizeof(header));

    gfx::RfntGlyphEntry entries[kGlyphCount]{};
    for (uint32_t i = 0u; i < kGlyphCount; ++i) {
        entries[i] = {0x100u + i, kBitmapOffset + i * 2u, 8u, 2u, 8u, 0};
        buf[kBitmapOffset + i * 2u] = static_cast<uint8_t>(0x20u + i);
        buf[kBitmapOffset + i * 2u + 1u] = static_cast<uint8_t>(0x80u + i);
    }
    std::memcpy(buf + sizeof(header), entries, sizeof(entries));

    ShortReadMemoryStream stream(buf, sizeof(buf));
    gfx::StreamRfntFont font;
    TEST_ASSERT_TRUE(font.open(&stream));
    uint8_t scratch[72]{};
    gfx::GlyphMetrics glyph{};
    for (uint32_t i = 0u; i < gfx::StreamRfntFont::kCacheSlots; ++i) {
        TEST_ASSERT_TRUE(font.loadGlyph(0x100u + i, glyph, scratch, sizeof(scratch)));
    }

    stream.shortReadOnceAt(entries[kGlyphCount - 1u].bitmapOffset);
    TEST_ASSERT_FALSE(font.loadGlyph(0x100u + kGlyphCount - 1u, glyph,
                                     scratch, sizeof(scratch)));
    TEST_ASSERT_TRUE(font.loadGlyph(0x100u, glyph, scratch, sizeof(scratch)));
    TEST_ASSERT_EQUAL_UINT8(0x20u, glyph.bitmap[0]);
    TEST_ASSERT_EQUAL_UINT8(0x80u, glyph.bitmap[1]);
}

void test_lucide_icons_and_qr_and_utf8() {
    static gfx::StaticFramebuffer<296, 128> fb;
    gfx::Canvas canvas = fb.makeCanvas();
    canvas.clear(true);
    canvas.drawBitmap1BppProgmem(8, 8, gfx::icons::kBookOpen24, 24, 24, true);
    int ink = 0;
    for (int y = 8; y < 32; ++y) {
        for (int x = 8; x < 32; ++x) {
            if (canvas.getPixel(x, y)) ++ink;
        }
    }
    TEST_ASSERT_GREATER_THAN_INT(20, ink);

    // QR Code Wi-Fi formatting & encoding
    char payload[96] = {};
    TEST_ASSERT_TRUE(gfx::QrCode::formatWifiPayload("InkSlip", "12345678", payload, sizeof(payload)));
    TEST_ASSERT_EQUAL_STRING("WIFI:T:WPA;S:InkSlip;P:12345678;;", payload);
    gfx::QrCode qr;
    TEST_ASSERT_TRUE(qr.encode(payload));
    TEST_ASSERT_TRUE(qr.valid());
    TEST_ASSERT_TRUE(qr.module(0, 0));  // Top-left finder corner is always dark

    // UTF-8 valid & truncated detection
    const char utf8Str[] = "\xE5\xA2\xA8";  // '墨' U+58A8
    const auto full = gfx::decodeUtf8(utf8Str, 3);
    TEST_ASSERT_TRUE(full.valid);
    TEST_ASSERT_EQUAL_UINT32(0x58A8u, full.codepoint);
    const auto trunc = gfx::decodeUtf8(utf8Str, 2);
    TEST_ASSERT_FALSE(trunc.valid);
    TEST_ASSERT_TRUE(trunc.truncated);
}

void test_draw_text_ellipsis_keep_ext() {
    static gfx::StaticFramebuffer<296, 32> fbActual;
    static gfx::StaticFramebuffer<296, 32> fbExpected;
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    font.setTargetPixelSize(12);

    auto assertMatches = [&](const char* input, uint16_t maxW, const char* expected) {
        gfx::Canvas cAct = fbActual.makeCanvas();
        gfx::Canvas cExp = fbExpected.makeCanvas();
        cAct.clear(true);
        cExp.clear(true);
        const uint16_t wAct = font.drawTextEllipsisKeepExt(cAct, 0, 4, maxW, input, true);
        const uint16_t wExp = font.drawText(cExp, 0, 4, expected, true);
        TEST_ASSERT_EQUAL_UINT16(wExp, wAct);
        TEST_ASSERT_LESS_OR_EQUAL_UINT16(maxW, wAct);
        TEST_ASSERT_EQUAL_UINT8_ARRAY(cExp.data(), cAct.data(), cAct.bufferBytes());
    };

    // 1. Short filename fits completely without ellipsis.
    assertMatches("book.txt", 120, "book.txt");

    // 2. Long filename preserves extension without producing "....".
    const uint16_t targetW = font.measureText("very_long...txt");
    assertMatches("very_long_book_name_2026.txt", targetW, "very_long...txt");

    // 3. Long .rfnt font filename preserves 4-char extension.
    const uint16_t rfntW = font.measureText("fusion_pix...rfnt");
    assertMatches("fusion_pixel_12px_proportional.rfnt", rfntW, "fusion_pix...rfnt");

    // 4. Trailing dots or spaces before ellipsis are trimmed to avoid "....ext" or " ...ext".
    const uint16_t dotTrimW = font.measureText("book.. ...txt");
    assertMatches("book..   extra.txt", dotTrimW, "book...txt");

    // 5. Fallback to standard drawTextEllipsis for dotfile, no extension, overly long ext, or tiny width.
    auto assertFallsBack = [&](const char* input, uint16_t maxW) {
        gfx::Canvas cAct = fbActual.makeCanvas();
        gfx::Canvas cExp = fbExpected.makeCanvas();
        cAct.clear(true);
        cExp.clear(true);
        const uint16_t wAct = font.drawTextEllipsisKeepExt(cAct, 0, 4, maxW, input, true);
        const uint16_t wExp = font.drawTextEllipsis(cExp, 0, 4, maxW, input, true);
        TEST_ASSERT_EQUAL_UINT16(wExp, wAct);
        TEST_ASSERT_EQUAL_UINT8_ARRAY(cExp.data(), cAct.data(), cAct.bufferBytes());
    };

    assertFallsBack(".hidden_configuration_file_name", 80);
    assertFallsBack("filename_without_any_extension", 80);
    assertFallsBack("file.superlongextensionname", 80);
    assertFallsBack("long_file.txt", static_cast<uint16_t>(font.measureText("...txt") + 1u));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_canvas_dual_viewports_and_clipping);
    RUN_TEST(test_stream_rfnt_and_font_renderer_fallback);
    RUN_TEST(test_stream_rfnt_punct_probe_near_table_tail);
    RUN_TEST(test_stream_rfnt_short_glyph_read_does_not_corrupt_cached_glyph);
    RUN_TEST(test_lucide_icons_and_qr_and_utf8);
    RUN_TEST(test_draw_text_ellipsis_keep_ext);
    return UNITY_END();
}

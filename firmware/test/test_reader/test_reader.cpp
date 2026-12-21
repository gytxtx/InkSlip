#include <cstring>
#include <string>
#include <vector>
#include <unity.h>

#include "bookmark_store.h"
#include "builtin_fusion_font.h"
#include "chapter_scanner.h"
#include "font_format.h"
#include "font_renderer.h"
#include "page_index.h"
#include "reader_engine.h"
#include "stream_if.h"
#include "stream_rfnt_font.h"
#include "text_paginator.h"
#include "utf8.h"

namespace {

class MemoryIndexStore : public hal::IIndexStore {
public:
    uint32_t size() const override { return static_cast<uint32_t>(buf_.size()); }
    size_t readAt(uint32_t offset, uint8_t* dst, size_t len) const override {
        if (!dst || offset >= buf_.size() || len == 0) return 0;
        const size_t avail = buf_.size() - offset;
        const size_t n = (len < avail) ? len : avail;
        std::memcpy(dst, buf_.data() + offset, n);
        return n;
    }
    bool writeAt(uint32_t offset, const uint8_t* src, size_t len) override {
        if (!src && len > 0) return false;
        const size_t end = static_cast<size_t>(offset) + len;
        if (end > buf_.size()) buf_.resize(end, 0);
        if (len > 0) std::memcpy(buf_.data() + offset, src, len);
        return true;
    }
    bool truncate(uint32_t newSize) override {
        buf_.resize(newSize);
        return true;
    }

private:
    std::vector<uint8_t> buf_;
};

std::string collectVisibleBytes(const hal::IReadStream& stream, const reader::PageLayout& page) {
    std::string out;
    for (uint8_t i = 0; i < page.lineCount; ++i) {
        const auto& ln = page.lines[i];
        std::string tmp(ln.byteLen, '\0');
        if (ln.byteLen > 0) {
            stream.readAt(ln.startOffset, reinterpret_cast<uint8_t*>(&tmp[0]), ln.byteLen);
            out += tmp;
        }
    }
    return out;
}

}  // namespace

void test_paginator_bom_crlf_empty_lines_and_no_trailing_newline() {
    gfx::BuiltinFusionFont source;
    gfx::FontRenderer font(&source);
    reader::TextPaginator paginator(font, {.maxWidthPx = 200, .maxLines = 6});

    // UTF-8 BOM + CRLF + empty line + final line with no newline
    const char text[] = "\xEF\xBB\xBFLine1\r\n\r\nLine3";
    hal::MemoryReadStream stream(text, sizeof(text) - 1);

    const auto page = paginator.layoutPage(stream, 0);
    TEST_ASSERT_EQUAL_UINT32(3u, page.startOffset);  // BOM skipped
    TEST_ASSERT_TRUE(page.reachedEof);
    TEST_ASSERT_EQUAL_UINT8(3, page.lineCount);
    TEST_ASSERT_EQUAL_UINT16(5, page.lines[0].byteLen);  // "Line1"
    TEST_ASSERT_EQUAL_UINT16(0, page.lines[1].byteLen);  // empty line preserved
    TEST_ASSERT_EQUAL_UINT16(5, page.lines[2].byteLen);  // "Line3"
    TEST_ASSERT_EQUAL_UINT32(stream.size(), page.nextOffset);
}

void test_paginator_chinese_kinsoku_prevents_line_start_punctuation() {
    gfx::BuiltinFusionFont source;
    gfx::FontRenderer font(&source);
    font.setTargetPixelSize(16);
    // Max width 64px = exactly 4 CJK chars (16*4)
    reader::TextPaginator paginator(font, {.maxWidthPx = 64, .maxLines = 4, .fontPixelSize = 16, .kinsokuEnabled = true});

    // "一二三四。五" -> 5th char is '。' (forbidden at line start).
    // Kinsoku should pull '四' onto line 2 so line 2 starts with "四。五" instead of "。五".
    const char text[] = "\xE4\xB8\x80\xE4\xBA\x8C\xE4\xB8\x89\xE5\x9B\x9B\xE3\x80\x82\xE4\xBA\x94";
    hal::MemoryReadStream stream(text, sizeof(text) - 1);

    const auto page = paginator.layoutPage(stream, 0);
    TEST_ASSERT_EQUAL_UINT8(2, page.lineCount);
    TEST_ASSERT_EQUAL_UINT16(9, page.lines[0].byteLen);   // 3 CJK chars ("一二三")
    TEST_ASSERT_EQUAL_UINT16(9, page.lines[1].byteLen);   // 3 CJK chars ("四。五")
    TEST_ASSERT_EQUAL_STRING(text, collectVisibleBytes(stream, page).c_str());
}

void test_paginator_malformed_utf8_and_long_stream_no_loss_no_dup() {
    gfx::BuiltinFusionFont source;
    gfx::FontRenderer font(&source);
    reader::TextPaginator paginator(font, {.maxWidthPx = 140, .maxLines = 4});

    // Build > 1.2 KB stream crossing multiple 512B windows, including invalid UTF-8 bytes
    std::string book;
    for (int i = 0; i < 40; ++i) {
        book += "Paragraph " + std::to_string(i) + " mixed \xE4\xB8\xAD\xE6\x96\x87 words ";
        if (i == 10) {
            book.push_back(static_cast<char>(0xFF));  // Malformed byte
            book.push_back(static_cast<char>(0xFE));
        }
        book += "end.";
    }

    hal::MemoryReadStream stream(book.data(), book.size());
    std::string reconstructed;
    uint32_t offset = 0;
    uint32_t pages = 0;
    while (offset < stream.size()) {
        const auto p = paginator.layoutPage(stream, offset);
        TEST_ASSERT_TRUE(p.nextOffset > offset);
        reconstructed += collectVisibleBytes(stream, p);
        offset = p.nextOffset;
        ++pages;
        TEST_ASSERT_TRUE(pages < 200);  // Guard against infinite loop
    }
    TEST_ASSERT_EQUAL_UINT32(book.size(), reconstructed.size());
    TEST_ASSERT_EQUAL_STRING(book.c_str(), reconstructed.c_str());
}

void test_page_index_resumable_and_reader_forward_backward_consistency() {
    gfx::BuiltinFusionFont source;
    gfx::FontRenderer font(&source);

    std::string book;
    for (int i = 0; i < 30; ++i) {
        book += "Line number " + std::to_string(i) + " for pagination and index testing.\n";
    }
    hal::MemoryReadStream stream(book.data(), book.size());
    MemoryIndexStore store;

    reader::ReaderEngine engine(font, {.maxWidthPx = 200, .maxLines = 4});
    TEST_ASSERT_TRUE(engine.open(&stream, &store, 0));
    TEST_ASSERT_EQUAL_UINT32(1u, engine.currentPageNumber());

    // Cooperative incremental background indexing
    uint16_t steps = 0;
    while (!engine.isIndexComplete()) {
        engine.backgroundIndexStep(2);
        ++steps;
        TEST_ASSERT_TRUE(steps < 50);
    }
    const uint32_t totalPages = engine.totalPagesKnown();
    TEST_ASSERT_TRUE(totalPages >= 5);

    // Jump forward +3, record offset, then jump back -3 -> must return to exact offset 0
    TEST_ASSERT_TRUE(engine.turnPages(3));
    TEST_ASSERT_EQUAL_UINT32(4u, engine.currentPageNumber());
    const uint32_t page4Offset = engine.currentByteOffset();
    TEST_ASSERT_TRUE(page4Offset > 0);

    TEST_ASSERT_TRUE(engine.turnPages(-3));
    TEST_ASSERT_EQUAL_UINT32(1u, engine.currentPageNumber());
    TEST_ASSERT_EQUAL_UINT32(0u, engine.currentByteOffset());

    // Re-open with same store -> resumes persisted index immediately without rebuilding
    reader::PageIndex resumed;
    TEST_ASSERT_TRUE(resumed.open(stream.size(), engine.currentLayout().lineCount ? reader::LayoutConfig{.maxWidthPx = 200, .maxLines = 4}.hash() : 0, &store));
    TEST_ASSERT_TRUE(resumed.isComplete());
    TEST_ASSERT_EQUAL_UINT32(totalPages, resumed.indexedPages());

    // Changing layout preserves reading byte offset via re-location
    TEST_ASSERT_TRUE(engine.turnPages(3));
    TEST_ASSERT_EQUAL_UINT32(page4Offset, engine.currentByteOffset());
    engine.updateLayout({.maxWidthPx = 120, .maxLines = 3}, &store);
    TEST_ASSERT_TRUE(engine.currentByteOffset() <= page4Offset);
    TEST_ASSERT_TRUE(engine.currentLayout().nextOffset > page4Offset);
}

void test_stream_rfnt_font_lru_cache_hits_and_misses() {
    // Build a 2-glyph .rfnt v1 stream ('A'=0x41, '中'=0x4E2D)
    std::vector<uint8_t> buf(sizeof(gfx::RfntHeader) + 2 * sizeof(gfx::RfntGlyphEntry) + 4, 0);
    gfx::RfntHeader hdr{};
    std::memcpy(hdr.magic, "RFNT", 4);
    hdr.version = 1;
    hdr.pixelSize = 16;
    hdr.lineHeight = 18;
    hdr.ascent = 14;
    hdr.glyphCount = 2;
    std::memcpy(buf.data(), &hdr, sizeof(hdr));

    const uint32_t bmpBase = static_cast<uint32_t>(sizeof(gfx::RfntHeader) + 2 * sizeof(gfx::RfntGlyphEntry));
    gfx::RfntGlyphEntry e0{0x0041u, bmpBase, 8, 2, 8, 0};
    gfx::RfntGlyphEntry e1{0x4E2Du, bmpBase + 2, 8, 2, 16, 0};
    std::memcpy(buf.data() + sizeof(hdr), &e0, sizeof(e0));
    std::memcpy(buf.data() + sizeof(hdr) + sizeof(e0), &e1, sizeof(e1));
    buf[bmpBase] = 0xAA;
    buf[bmpBase + 1] = 0x55;
    buf[bmpBase + 2] = 0xFF;
    buf[bmpBase + 3] = 0x81;

    hal::MemoryReadStream stream(reinterpret_cast<const char*>(buf.data()), buf.size());
    gfx::StreamRfntFont font;
    TEST_ASSERT_TRUE(font.open(&stream));
    TEST_ASSERT_EQUAL_UINT32(2u, font.glyphCount());

    // Fast advance measurement for ASCII & CJK must NOT touch LRU cache or trigger misses.
    uint8_t adv = 0;
    TEST_ASSERT_TRUE(font.measureAdvance(0x0041u, adv));
    TEST_ASSERT_EQUAL_UINT8(8u, adv);
    TEST_ASSERT_TRUE(font.measureAdvance(0x4E2Du, adv));
    TEST_ASSERT_EQUAL_UINT8(16u, adv);
    TEST_ASSERT_EQUAL_UINT32(0u, font.cacheMisses());
    TEST_ASSERT_EQUAL_UINT32(0u, font.cacheHits());

    gfx::GlyphMetrics gm{};
    uint8_t scratch[64];
    TEST_ASSERT_TRUE(font.loadGlyph(0x4E2Du, gm, scratch, sizeof(scratch)));
    TEST_ASSERT_EQUAL_UINT32(1u, font.cacheMisses());
    TEST_ASSERT_EQUAL_UINT32(0u, font.cacheHits());
    TEST_ASSERT_EQUAL_UINT8(0xFFu, gm.bitmap[0]);

    // Second lookup must hit LRU cache
    TEST_ASSERT_TRUE(font.loadGlyph(0x4E2Du, gm, scratch, sizeof(scratch)));
    TEST_ASSERT_EQUAL_UINT32(1u, font.cacheMisses());
    TEST_ASSERT_EQUAL_UINT32(1u, font.cacheHits());
}

void test_stream_rfnt_font_caches_24px_large_glyphs() {
    gfx::RfntHeader hdr{};
    std::memcpy(hdr.magic, "RFNT", 4);
    hdr.version = 1;
    hdr.pixelSize = 24;
    hdr.lineHeight = 28;
    hdr.glyphCount = 1;

    const uint32_t bmpBase = sizeof(gfx::RfntHeader) + sizeof(gfx::RfntGlyphEntry);
    gfx::RfntGlyphEntry e0{};
    e0.codepoint = 0x4E2Du;  // '中' at 24x24 = 3 bytes/row * 24 = 72 bytes
    e0.bitmapOffset = bmpBase;
    e0.width = 24;
    e0.height = 24;
    e0.advanceX = 24;
    e0.offsetY = 0;

    std::vector<uint8_t> buf(bmpBase + 72, 0);
    std::memcpy(buf.data(), &hdr, sizeof(hdr));
    std::memcpy(buf.data() + sizeof(hdr), &e0, sizeof(e0));
    for (size_t i = 0; i < 72; ++i) {
        buf[bmpBase + i] = static_cast<uint8_t>(0xA0u + (i & 0x0Fu));
    }

    hal::MemoryReadStream stream(reinterpret_cast<const char*>(buf.data()), buf.size());
    gfx::StreamRfntFont font;
    TEST_ASSERT_TRUE(font.open(&stream));

    gfx::GlyphMetrics gm{};
    uint8_t scratch[128]{};
    // First load: cache miss, stored into 72B LRU slot
    TEST_ASSERT_TRUE(font.loadGlyph(0x4E2Du, gm, scratch, sizeof(scratch)));
    TEST_ASSERT_EQUAL_UINT32(1u, font.cacheMisses());
    TEST_ASSERT_EQUAL_UINT32(0u, font.cacheHits());
    TEST_ASSERT_EQUAL_UINT8(0xA0u, gm.bitmap[0]);
    TEST_ASSERT_EQUAL_UINT8(0xA7u, gm.bitmap[71]);

    // Second load: must hit LRU cache (not bypass to disk/scratch)
    TEST_ASSERT_TRUE(font.loadGlyph(0x4E2Du, gm, scratch, sizeof(scratch)));
    TEST_ASSERT_EQUAL_UINT32(1u, font.cacheMisses());
    TEST_ASSERT_EQUAL_UINT32(1u, font.cacheHits());
}

void test_chapter_scanner_chinese_and_english_headings() {
    const char text[] =
        "\xE5\xBA\x8F\xE7\xAB\xA0 \xE5\xBC\x80\xE7\xAF\x87\n"
        "Body text line.\n"
        "\xE7\xAC\xAC\xE4\xB8\x80\xE7\xAB\xA0 \xE8\xB5\xB7\xE7\x82\xB9\n"
        "More body text.\n"
        "Chapter 2 The Journey\n"
        "Final body line.";
    hal::MemoryReadStream stream(text, sizeof(text) - 1);
    reader::ChapterScanner scanner;
    scanner.scanAll(stream);

    TEST_ASSERT_TRUE(scanner.isComplete());
    TEST_ASSERT_EQUAL_UINT16(3, scanner.count());
    TEST_ASSERT_EQUAL_UINT32(0u, scanner.entry(0).byteOffset);
    TEST_ASSERT_TRUE(scanner.entry(1).byteOffset > scanner.entry(0).byteOffset);
    TEST_ASSERT_TRUE(scanner.entry(2).byteOffset > scanner.entry(1).byteOffset);
    TEST_ASSERT_EQUAL_STRING("Chapter 2 The Journey", scanner.entry(2).title);
}

void test_chapter_scanner_chunk_boundary_utf8_trim_and_scene_headings() {
    const std::string text =
        "\xE6\xA5\x94\xE5\xAD\x90\n"  // 楔子
        "\xE3\x80\x80\xE3\x80\x80\xE4\xB8\x8A\xE9\x83\xA8\n"  // 　　上部
        "\xE3\x80\x80\xE3\x80\x80\xE3\x80\x90\xE9\x93\xB6\xE6\xB2\xB3\xE7\xBA\xAA\xE5\x85\x83"
        "409\xE5\xB9\xB4 \xE6\x88\x91\xE4\xBB\xAC\xE7\x9A\x84\xE6\x98\x9F\xE6\x98\x9F\xE3\x80\x91\n"
        "\xE3\x80\x80\xE3\x80\x80\xE3\x80\x90\xE6\x88\x91\xE6\x98\xAF\xE5\xBD\xB1\xE5\xAD\x90\xE3\x80\x91\n"  // 【我是影子】 dialogue -> must NOT match
        "\xE3\x80\x80\xE3\x80\x80\xE3\x80\x90\xE7\xAC\xAC" "1325436564"
        "\xE5\x8F\xB7\xE6\x97\xB6\xE9\x97\xB4\xE9\xA2\x97\xE7\xB2\x92 \xE6\x9F\x90\xE7\x89\x87\xE6\x98\x9F\xE6\x98\x9F\xE4\xBA\x91\xE3\x80\x91\n"  // >39 bytes UTF-8 truncation test
        "\xE3\x80\x80\xE3\x80\x80\xE5\xB0\xBE\xE5\xA3\xB0\xE4\xB9\x8B\xE5\x90\x8E\n"  // 　　尾声之后
        "\xE8\xA1\xA5\xE8\xAE\xB0\n";  // 补记

    hal::MemoryReadStream stream(text.data(), text.size());
    reader::ChapterScanner scanner;
    scanner.reset();
    // Scan with tiny 17-byte chunks to aggressively split lines across boundaries
    while (!scanner.scanStep(stream, 17)) {
    }

    TEST_ASSERT_TRUE(scanner.isComplete());
    TEST_ASSERT_EQUAL_UINT16(6, scanner.count());
    TEST_ASSERT_EQUAL_STRING("\xE6\xA5\x94\xE5\xAD\x90", scanner.entry(0).title);
    // Full-width spaces must be trimmed from title; 42B title fits in full in 48B buffer
    TEST_ASSERT_EQUAL_STRING("\xE4\xB8\x8A\xE9\x83\xA8", scanner.entry(1).title);
    TEST_ASSERT_EQUAL_STRING(
        "\xE3\x80\x90\xE9\x93\xB6\xE6\xB2\xB3\xE7\xBA\xAA\xE5\x85\x83"
        "409\xE5\xB9\xB4 \xE6\x88\x91\xE4\xBB\xAC\xE7\x9A\x84\xE6\x98\x9F\xE6\x98\x9F\xE3\x80\x91",
        scanner.entry(2).title);
    // Verify truncated long UTF-8 title ends with "..." on a valid UTF-8 codepoint boundary
    const char* truncTitle = scanner.entry(3).title;
    const size_t tlen = std::strlen(truncTitle);
    TEST_ASSERT_TRUE(tlen > 3 && tlen < sizeof(scanner.entry(3).title));
    TEST_ASSERT_EQUAL_STRING("...", truncTitle + tlen - 3);
    size_t pos = 0;
    while (pos < tlen) {
        const auto dec = gfx::decodeUtf8(truncTitle + pos, tlen - pos);
        TEST_ASSERT_TRUE(dec.valid);
        pos += dec.bytesConsumed;
    }
    TEST_ASSERT_EQUAL_STRING("\xE5\xB0\xBE\xE5\xA3\xB0\xE4\xB9\x8B\xE5\x90\x8E", scanner.entry(4).title);
    TEST_ASSERT_EQUAL_STRING("\xE8\xA1\xA5\xE8\xAE\xB0", scanner.entry(5).title);
}

void test_bookmark_store_sorted_toggle_and_persistence() {
    MemoryIndexStore store;
    reader::BookmarkStore bm;
    TEST_ASSERT_TRUE(bm.toggle(300));
    TEST_ASSERT_TRUE(bm.toggle(100));
    TEST_ASSERT_TRUE(bm.toggle(200));
    TEST_ASSERT_EQUAL_UINT8(3, bm.count());
    TEST_ASSERT_EQUAL_UINT32(100u, bm.offsetAt(0));
    TEST_ASSERT_EQUAL_UINT32(200u, bm.offsetAt(1));
    TEST_ASSERT_EQUAL_UINT32(300u, bm.offsetAt(2));

    // Toggle existing removes it
    TEST_ASSERT_FALSE(bm.toggle(200));
    TEST_ASSERT_EQUAL_UINT8(2, bm.count());
    TEST_ASSERT_FALSE(bm.contains(200));

    TEST_ASSERT_TRUE(bm.save(store, 4096));
    reader::BookmarkStore loaded;
    TEST_ASSERT_TRUE(loaded.load(store, 4096));
    TEST_ASSERT_EQUAL_UINT8(2, loaded.count());
    TEST_ASSERT_EQUAL_UINT32(100u, loaded.offsetAt(0));
    TEST_ASSERT_EQUAL_UINT32(300u, loaded.offsetAt(1));

    // Mismatched fileSize must reject stale bookmarks
    TEST_ASSERT_FALSE(loaded.load(store, 9999));
}

void test_page_index_transient_read_error_does_not_mark_complete() {
    class FlakyReadStream : public hal::IReadStream {
    public:
        FlakyReadStream(const char* data, size_t len) : inner_(data, len) {}
        uint32_t size() const override { return inner_.size(); }
        size_t readAt(uint32_t offset, uint8_t* dst, size_t len) const override {
            if (failReads) return 0;
            return inner_.readAt(offset, dst, len);
        }
        bool failReads = false;

    private:
        hal::MemoryReadStream inner_;
    };

    gfx::BuiltinFusionFont source;
    gfx::FontRenderer font(&source);
    std::string book;
    for (int i = 0; i < 20; ++i) {
        book += "Line " + std::to_string(i) + " verifying transient SD read failure recovery.\n";
    }
    FlakyReadStream stream(book.data(), book.size());
    MemoryIndexStore store;
    reader::TextPaginator paginator(font, {.maxWidthPx = 200, .maxLines = 4});
    reader::PageIndex index;
    index.open(stream.size(), paginator.config().hash(), &store);

    // Index 1 page normally
    TEST_ASSERT_EQUAL_UINT16(1u, index.stepIndex(stream, paginator, 1));
    TEST_ASSERT_FALSE(index.isComplete());

    reader::ReaderEngine engine(font, paginator.config());
    TEST_ASSERT_TRUE(engine.open(&stream));
    TEST_ASSERT_EQUAL_UINT32(1u, engine.totalPagesKnown());
    TEST_ASSERT_TRUE(engine.turnPages(2));
    const auto saved = engine.currentByteOffset();

    // Simulate transient SD read error: must NOT mark index complete
    stream.failReads = true;
    TEST_ASSERT_EQUAL_UINT16(0u, index.stepIndex(stream, paginator, 4));
    TEST_ASSERT_FALSE(index.isComplete());

    // A layout change while SD is unavailable must preserve the open session.
    engine.updateLayout({.maxWidthPx = 180, .maxLines = 3});
    TEST_ASSERT_TRUE(engine.isOpen());
    TEST_ASSERT_EQUAL_UINT32(saved, engine.currentByteOffset());

    // Once SD recovers, indexing completes normally
    stream.failReads = false;
    TEST_ASSERT_TRUE(engine.turnPages(1));
    TEST_ASSERT_TRUE(engine.currentByteOffset() > saved);
    while (!index.isComplete()) {
        TEST_ASSERT_TRUE(index.stepIndex(stream, paginator, 8) > 0);
    }
    TEST_ASSERT_TRUE(index.indexedPages() >= 3u);
}

class FailingStore : public MemoryIndexStore {
public:
    bool reject = true;
    bool writeAt(uint32_t off, const uint8_t* bytes, size_t len) override {
        if (off && reject) return false;
        return MemoryIndexStore::writeAt(off, bytes, len);
    }
};

void test_index_write_failure_keeps_first_unwritten_page() {
    gfx::BuiltinFusionFont source;
    gfx::FontRenderer font(&source);
    reader::TextPaginator paginator(font, {.maxLines = 1});
    hal::MemoryReadStream text("a\nb\nc\nd");
    reader::PageIndex index;
    FailingStore store;
    index.open(text.size(), 1, &store);
    TEST_ASSERT_EQUAL(0, index.stepIndex(text, paginator, 8));
    TEST_ASSERT_FALSE(index.isComplete());
    store.reject = false;
    TEST_ASSERT_EQUAL(4, index.stepIndex(text, paginator, 8));
    uint32_t pos;
    TEST_ASSERT_TRUE(index.getPageOffset(0, pos));
    TEST_ASSERT_EQUAL(0, pos);
}

void test_no_flash_reader_rewinds_and_moves_beyond_window() {
    gfx::BuiltinFusionFont source;
    gfx::FontRenderer font(&source);
    reader::ReaderEngine engine(font, {.maxLines = 1});
    std::string text(200, '\n');
    hal::MemoryReadStream stream(text.c_str());
    TEST_ASSERT_TRUE(engine.open(&stream));
    TEST_ASSERT_TRUE(engine.turnPages(135));
    TEST_ASSERT_EQUAL(135, engine.currentByteOffset());
    TEST_ASSERT_TRUE(engine.turnPages(-120));
    TEST_ASSERT_EQUAL(15, engine.currentByteOffset());
    TEST_ASSERT_TRUE(engine.jumpToByteOffset(198));
    TEST_ASSERT_EQUAL(198, engine.currentByteOffset());
    TEST_ASSERT_TRUE(engine.jumpToByteOffset(0));
    TEST_ASSERT_EQUAL(0, engine.currentByteOffset());
}

void test_bookmark_record_rejects_damaged_offsets() {
    MemoryIndexStore store;
    reader::BookmarkStore marks;
    marks.toggle(25);
    TEST_ASSERT_TRUE(marks.save(store, 1000));
    const uint8_t changed = 26;
    store.writeAt(12, &changed, 1);
    TEST_ASSERT_FALSE(marks.load(store, 1000));
    TEST_ASSERT_EQUAL(0, marks.count());
}

void test_reader_remains_usable_when_index_storage_is_full() {
    gfx::BuiltinFusionFont source;
    gfx::FontRenderer font(&source);
    reader::ReaderEngine engine(font, {.maxLines=1});
    std::string book(180, '\n');
    hal::MemoryReadStream stream(book.c_str());
    FailingStore full;
    TEST_ASSERT_TRUE(engine.open(&stream, &full, 128));
    TEST_ASSERT_EQUAL(128, engine.currentByteOffset());
    TEST_ASSERT_TRUE(engine.turnPages(1));
    TEST_ASSERT_EQUAL(129, engine.currentByteOffset());
}

void test_paginator_tab_indent_and_zero_width_chars() {
    gfx::BuiltinFusionFont source;
    gfx::FontRenderer font(&source);
    font.setTargetPixelSize(16);
    // A 32px tab and two 8px letters fit exactly. The following space and C wrap.
    reader::TextPaginator paginator(font, {.maxWidthPx = 48, .maxLines = 4, .fontPixelSize = 16});

    const char text[] = "\tA\xE2\x80\x8B\xEF\xBB\xBF" "B C";
    hal::MemoryReadStream stream(text, sizeof(text) - 1);

    const auto page = paginator.layoutPage(stream, 0);
    TEST_ASSERT_TRUE(page.reachedEof);
    TEST_ASSERT_EQUAL_UINT8(2, page.lineCount);
    TEST_ASSERT_EQUAL_UINT16(48, page.lines[0].pixelWidth);
    TEST_ASSERT_EQUAL_UINT16(16, page.lines[1].pixelWidth);
    TEST_ASSERT_EQUAL_STRING(text, collectVisibleBytes(stream, page).c_str());
}

void test_stream_rfnt_font_proportional_quotes_and_ascii_only_cjk() {
    // 1) 16px .rfnt with proportional 8px quotes ('“'=0x201C, '”'=0x201D), 'A', and '中',
    //    but WITHOUT '。' (0x3002).
    constexpr uint32_t kCount = 4;
    const uint32_t bmpBase = sizeof(gfx::RfntHeader) + kCount * sizeof(gfx::RfntGlyphEntry);
    std::vector<uint8_t> buf(bmpBase + 8, 0);

    gfx::RfntHeader hdr{};
    std::memcpy(hdr.magic, "RFNT", 4);
    hdr.version = 1;
    hdr.pixelSize = 16;
    hdr.lineHeight = 18;
    hdr.ascent = 14;
    hdr.glyphCount = kCount;
    std::memcpy(buf.data(), &hdr, sizeof(hdr));

    const gfx::RfntGlyphEntry entries[kCount] = {
        {0x0041u, bmpBase + 0, 8, 2, 8, 0},   // 'A'
        {0x201Cu, bmpBase + 2, 6, 2, 8, 0},   // '“' proportional 8px
        {0x201Du, bmpBase + 4, 6, 2, 8, 0},   // '”' proportional 8px
        {0x4E2Du, bmpBase + 6, 8, 2, 16, 0},  // '中' full-width 16px
    };
    std::memcpy(buf.data() + sizeof(hdr), entries, sizeof(entries));

    hal::MemoryReadStream stream(reinterpret_cast<const char*>(buf.data()), buf.size());
    gfx::StreamRfntFont font;
    TEST_ASSERT_TRUE(font.open(&stream));

    uint8_t adv = 0;
    TEST_ASSERT_TRUE(font.measureAdvance(0x201Cu, adv));
    TEST_ASSERT_EQUAL_UINT8(8u, adv);
    TEST_ASSERT_TRUE(font.measureAdvance(0x201Du, adv));
    TEST_ASSERT_EQUAL_UINT8(8u, adv);
    TEST_ASSERT_FALSE(font.measureAdvance(0x3002u, adv));  // Absent '。' must not claim full-width
    TEST_ASSERT_TRUE(font.measureAdvance(0x4E2Du, adv));
    TEST_ASSERT_EQUAL_UINT8(16u, adv);
    TEST_ASSERT_EQUAL_UINT32(0u, font.cacheMisses());

    // 2) ASCII-only .rfnt must not falsely claim CJK ideograph coverage in measureAdvance.
    const uint32_t asciiBmp = sizeof(gfx::RfntHeader) + sizeof(gfx::RfntGlyphEntry);
    std::vector<uint8_t> asciiBuf(asciiBmp + 2, 0);
    hdr.glyphCount = 1;
    std::memcpy(asciiBuf.data(), &hdr, sizeof(hdr));
    const gfx::RfntGlyphEntry a0{0x0041u, asciiBmp, 8, 2, 8, 0};
    std::memcpy(asciiBuf.data() + sizeof(hdr), &a0, sizeof(a0));

    hal::MemoryReadStream asciiStream(reinterpret_cast<const char*>(asciiBuf.data()), asciiBuf.size());
    TEST_ASSERT_TRUE(font.open(&asciiStream));
    TEST_ASSERT_TRUE(font.measureAdvance(0x0041u, adv));
    TEST_ASSERT_EQUAL_UINT8(8u, adv);
    TEST_ASSERT_FALSE(font.measureAdvance(0x4E2Du, adv));
}

void test_rfnt_rejects_32bit_overflow_headers_and_bitmaps() {
    // 1) glyphCount overflow: 0x15555556 * 12 wraps 32-bit uint32_t to a small value
    gfx::RfntHeader badHdr{};
    std::memcpy(badHdr.magic, "RFNT", 4);
    badHdr.version = 1;
    badHdr.pixelSize = 16;
    badHdr.lineHeight = 18;
    badHdr.glyphCount = 0x15555556u;

    std::vector<uint8_t> raw(sizeof(gfx::RfntHeader) + 32, 0);
    std::memcpy(raw.data(), &badHdr, sizeof(badHdr));

    hal::MemoryReadStream badStream(reinterpret_cast<const char*>(raw.data()), raw.size());
    gfx::StreamRfntFont sfont;
    TEST_ASSERT_FALSE(sfont.open(&badStream));
    gfx::MemoryRfntFont mfont;
    TEST_ASSERT_FALSE(mfont.open(raw.data(), raw.size()));

    // 2) bitmapOffset overflow: 0xFFFFFFFF + bmpBytes wraps past uint32_t
    badHdr.glyphCount = 1;
    std::memcpy(raw.data(), &badHdr, sizeof(badHdr));
    const gfx::RfntGlyphEntry badEntry{0x0041u, 0xFFFFFFFEu, 8, 8, 8, 0};
    std::memcpy(raw.data() + sizeof(gfx::RfntHeader), &badEntry, sizeof(badEntry));

    TEST_ASSERT_TRUE(sfont.open(&badStream));
    gfx::GlyphMetrics gm{};
    uint8_t scratch[64]{};
    TEST_ASSERT_FALSE(sfont.loadGlyph(0x0041u, gm, scratch, sizeof(scratch)));

    TEST_ASSERT_TRUE(mfont.open(raw.data(), raw.size()));
    TEST_ASSERT_FALSE(mfont.loadGlyph(0x0041u, gm, scratch, sizeof(scratch)));
}

void test_legacy_bookmarks_upgrade_without_losing_offsets() {
    for (uint8_t version : {1, 2}) {
        uint8_t bytes[84] = {'R','B','M','K',version,2,0,0,100,0,0,0,10,0,0,0,42};
        bytes[76] = 29;
        uint32_t checksum = hal::checksum32(bytes, 80);
        std::memcpy(bytes + 80, &checksum, sizeof(checksum));
        MemoryIndexStore store;
        TEST_ASSERT_TRUE(store.writeAt(0, bytes, version == 1 ? 20 : 84));
        reader::BookmarkStore marks;
        TEST_ASSERT_TRUE(marks.load(store, 100));
        TEST_ASSERT_TRUE(marks.preference() == reader::EncodingPreference::kAuto);
        TEST_ASSERT_EQUAL(version == 2, marks.hasResume());
        TEST_ASSERT_EQUAL_UINT32(version == 2 ? 29 : 0, marks.resumeOffset());
        marks.setPreference(reader::EncodingPreference::kUtf16BE);
        TEST_ASSERT_TRUE(marks.save(store, 100));
        TEST_ASSERT_EQUAL_UINT32(sizeof(bytes), store.size());
        TEST_ASSERT_EQUAL_UINT32(sizeof(bytes), store.readAt(0, bytes, sizeof(bytes)));
        TEST_ASSERT_EQUAL_UINT8(3, bytes[4]);
        reader::BookmarkStore restored;
        TEST_ASSERT_TRUE(restored.load(store, 100));
        TEST_ASSERT_TRUE(restored.preference() == reader::EncodingPreference::kUtf16BE);
        TEST_ASSERT_EQUAL_UINT32(10, restored.offsetAt(0));
        TEST_ASSERT_EQUAL_UINT32(42, restored.offsetAt(1));
        TEST_ASSERT_EQUAL_UINT32(marks.resumeOffset(), restored.resumeOffset());
        bytes[6] = 99;
        checksum = hal::checksum32(bytes, 80);
        std::memcpy(bytes + 80, &checksum, sizeof(checksum));
        TEST_ASSERT_TRUE(store.writeAt(0, bytes, sizeof(bytes)));
        TEST_ASSERT_FALSE(restored.load(store, 100));
        TEST_ASSERT_TRUE(restored.preference() == reader::EncodingPreference::kAuto);
    }
}

void test_encoding_switch_rebuilds_offsets_and_preserves_anchor() {
    using Pref = reader::EncodingPreference;
    gfx::BuiltinFusionFont source;
    gfx::FontRenderer font(&source);
    reader::LayoutConfig cfg;
    cfg.maxLines = 1;
    reader::ReaderEngine engine(font, cfg);
    MemoryIndexStore store;
    std::string data;
    for (int i = 0; i < 40; ++i) data.append("A\0B\0\n\0", 6);
    hal::MemoryReadStream stream(data.data(), data.size());
    TEST_ASSERT_TRUE(engine.open(&stream, &store, 121));
    TEST_ASSERT_EQUAL_UINT32(121, engine.readingPosition());
    engine.backgroundIndexStep(64);
    reader::RidxHeader header{};
    TEST_ASSERT_EQUAL_UINT32(sizeof(header), store.readAt(0, reinterpret_cast<uint8_t*>(&header), sizeof(header)));
    TEST_ASSERT_EQUAL_UINT32(cfg.hash(), header.layoutHash);
    TEST_ASSERT_TRUE(engine.changeEncoding(Pref::kUtf16LE));
    TEST_ASSERT_EQUAL_UINT32(120, engine.currentByteOffset());
    TEST_ASSERT_EQUAL_UINT32(121, engine.readingPosition());
    TEST_ASSERT_EQUAL_UINT32(21, engine.currentPageNumber());
    TEST_ASSERT_EQUAL_UINT32(sizeof(header), store.readAt(0, reinterpret_cast<uint8_t*>(&header), sizeof(header)));
    TEST_ASSERT_NOT_EQUAL(cfg.hash(), header.layoutHash);
    TEST_ASSERT_TRUE(engine.turnPages(1));
    TEST_ASSERT_EQUAL_UINT32(126, engine.readingPosition());
    TEST_ASSERT_TRUE(engine.jumpToByteOffset(121));
    TEST_ASSERT_TRUE(engine.changeEncoding(Pref::kUtf16BE));
    TEST_ASSERT_EQUAL_UINT32(121, engine.readingPosition());
    TEST_ASSERT_TRUE(engine.changeEncoding(Pref::kAuto));
    TEST_ASSERT_TRUE(engine.textEncoding() == reader::TextEncoding::kUtf8);
    TEST_ASSERT_EQUAL_UINT32(121, engine.readingPosition());
    TEST_ASSERT_EQUAL_UINT32(sizeof(header), store.readAt(0, reinterpret_cast<uint8_t*>(&header), sizeof(header)));
    TEST_ASSERT_EQUAL_UINT32(cfg.hash(), header.layoutHash);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_stream_rfnt_font_proportional_quotes_and_ascii_only_cjk);
    RUN_TEST(test_rfnt_rejects_32bit_overflow_headers_and_bitmaps);
    RUN_TEST(test_paginator_tab_indent_and_zero_width_chars);
    RUN_TEST(test_reader_remains_usable_when_index_storage_is_full);
    RUN_TEST(test_bookmark_record_rejects_damaged_offsets);
    RUN_TEST(test_no_flash_reader_rewinds_and_moves_beyond_window);
    RUN_TEST(test_index_write_failure_keeps_first_unwritten_page);
    RUN_TEST(test_paginator_bom_crlf_empty_lines_and_no_trailing_newline);
    RUN_TEST(test_paginator_chinese_kinsoku_prevents_line_start_punctuation);
    RUN_TEST(test_paginator_malformed_utf8_and_long_stream_no_loss_no_dup);
    RUN_TEST(test_page_index_resumable_and_reader_forward_backward_consistency);
    RUN_TEST(test_stream_rfnt_font_lru_cache_hits_and_misses);
    RUN_TEST(test_stream_rfnt_font_caches_24px_large_glyphs);
    RUN_TEST(test_chapter_scanner_chinese_and_english_headings);
    RUN_TEST(test_chapter_scanner_chunk_boundary_utf8_trim_and_scene_headings);
    RUN_TEST(test_bookmark_store_sorted_toggle_and_persistence);
    RUN_TEST(test_page_index_transient_read_error_does_not_mark_complete);
    RUN_TEST(test_legacy_bookmarks_upgrade_without_losing_offsets);
    RUN_TEST(test_encoding_switch_rebuilds_offsets_and_preserves_anchor);
    return UNITY_END();
}

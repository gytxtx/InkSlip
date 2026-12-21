#include <algorithm>
#include <cstring>
#include <string>
#include <unity.h>

#include "builtin_fusion_font.h"
#include "chapter_scanner.h"
#include "reader_engine.h"
#include "text_encoding.h"
#include "utf8.h"

namespace {

using reader::EncodingConfidence;
using reader::TextEncoding;

class ShortReadStream : public hal::MemoryReadStream {
public:
    explicit ShortReadStream(const std::string& text) : MemoryReadStream(text.data(), text.size()) {}

    size_t readAt(uint32_t offset, uint8_t* dst, size_t len) const override {
        if (offset >= stopAt) return 0;
        return MemoryReadStream::readAt(offset, dst, std::min<size_t>(1, len));
    }
    uint32_t stopAt = UINT32_MAX;
};

void test_utf8_scalar_boundaries_and_prefixes() {
    const struct { const char* bytes; uint32_t cp; } cases[] = {
        {"\x7F", 0x7F}, {"\xC2\x80", 0x80}, {"\xDF\xBF", 0x7FF},
        {"\xE0\xA0\x80", 0x800}, {"\xED\x9F\xBF", 0xD7FF}, {"\xEE\x80\x80", 0xE000},
        {"\xEF\xBF\xBD", 0xFFFD}, {"\xEF\xBF\xBF", 0xFFFF},
        {"\xF0\x90\x80\x80", 0x10000}, {"\xF4\x8F\xBF\xBF", 0x10FFFF},
    };
    for (const auto& item : cases) {
        const size_t len = std::strlen(item.bytes);
        const auto r = gfx::decodeUtf8(item.bytes, len);
        TEST_ASSERT_TRUE(r.valid);
        TEST_ASSERT_FALSE(r.truncated);
        TEST_ASSERT_EQUAL_UINT32(item.cp, r.codepoint);
        TEST_ASSERT_EQUAL_UINT8(len, r.bytesConsumed);
        TEST_ASSERT_TRUE(gfx::isValidUtf8(item.bytes, len));
        for (size_t cut = 1; cut < len; ++cut) {
            const auto partial = gfx::decodeUtf8(item.bytes, cut);
            TEST_ASSERT_TRUE(partial.truncated);
            TEST_ASSERT_FALSE(partial.valid);
            TEST_ASSERT_EQUAL_UINT32(0xFFFD, partial.codepoint);
            TEST_ASSERT_EQUAL_UINT8(1, partial.bytesConsumed);
            TEST_ASSERT_FALSE(gfx::isValidUtf8(item.bytes, cut));
        }
    }
    TEST_ASSERT_TRUE(gfx::isValidUtf8(nullptr, 0));
    TEST_ASSERT_FALSE(gfx::isValidUtf8(nullptr, 1));
    TEST_ASSERT_EQUAL_UINT8(0, gfx::decodeUtf8("", 0).bytesConsumed);
    TEST_ASSERT_EQUAL_UINT32(0, gfx::decodeUtf8("\0", 1).codepoint);
    TEST_ASSERT_TRUE(gfx::isValidUtf8("a\0b", 3));
}

void test_utf8_rejects_impossible_sequences_and_resynchronizes() {
    for (const char* bytes : {"\x80", "\xBF", "\xC0\x80", "\xC1\xBF", "\xC2!",
                              "\xE0\x9F", "\xE0\x80\x80", "\xED\xA0", "\xED\xBF\xBF",
                              "\xE2\x82!", "\xF0\x8F", "\xF0\x80\x80\x80", "\xF0\x90\x80!",
                              "\xF4\x90", "\xF4\x90\x80\x80", "\xF5\x80\x80\x80", "\xFF"}) {
        const size_t len = std::strlen(bytes);
        const auto r = gfx::decodeUtf8(bytes, len);
        TEST_ASSERT_FALSE(r.valid);
        TEST_ASSERT_FALSE(r.truncated);
        TEST_ASSERT_EQUAL_UINT8(1, r.bytesConsumed);
        TEST_ASSERT_EQUAL_UINT32(0xFFFD, r.codepoint);
        TEST_ASSERT_FALSE(gfx::isValidUtf8(bytes, len));
    }
    // Every possible first byte followed by ASCII must preserve that ASCII.
    for (unsigned b = 0; b < 256; ++b) {
        const char pair[] = {static_cast<char>(b), 'A'};
        const auto first = gfx::decodeUtf8(pair, sizeof(pair));
        TEST_ASSERT_EQUAL(b < 128, first.valid);
        TEST_ASSERT_EQUAL_UINT8(1, first.bytesConsumed);
        TEST_ASSERT_EQUAL_UINT32('A', gfx::decodeUtf8(pair + first.bytesConsumed, 1).codepoint);
    }
}

reader::EncodingDetection detect(const std::string& text) {
    return reader::detectTextEncoding(ShortReadStream(text));
}

void test_bom_precedence_and_damaged_utf8() {
    const struct { const char* bytes; size_t n; TextEncoding expected; } cases[] = {
        {"\xEF\xBB\xBF", 3, TextEncoding::kUtf8},
        {"\xFF\xFE", 2, TextEncoding::kUtf16LE},
        {"\xFE\xFF", 2, TextEncoding::kUtf16BE},
        {"\xFF\xFE\0\0", 4, TextEncoding::kUtf32LE},
        {"\0\0\xFE\xFF", 4, TextEncoding::kUtf32BE},
    };
    for (const auto& item : cases) {
        const auto result = detect(std::string(item.bytes, item.n));
        TEST_ASSERT_TRUE(result.encoding == item.expected);
        TEST_ASSERT_TRUE(result.confidence == EncodingConfidence::kBom);
        TEST_ASSERT_EQUAL_UINT8(item.n, result.bomBytes);
        TEST_ASSERT_FALSE(result.suspectedBinary);
    }
    const auto bad = detect("\xEF\xBB\xBFok\xFF");
    TEST_ASSERT_TRUE(bad.encoding == TextEncoding::kUtf8);
    TEST_ASSERT_TRUE(bad.invalidUtf8);
    TEST_ASSERT_EQUAL_UINT8(0, detect("\xEF\xBB").bomBytes);
    TEST_ASSERT_EQUAL_UINT8(0, detect("a\xEF\xBB\xBF").bomBytes);
}

void test_detection_confidence_and_binary_signals() {
    TEST_ASSERT_TRUE(detect("").confidence == EncodingConfidence::kUnknown);
    const auto ascii = detect("plain\ttext\r\n\f");
    TEST_ASSERT_TRUE(ascii.encoding == TextEncoding::kUtf8);
    TEST_ASSERT_TRUE(ascii.confidence == EncodingConfidence::kAsciiOnly);
    TEST_ASSERT_FALSE(ascii.suspectedBinary);
    const auto utf8 = detect("\xE4\xB8\xAD\xF0\x9F\x98\x80");
    TEST_ASSERT_TRUE(utf8.encoding == TextEncoding::kUtf8);
    TEST_ASSERT_TRUE(utf8.confidence == EncodingConfidence::kLikely);
    const auto legacy = detect("\xD6\xD0\xCE\xC4");
    TEST_ASSERT_TRUE(legacy.encoding == TextEncoding::kUnknown);
    TEST_ASSERT_TRUE(legacy.invalidUtf8);
    TEST_ASSERT_FALSE(legacy.suspectedBinary);
    TEST_ASSERT_TRUE(detect(std::string("a\0b", 3)).suspectedBinary);
    TEST_ASSERT_TRUE(detect("\x01\x02\x03\x7F").suspectedBinary);
    TEST_ASSERT_FALSE(detect("a long sentence with one control\x01").suspectedBinary);
}

void test_sample_boundary_distinguishes_split_and_truncated_scalars() {
    const std::string emoji = "\xF0\x9F\x98\x80";
    for (size_t split = 1; split < emoji.size(); ++split) {
        const std::string prefix = std::string(256 - split, 'a') + emoji.substr(0, split);
        TEST_ASSERT_TRUE(detect(prefix).invalidUtf8);
        TEST_ASSERT_TRUE(detect(prefix + "!").invalidUtf8);
        TEST_ASSERT_TRUE(detect(prefix + emoji.substr(split)).confidence == EncodingConfidence::kLikely);
    }
    const std::string book(1024, 'a');
    ShortReadStream sample(book);
    sample.stopAt = 259;
    TEST_ASSERT_FALSE(reader::detectTextEncoding(sample).readError);
}

void test_one_byte_reads_preserve_layout_chapters_and_rendering() {
    const std::string book = "\xEF\xBB\xBF" "Chapter 1\r\n" + std::string(241, 'a') +
                             "\xF0\x9F\x98\x80\xE4\xB8\xAD\xC2\xA2\r\nEnd\xF0\x9F";
    ShortReadStream shortReads(book);
    hal::MemoryReadStream normal(book.data(), book.size());
    reader::ChapterScanner chapters;
    chapters.scanAll(shortReads);
    TEST_ASSERT_TRUE(chapters.isComplete());
    TEST_ASSERT_EQUAL_UINT16(1, chapters.count());
    TEST_ASSERT_EQUAL_UINT32(3, chapters.entry(0).byteOffset);
    TEST_ASSERT_EQUAL_STRING("Chapter 1", chapters.entry(0).title);

    gfx::BuiltinFusionFont source;
    gfx::FontRenderer font(&source);
    reader::LayoutConfig cfg;
    cfg.maxWidthPx = 70;
    cfg.maxLines = 3;
    reader::ReaderEngine reference(font, cfg), actual(font, cfg);
    TEST_ASSERT_TRUE(reference.open(&normal));
    TEST_ASSERT_TRUE(actual.open(&shortReads));
    TEST_ASSERT_TRUE(actual.encodingDetection().confidence == EncodingConfidence::kBom);
    TEST_ASSERT_EQUAL_UINT32(3, actual.currentByteOffset());
    gfx::Canvas expected, rendered;
    for (;;) {
        const auto& page = actual.currentLayout();
        TEST_ASSERT_FALSE(page.readError);
        TEST_ASSERT_GREATER_THAN_UINT32(page.startOffset, page.nextOffset);
        TEST_ASSERT_EQUAL_UINT32(reference.currentLayout().nextOffset, page.nextOffset);
        expected.clear();
        rendered.clear();
        reference.renderBody(expected);
        actual.renderBody(rendered);
        TEST_ASSERT_EQUAL_MEMORY(expected.data(), rendered.data(), expected.size());
        if (page.reachedEof) break;
        TEST_ASSERT_TRUE(reference.turnPages(1));
        TEST_ASSERT_TRUE(actual.turnPages(1));
    }
    TEST_ASSERT_EQUAL_UINT32(book.size(), actual.currentLayout().nextOffset);
    actual.close();
    TEST_ASSERT_TRUE(actual.encodingDetection().encoding == TextEncoding::kUnknown);
}

void test_render_keeps_multibyte_line_beyond_window_and_replaces_bad_tail() {
    gfx::BuiltinFusionFont source;
    gfx::FontRenderer font(&source);
    reader::ReaderEngine engine(font);
    // The 79 tokens fit in one line but use 259 bytes. Byte 256 splits a scalar.
    std::string line;
    for (int i = 0; i < 57; ++i) line += "\xE2\x80\x8B";
    for (int i = 0; i < 22; ++i) line += "\xF0\x9F\x98\x80";
    const std::string book = line + "\nA\xFF" "B\xE2\x82";
    ShortReadStream stream(book);
    TEST_ASSERT_TRUE(engine.open(&stream));
    const auto& page = engine.currentLayout();
    TEST_ASSERT_EQUAL_UINT8(2, page.lineCount);
    TEST_ASSERT_EQUAL_UINT16(line.size(), page.lines[0].byteLen);
    TEST_ASSERT_EQUAL_UINT32(book.size(), page.nextOffset);
    gfx::Canvas expected, actual;
    expected.clear();
    actual.clear();
    font.drawText(expected, 12, 4, line.c_str(), true);
    font.drawText(expected, 12, 4 + engine.layoutConfig().lineStepPx, u8"A\uFFFDB\uFFFD\uFFFD", true);
    engine.renderBody(actual);
    TEST_ASSERT_EQUAL_MEMORY(expected.data(), actual.data(), expected.size());
}

void test_empty_bom_only_and_stalled_reads() {
    gfx::BuiltinFusionFont source;
    gfx::FontRenderer font(&source);
    reader::ReaderEngine engine(font);
    for (const char* bytes : {"", "\xEF\xBB\xBF"}) {
        hal::MemoryReadStream stream(bytes);
        TEST_ASSERT_TRUE(engine.open(&stream));
        TEST_ASSERT_TRUE(engine.currentLayout().reachedEof);
        TEST_ASSERT_EQUAL_UINT32(stream.size(), engine.currentLayout().nextOffset);
        TEST_ASSERT_TRUE(engine.isIndexComplete());
        TEST_ASSERT_FALSE(engine.turnPages(1));
        engine.close();
    }

    const std::string book = "\xEF\xBB\xBF" "Chapter 1\n";
    ShortReadStream stream(book);
    stream.stopAt = 2;
    TEST_ASSERT_TRUE(reader::detectTextEncoding(stream).readError);
    reader::TextPaginator paginator(font);
    const auto page = paginator.layoutPage(stream, 0);
    TEST_ASSERT_TRUE(page.readError);
    TEST_ASSERT_FALSE(page.reachedEof);
    reader::ChapterScanner chapters;
    chapters.scanAll(stream);
    TEST_ASSERT_FALSE(chapters.isComplete());
    stream.stopAt = UINT32_MAX;
    TEST_ASSERT_TRUE(chapters.scanStep(stream));
    TEST_ASSERT_EQUAL_UINT16(1, chapters.count());
}

std::string utf16Bytes(const std::u16string& text, TextEncoding enc) {
    std::string out;
    for (uint16_t unit : text) {
        out.push_back(static_cast<char>(enc == TextEncoding::kUtf16LE ? unit : unit >> 8));
        out.push_back(static_cast<char>(enc == TextEncoding::kUtf16LE ? unit >> 8 : unit));
    }
    return out;
}

void test_utf16_surrogates_crlf_offsets_and_eof() {
    for (auto enc : {TextEncoding::kUtf16LE, TextEncoding::kUtf16BE}) {
        const std::string data = utf16Bytes(u"\uFEFFA\U0001F600\r\nB\rC\n\uFEFF", enc);
        ShortReadStream input(data);
        reader::StreamWindow window(input);
        reader::TextDecoder decoder(window, enc, 0);
        TEST_ASSERT_EQUAL_UINT32(2, decoder.offset());
        reader::DecodedChar ch;
        const uint32_t expected[] = {'A', 0x1F600, '\n', 'B', '\n', 'C', '\n', 0xFEFF};
        uint32_t pos = 2;
        for (size_t i = 0; i < 8; ++i) {
            TEST_ASSERT_TRUE(decoder.next(ch));
            TEST_ASSERT_TRUE(ch.valid);
            TEST_ASSERT_EQUAL_UINT32(expected[i], ch.codepoint);
            TEST_ASSERT_EQUAL_UINT32(pos, ch.start);
            pos += i == 1 || i == 2 ? 4 : 2;
            TEST_ASSERT_EQUAL_UINT32(pos, ch.end);
        }
        TEST_ASSERT_FALSE(decoder.next(ch));
        TEST_ASSERT_FALSE(decoder.next(ch));
        TEST_ASSERT_FALSE(decoder.readError());
        TEST_ASSERT_EQUAL_UINT32(data.size(), decoder.offset());
    }
}

void test_invalid_utf16_keeps_following_unit_and_odd_tail() {
    for (auto enc : {TextEncoding::kUtf16LE, TextEncoding::kUtf16BE}) {
        const std::string data = utf16Bytes({0xDC00, 0xD800, 'A', 0xDBFF, 0xDFFF, 0xD800}, enc) + "x";
        ShortReadStream input(data);
        reader::StreamWindow window(input);
        reader::TextDecoder decoder(window, enc, 0);
        reader::DecodedChar ch;
        const uint32_t expected[] = {0xFFFD, 0xFFFD, 'A', 0x10FFFF, 0xFFFD, 0xFFFD};
        for (auto cp : expected) {
            TEST_ASSERT_TRUE(decoder.next(ch));
            TEST_ASSERT_EQUAL_UINT32(cp, ch.codepoint);
            TEST_ASSERT_EQUAL(cp != 0xFFFD, ch.valid);
            TEST_ASSERT_GREATER_THAN_UINT32(ch.start, ch.end);
        }
        TEST_ASSERT_EQUAL_UINT32(data.size(), decoder.offset());
        TEST_ASSERT_FALSE(decoder.next(ch));
    }
}

void test_decoder_cross_window_and_short_read_failure() {
    for (auto enc : {TextEncoding::kUtf16LE, TextEncoding::kUtf16BE}) {
        for (const auto* tail : {u"\U00010000", u"\r\n"}) {
            const std::string data = utf16Bytes(std::u16string(127, 'x') + tail, enc);
            ShortReadStream input(data);
            reader::StreamWindow window(input);
            reader::TextDecoder decoder(window, enc, 0);
            reader::DecodedChar ch;
            for (int i = 0; i < 128; ++i) TEST_ASSERT_TRUE(decoder.next(ch));
            TEST_ASSERT_EQUAL_UINT32(254, ch.start);
            TEST_ASSERT_EQUAL_UINT32(258, ch.end);
            TEST_ASSERT_EQUAL_UINT32(*tail == '\r' ? '\n' : 0x10000, ch.codepoint);
            input.stopAt = 256;
            reader::StreamWindow blocked(input);
            reader::TextDecoder retry(blocked, enc, 254);
            TEST_ASSERT_FALSE(retry.next(ch));
            TEST_ASSERT_TRUE(retry.readError());
            TEST_ASSERT_EQUAL_UINT32(254, retry.offset());
        }
    }
}

void test_unicode_pagination_and_render_match_utf8() {
    gfx::BuiltinFusionFont source;
    gfx::FontRenderer font(&source);
    reader::LayoutConfig cfg;
    cfg.maxLines = 2;
    cfg.maxWidthPx = 78;
    hal::MemoryReadStream text(u8"Hello世界。\U0001F600\nTwo\n\nEnd");
    for (auto enc : {TextEncoding::kUtf16LE, TextEncoding::kUtf16BE}) {
        const std::string data = utf16Bytes(u"\uFEFFHello世界。\U0001F600\r\nTwo\r\rEnd", enc);
        ShortReadStream input(data);
        reader::ReaderEngine a(font, cfg), b(font, cfg);
        TEST_ASSERT_TRUE(a.open(&text));
        TEST_ASSERT_TRUE(b.open(&input));
        TEST_ASSERT_TRUE(b.textEncoding() == enc);
        TEST_ASSERT_EQUAL_UINT32(2, b.currentByteOffset());
        gfx::Canvas left, right;
        for (;;) {
            left.clear();
            right.clear();
            a.renderBody(left);
            b.renderBody(right);
            TEST_ASSERT_EQUAL_MEMORY(left.data(), right.data(), left.size());
            TEST_ASSERT_EQUAL(a.currentLayout().reachedEof, b.currentLayout().reachedEof);
            if (a.currentLayout().reachedEof) break;
            const uint32_t next = b.currentLayout().nextOffset;
            TEST_ASSERT_TRUE(a.turnPages(1));
            TEST_ASSERT_TRUE(b.turnPages(1));
            TEST_ASSERT_EQUAL_UINT32(next, b.currentByteOffset());
        }
        TEST_ASSERT_EQUAL_UINT32(data.size(), b.currentLayout().nextOffset);
        const std::string bom = data.substr(0, 2);
        ShortReadStream empty(bom);
        TEST_ASSERT_TRUE(b.open(&empty));
        TEST_ASSERT_TRUE(b.currentLayout().reachedEof);
        TEST_ASSERT_EQUAL_UINT32(2, b.currentLayout().nextOffset);
    }
}

void test_unicode_chapters_match_raw_offsets_and_jump() {
    gfx::BuiltinFusionFont source;
    gfx::FontRenderer font(&source);
    for (auto enc : {TextEncoding::kUtf16LE, TextEncoding::kUtf16BE}) {
        const auto prefix = utf16Bytes(u"\uFEFFChapter 1\r\n\U0001F600\r", enc);
        const auto data = prefix + utf16Bytes(u"第二章 标题\n正文", enc);
        ShortReadStream stream(data);
        reader::ChapterScanner chapters;
        chapters.reset(enc);
        size_t steps = 0;
        while (!chapters.scanStep(stream, 1)) TEST_ASSERT_TRUE(++steps <= data.size());
        TEST_ASSERT_EQUAL_UINT16(2, chapters.count());
        TEST_ASSERT_EQUAL_UINT32(2, chapters.entry(0).byteOffset);
        TEST_ASSERT_EQUAL_UINT32(prefix.size(), chapters.entry(1).byteOffset);
        TEST_ASSERT_EQUAL_STRING(u8"第二章 标题", chapters.entry(1).title);
        reader::ReaderEngine engine(font, {.maxLines = 1});
        TEST_ASSERT_TRUE(engine.open(&stream));
        TEST_ASSERT_TRUE(engine.jumpToByteOffset(chapters.entry(1).byteOffset));
        TEST_ASSERT_EQUAL_UINT32(prefix.size(), engine.currentByteOffset());
        TEST_ASSERT_TRUE(engine.turnPages(-1));
        TEST_ASSERT_TRUE(engine.turnPages(1));
        TEST_ASSERT_EQUAL_UINT32(prefix.size(), engine.currentByteOffset());
    }
}

void test_encoding_switch_recovers_after_read_error() {
    const auto data = utf16Bytes(std::u16string(600, 'A'), TextEncoding::kUtf16LE);
    ShortReadStream stream(data);
    gfx::BuiltinFusionFont source;
    gfx::FontRenderer font(&source);
    reader::ReaderEngine engine(font);
    TEST_ASSERT_TRUE(engine.open(&stream, nullptr, 900));
    const uint32_t start = engine.currentByteOffset();
    stream.stopAt = 300;  // Detection succeeds, indexing stalls.
    TEST_ASSERT_FALSE(engine.changeEncoding(reader::EncodingPreference::kUtf16LE));
    TEST_ASSERT_TRUE(engine.preference() == reader::EncodingPreference::kAuto);
    TEST_ASSERT_EQUAL_UINT32(start, engine.currentByteOffset());
    TEST_ASSERT_EQUAL_UINT32(900, engine.readingPosition());
    stream.stopAt = UINT32_MAX;
    TEST_ASSERT_TRUE(engine.changeEncoding(reader::EncodingPreference::kUtf16LE));
    TEST_ASSERT_EQUAL_UINT32(900, engine.readingPosition());
    TEST_ASSERT_TRUE(engine.currentByteOffset() <= 900 && engine.currentLayout().nextOffset > 900);
}

class SequentialStream : public hal::MemoryReadStream {
public:
    using MemoryReadStream::MemoryReadStream;
    size_t readAt(uint32_t offset, uint8_t* dst, size_t len) const override {
        if (offset != next) return 0;
        const size_t n = MemoryReadStream::readAt(offset, dst, std::min<size_t>(7, len));
        next += static_cast<uint32_t>(n);
        return n;
    }
    mutable uint32_t next = 0;
};

void test_refills_never_reread_the_previous_tail() {
    for (auto enc : {TextEncoding::kUtf8, TextEncoding::kUtf16LE, TextEncoding::kUtf16BE}) {
        for (unsigned pad = 0; pad <= 4; ++pad) {
            const std::string bytes = enc == TextEncoding::kUtf8
                ? std::string(252 + pad, 'a') + u8"\U0001F600\r\n中"
                : utf16Bytes(std::u16string(126 + pad, 'a') + u"\U0001F600\r\n中", enc);
            SequentialStream input(bytes.data(), bytes.size());
            reader::StreamWindow window(input);
            reader::TextDecoder decoder(window, enc, 0);
            reader::DecodedChar ch;
            const unsigned letters = (enc == TextEncoding::kUtf8 ? 252 : 126) + pad;
            for (unsigned i = 0; i < letters; ++i) {
                TEST_ASSERT_TRUE(decoder.next(ch));
                TEST_ASSERT_EQUAL_UINT32('a', ch.codepoint);
            }
            for (uint32_t cp : {0x1F600u, 10u, 0x4E2Du}) {
                TEST_ASSERT_TRUE(decoder.next(ch));
                TEST_ASSERT_EQUAL_UINT32(cp, ch.codepoint);
            }
            TEST_ASSERT_FALSE(decoder.next(ch));
            TEST_ASSERT_FALSE(decoder.readError());
            TEST_ASSERT_EQUAL_UINT32(bytes.size(), input.next);
        }
    }
}

void test_refill_failure_does_not_publish_stale_bytes_or_move_cursor() {
    const auto bytes = std::string(253, 'x') + u8"\U0001F600tail";
    ShortReadStream stream(bytes);
    stream.stopAt = 257;
    reader::StreamWindow window(stream);
    reader::TextDecoder decoder(window, TextEncoding::kUtf8, 0);
    reader::DecodedChar ch;
    decoder.seek(253);
    TEST_ASSERT_FALSE(decoder.next(ch));
    TEST_ASSERT_TRUE(decoder.readError());
    TEST_ASSERT_EQUAL_UINT32(253, decoder.offset());
    stream.stopAt = UINT32_MAX;
    reader::StreamWindow recovered(stream);
    reader::TextDecoder retry(recovered, TextEncoding::kUtf8, decoder.offset());
    TEST_ASSERT_TRUE(retry.next(ch));
    TEST_ASSERT_EQUAL_UINT32(0x1F600, ch.codepoint);
    retry.seek(0);
    TEST_ASSERT_TRUE(retry.next(ch));
    TEST_ASSERT_EQUAL_UINT32('x', ch.codepoint);
    retry.seek(257);
    TEST_ASSERT_TRUE(retry.next(ch));
    TEST_ASSERT_EQUAL_UINT32('t', ch.codepoint);
}

void test_random_bytes_match_fresh_decodes_and_terminate() {
    uint32_t seed = 0x91BDC537u;
    std::string bytes(1024 * 1024 + 1, '\0');
    for (auto& c : bytes) {
        seed = seed * 1664525u + 1013904223u;
        c = static_cast<char>(seed >> 24);
    }
    for (auto enc : {TextEncoding::kUtf8, TextEncoding::kUtf16LE, TextEncoding::kUtf16BE}) {
        hal::MemoryReadStream stream(bytes.data(), bytes.size());
        reader::StreamWindow window(stream);
        reader::TextDecoder decoder(window, enc, 0);
        reader::DecodedChar ch;
        uint32_t pos = decoder.offset(), invalid = 0;
        while (decoder.next(ch)) {
            TEST_ASSERT_EQUAL_UINT32(pos, ch.start);
            TEST_ASSERT_TRUE(ch.end > pos && ch.end <= bytes.size() && ch.end - pos <= 4);
            TEST_ASSERT_EQUAL_UINT32(ch.end, decoder.offset());
            TEST_ASSERT_TRUE(ch.codepoint <= 0x10FFFF && (ch.codepoint < 0xD800 || ch.codepoint > 0xDFFF));
            TEST_ASSERT_NOT_EQUAL('\r', ch.codepoint);
            if (!ch.valid) {
                ++invalid;
                TEST_ASSERT_EQUAL_UINT32(0xFFFD, ch.codepoint);
            }
            // A fresh cursor has no carried bytes. Compare around every 256-byte boundary.
            if (pos % 256 < 4 || pos % 256 >= 252) {
                reader::StreamWindow fresh(stream);
                reader::TextDecoder reference(fresh, enc, pos);
                reader::DecodedChar expected;
                TEST_ASSERT_TRUE(reference.next(expected));
                TEST_ASSERT_EQUAL_UINT32(expected.end, ch.end);
                TEST_ASSERT_EQUAL_UINT32(expected.codepoint, ch.codepoint);
                TEST_ASSERT_EQUAL(expected.valid, ch.valid);
            }
            pos = ch.end;
        }
        TEST_ASSERT_TRUE(invalid > 1000);
        TEST_ASSERT_FALSE(decoder.readError());
        TEST_ASSERT_EQUAL_UINT32(bytes.size(), pos);
        TEST_ASSERT_FALSE(decoder.next(ch));
    }
}

}  // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_utf8_scalar_boundaries_and_prefixes);
    RUN_TEST(test_utf8_rejects_impossible_sequences_and_resynchronizes);
    RUN_TEST(test_bom_precedence_and_damaged_utf8);
    RUN_TEST(test_detection_confidence_and_binary_signals);
    RUN_TEST(test_sample_boundary_distinguishes_split_and_truncated_scalars);
    RUN_TEST(test_one_byte_reads_preserve_layout_chapters_and_rendering);
    RUN_TEST(test_render_keeps_multibyte_line_beyond_window_and_replaces_bad_tail);
    RUN_TEST(test_empty_bom_only_and_stalled_reads);
    RUN_TEST(test_utf16_surrogates_crlf_offsets_and_eof);
    RUN_TEST(test_invalid_utf16_keeps_following_unit_and_odd_tail);
    RUN_TEST(test_decoder_cross_window_and_short_read_failure);
    RUN_TEST(test_unicode_pagination_and_render_match_utf8);
    RUN_TEST(test_unicode_chapters_match_raw_offsets_and_jump);
    RUN_TEST(test_encoding_switch_recovers_after_read_error);
    RUN_TEST(test_refills_never_reread_the_previous_tail);
    RUN_TEST(test_refill_failure_does_not_publish_stale_bytes_or_move_cursor);
    RUN_TEST(test_random_bytes_match_fresh_decodes_and_terminate);
    return UNITY_END();
}

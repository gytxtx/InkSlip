#include <unity.h>

#include <cstdio>
#include <cstring>

#include "book_repository.h"
#include "book_state.h"
#include "chapter_scanner.h"
#include "document.h"
#include "emergency_font.h"
#include "font_renderer.h"
#include "mount_table.h"
#include "page_index.h"
#include "text_paginator.h"

namespace {

class MemBackend final : public core::IVfsBackend {
public:
    static constexpr size_t kMaxNodes = 16;
    static constexpr size_t kMaxBytes = 4096;

    bool isMounted() const override { return true; }
    bool isReadOnly() const override { return false; }
    core::VfsStat stat(const char* p) const override {
        const int i = find(p);
        return i < 0 ? core::VfsStat{} : core::VfsStat{nodes_[i].size, true, false, false};
    }
    size_t readAt(const char* p, uint32_t off, uint8_t* dst, size_t len) const override {
        const int i = find(p);
        if (i < 0 || off >= nodes_[i].size) return 0u;
        const size_t avail = nodes_[i].size - off;
        const size_t n = len < avail ? len : avail;
        std::memcpy(dst, nodes_[i].data + off, n);
        return n;
    }
    bool writeAll(const char* p, const uint8_t* data, size_t len) override {
        if (len > kMaxBytes) return false;
        int i = find(p);
        if (i < 0) {
            i = alloc();
            if (i < 0) return false;
            std::snprintf(nodes_[i].path, sizeof(nodes_[i].path), "%s", p);
        }
        nodes_[i].used = true;
        nodes_[i].size = static_cast<uint32_t>(len);
        if (len > 0u) std::memcpy(nodes_[i].data, data, len);
        return true;
    }
    core::IStreamWriter* openWriteStream(const char* p) override {
        w_.begin(this, p);
        return &w_;
    }
    bool mkdir(const char*) override { return true; }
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
    size_t listDir(const char*, core::VfsDirEntry*, size_t) const override { return 0u; }
    core::StorageStats storageStats() const override { return {kMaxNodes * kMaxBytes, 0u, true, false}; }

private:
    struct Node {
        bool used = false;
        uint32_t size = 0;
        char path[128]{};
        uint8_t data[kMaxBytes]{};
    };
    class Writer final : public core::IStreamWriter {
    public:
        void begin(MemBackend* o, const char* p) {
            owner_ = o;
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
            if (!active_ || !owner_) return false;
            active_ = false;
            return owner_->writeAll(path_, buf_, len_);
        }
        void abort() override { active_ = false; }
    private:
        MemBackend* owner_ = nullptr;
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

}  // namespace

void setUp() {}
void tearDown() {}

void test_txt_document_utf16le_detection_and_pagination() {
    MemBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));

    // UTF-16LE with BOM: "Chapter 1\nHello InkSlip v2 reader.\n"
    const char* ascii = "Chapter 1\nHello InkSlip v2 reader.\n";
    uint8_t utf16[128] = {0xFFu, 0xFEu};
    size_t pos = 2;
    for (const char* p = ascii; *p; ++p) {
        utf16[pos++] = static_cast<uint8_t>(*p);
        utf16[pos++] = 0x00u;
    }
    TEST_ASSERT_TRUE(vfs.writeAll("/books/utf16_demo.txt", utf16, pos));

    reader::TxtDocument doc;
    TEST_ASSERT_TRUE(doc.open(vfs, "/books/utf16_demo.txt"));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(reader::TextEncoding::kUtf16LE),
                            static_cast<uint8_t>(doc.encoding()));
    TEST_ASSERT_EQUAL_UINT8(2u, doc.bomBytes());
    TEST_ASSERT_EQUAL_STRING("utf16_demo", doc.title());

    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    reader::LayoutConfig cfg{};
    cfg.maxWidthPx = 120;
    cfg.maxLines = 4;
    reader::TextPaginator paginator(font, cfg);
    paginator.setEncoding(doc.encoding());

    const auto page = paginator.layoutPage(*doc.stream(), doc.bomBytes());
    TEST_ASSERT_FALSE(page.readError);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT8(2u, page.lineCount);
    TEST_ASSERT_TRUE(page.reachedEof);
}

void test_book_repository_state_index_and_chapters() {
    MemBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));

    const char* book =
        "Chapter 1 Intro\n"
        "The quick brown fox jumps over the lazy dog repeatedly for pagination testing.\n"
        "InkSlip v2 separates document sources from layout and persistent state.\n"
        "Chapter 2 Architecture\n"
        "Zero heap allocation and clean seams keep ESP8266 and ESP32 fast and reliable.\n"
        "Page indexing caches page start byte offsets under /var/cache/idx.\n";
    TEST_ASSERT_TRUE(vfs.writeAll("/books/guide.txt", reinterpret_cast<const uint8_t*>(book),
                                  std::strlen(book)));

    reader::BookRepository repo(vfs);
    reader::TxtDocument doc;
    reader::BookState state;
    TEST_ASSERT_TRUE(repo.openBook("/books/guide.txt", doc, state));
    TEST_ASSERT_TRUE(doc.isOpen());

    // Chapter scanning
    reader::ChapterScanner scanner;
    scanner.scanAll(*doc.stream(), doc.encoding());
    TEST_ASSERT_EQUAL_UINT16(2u, scanner.count());

    // PageIndex creation, pagination, and persistence under /var/cache/idx/
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    reader::LayoutConfig cfg{};
    cfg.maxWidthPx = 140;
    cfg.maxLines = 3;
    reader::TextPaginator paginator(font, cfg);
    paginator.setEncoding(doc.encoding());

    reader::PageIndex index;
    TEST_ASSERT_TRUE(repo.openPageIndex("/books/guide.txt", index, doc.identity(), paginator.indexHash(),
                                        doc.bomBytes()));
    while (!index.isComplete()) {
        index.stepIndex(*doc.stream(), paginator, 4u);
    }
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(3u, index.indexedPages());
    TEST_ASSERT_TRUE(index.persist());

    // Re-opening PageIndex reloads cached offsets cleanly from /var/cache/idx/
    reader::PageIndex reloadedIdx;
    TEST_ASSERT_TRUE(repo.openPageIndex("/books/guide.txt", reloadedIdx, doc.identity(),
                                        paginator.indexHash(), doc.bomBytes()));
    TEST_ASSERT_TRUE(reloadedIdx.isComplete());
    TEST_ASSERT_TRUE(reloadedIdx.loadedFromCache());
    TEST_ASSERT_EQUAL_UINT32(index.indexedPages(), reloadedIdx.indexedPages());

    // Damage only the offsets, leaving the header and file size valid.
    char cache[128];
    TEST_ASSERT_TRUE(vfs::pageIndexPathByIdentity(doc.identity().contentKey(), doc.size(),
                                                 cache, sizeof(cache)));
    uint8_t bytes[1024];
    const size_t n = vfs.readAt(cache, 0, bytes, sizeof(bytes));
    TEST_ASSERT_TRUE(n > sizeof(reader::PageIndex::Header) && n < sizeof(bytes));
    bytes[n - 1] ^= 1;
    TEST_ASSERT_TRUE(vfs.writeAll(cache, bytes, n));
    reader::PageIndex damaged;
    TEST_ASSERT_TRUE(repo.openPageIndex("/books/guide.txt", damaged, doc.identity(),
                                        paginator.indexHash(), doc.bomBytes()));
    TEST_ASSERT_FALSE(damaged.loadedFromCache());

    // Persist BookState (resume offset + bookmark) under /var/state/books/
    uint32_t page1Off = 0;
    TEST_ASSERT_TRUE(reloadedIdx.getPageOffset(1u, page1Off));
    state.setResume(page1Off);
    TEST_ASSERT_TRUE(state.toggleBookmark(page1Off));
    TEST_ASSERT_TRUE(repo.saveBookState("/books/guide.txt", state, doc.identity()));

    // Re-open book -> restores resume offset & bookmark automatically
    reader::TxtDocument doc2;
    reader::BookState state2;
    TEST_ASSERT_TRUE(repo.openBook("/books/guide.txt", doc2, state2));
    TEST_ASSERT_EQUAL_UINT32(page1Off, state2.resumeOffset());
    TEST_ASSERT_TRUE(state2.containsBookmark(page1Off));
    TEST_ASSERT_EQUAL_UINT8(1u, state2.bookmarkCount());

    // Delete book state clears both /var/state/books/ and /var/cache/idx/
    TEST_ASSERT_TRUE(repo.deleteBookState("/books/guide.txt"));
    reader::BookState state3;
    TEST_ASSERT_TRUE(repo.openBook("/books/guide.txt", doc2, state3));
    TEST_ASSERT_EQUAL_UINT32(0u, state3.resumeOffset());
    TEST_ASSERT_EQUAL_UINT8(0u, state3.bookmarkCount());
}

void test_empty_legacy_and_split_multibyte_prefix() {
    MemBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    reader::TxtDocument doc;
    const char* path = "/books/encoding.txt";
    uint8_t data[256]{};
    TEST_ASSERT_TRUE(vfs.writeAll(path, data, 0));
    TEST_ASSERT_TRUE(doc.open(vfs, path));
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    reader::TextPaginator paginator(font);
    TEST_ASSERT_TRUE(paginator.layoutPage(*doc.stream(), 0).reachedEof);
    data[0] = 0xd6; data[1] = 0xd0;
    TEST_ASSERT_TRUE(vfs.writeAll(path, data, 2));
    TEST_ASSERT_TRUE(doc.open(vfs, path));
    TEST_ASSERT_TRUE(doc.detection().invalidUtf8);
    std::memset(data, 'a', sizeof(data));
    data[252] = 0xf0; data[253] = 0x9f; data[254] = 0x98; data[255] = 0x80;
    TEST_ASSERT_TRUE(vfs.writeAll(path, data, sizeof(data)));
    TEST_ASSERT_TRUE(doc.open(vfs, path));
    TEST_ASSERT_FALSE(doc.detection().invalidUtf8);
    TEST_ASSERT_TRUE(vfs.writeAll(path, data, 255));
    TEST_ASSERT_TRUE(doc.open(vfs, path));
    TEST_ASSERT_TRUE(doc.detection().invalidUtf8);
}

void test_large_stream_short_read_and_long_line_progress() {
    struct LargeStream final : core::IReadStream {
        bool failMiddle = false;
        uint32_t size() const override { return 2u * 1024u * 1024u; }
        size_t readAt(uint32_t off, uint8_t* dst, size_t len) const override {
            if (off >= size()) return 0;
            if (len > size() - off) len = size() - off;
            if (failMiddle && off == size() / 2 - 128u) --len;
            std::memset(dst, 'x', len);
            return len;
        }
    } stream;
    reader::BookIdentity id{};
    stream.failMiddle = true;
    TEST_ASSERT_FALSE(reader::computeBookIdentity(stream, "/books/long", id));
    stream.failMiddle = false;
    TEST_ASSERT_TRUE(reader::computeBookIdentity(stream, "/books/long", id));
    gfx::EmergencyFont emergency;
    gfx::FontRenderer font(&emergency);
    reader::TextPaginator paginator(font);
    uint32_t pos = 0;
    for (unsigned i = 0; i < 20000 && pos < stream.size(); ++i) {
        auto page = paginator.layoutPage(stream, pos);
        TEST_ASSERT_FALSE(page.readError);
        TEST_ASSERT_TRUE(page.nextOffset > pos);
        pos = page.nextOffset;
    }
    TEST_ASSERT_EQUAL_UINT32(stream.size(), pos);
}

void test_middle_replacement_and_sampling_limit() {
    MemBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));
    reader::BookRepository repo(vfs);
    reader::TxtDocument doc;
    reader::BookState state;
    uint8_t line[2048];
    std::memset(line, 'a', sizeof(line));
    const char* path = "/books/long.txt";
    TEST_ASSERT_TRUE(vfs.writeAll(path, line, sizeof(line)));
    TEST_ASSERT_TRUE(repo.openBook(path, doc, state));
    const auto old = doc.identity();
    state.setResume(900);
    TEST_ASSERT_TRUE(repo.saveBookState(path, state, old));
    line[1024] = 'b';
    TEST_ASSERT_TRUE(vfs.writeAll(path, line, sizeof(line)));
    TEST_ASSERT_TRUE(repo.openBook(path, doc, state));
    TEST_ASSERT_EQUAL_UINT32(old.headHash, doc.identity().headHash);
    TEST_ASSERT_EQUAL_UINT32(old.tailHash, doc.identity().tailHash);
    TEST_ASSERT_FALSE(old.matchesContent(doc.identity()));
    TEST_ASSERT_NOT_EQUAL_UINT32(old.contentKey(), doc.identity().contentKey());
    TEST_ASSERT_EQUAL_UINT32(0, state.resumeOffset());
    const auto changed = doc.identity();
    line[512] = 'c';  // deliberately outside all three samples
    TEST_ASSERT_TRUE(vfs.writeAll(path, line, sizeof(line)));
    TEST_ASSERT_TRUE(repo.openBook(path, doc, state));
    TEST_ASSERT_TRUE(changed.matchesContent(doc.identity()));
}

void test_book_identity_move_replace_utf_boundaries_and_9_factor_index_invalidation() {
    MemBackend flash;
    vfs::MountTable vfs;
    TEST_ASSERT_TRUE(vfs.mount("/", &flash, false));

    const char* bookA =
        "Chapter 1 Original Novel\n"
        "AAAA content block with distinct head and tail bytes for fingerprinting test 1111.\n";
    const char* bookB =
        "Chapter 1 Replaced Novel\n"
        "BBBB content block with identical byte size and changed fingerprint content! 2222.\n";
    TEST_ASSERT_EQUAL_UINT(std::strlen(bookA), std::strlen(bookB));

    TEST_ASSERT_TRUE(vfs.writeAll("/books/orig.txt", reinterpret_cast<const uint8_t*>(bookA),
                                  std::strlen(bookA)));

    reader::BookRepository repo(vfs);
    reader::TxtDocument doc;
    reader::BookState st;
    TEST_ASSERT_TRUE(repo.openBook("/books/orig.txt", doc, st));
    st.setResume(40u);
    TEST_ASSERT_TRUE(st.toggleBookmark(25u));
    TEST_ASSERT_TRUE(repo.saveBookState("/books/orig.txt", st, doc.identity()));

    // 1. Move / rename book -> content identity preserves resume offset & bookmark!
    TEST_ASSERT_TRUE(vfs.rename("/books/orig.txt", "/books/moved_novel.txt"));
    reader::TxtDocument movedDoc;
    reader::BookState movedSt;
    TEST_ASSERT_TRUE(repo.openBook("/books/moved_novel.txt", movedDoc, movedSt));
    TEST_ASSERT_EQUAL_UINT32(40u, movedSt.resumeOffset());
    TEST_ASSERT_TRUE(movedSt.containsBookmark(25u));

    // 2. Replace at same path with IDENTICAL byte length -> different fingerprint rejects old state!
    TEST_ASSERT_TRUE(vfs.writeAll("/books/moved_novel.txt", reinterpret_cast<const uint8_t*>(bookB),
                                  std::strlen(bookB)));
    reader::TxtDocument repDoc;
    reader::BookState repSt;
    TEST_ASSERT_TRUE(repo.openBook("/books/moved_novel.txt", repDoc, repSt));
    TEST_ASSERT_EQUAL_UINT32(0u, repSt.resumeOffset());
    TEST_ASSERT_EQUAL_UINT8(0u, repSt.bookmarkCount());

    // 3. UTF-8 continuation-byte and UTF-16 low-surrogate alignment
    // UTF-8: "中" (E4 B8 AD) + "文" (E6 96 87)
    const uint8_t utf8Bytes[] = {0xE4u, 0xB8u, 0xADu, 0xE6u, 0x96u, 0x87u};
    TEST_ASSERT_TRUE(vfs.writeAll("/books/utf8.txt", utf8Bytes, sizeof(utf8Bytes)));
    vfs::VfsReadStream sUtf8;
    TEST_ASSERT_TRUE(sUtf8.open(vfs, "/books/utf8.txt"));
    TEST_ASSERT_EQUAL_UINT32(0u, reader::alignOffsetToCharBoundary(sUtf8, reader::TextEncoding::kUtf8, 1u, 0u));
    TEST_ASSERT_EQUAL_UINT32(0u, reader::alignOffsetToCharBoundary(sUtf8, reader::TextEncoding::kUtf8, 2u, 0u));
    TEST_ASSERT_EQUAL_UINT32(3u, reader::alignOffsetToCharBoundary(sUtf8, reader::TextEncoding::kUtf8, 3u, 0u));
    TEST_ASSERT_EQUAL_UINT32(3u, reader::alignOffsetToCharBoundary(sUtf8, reader::TextEncoding::kUtf8, 5u, 0u));

    // UTF-16LE with BOM + surrogate pair U+1F600 (D83D DE00)
    const uint8_t utf16Bytes[] = {0xFFu, 0xFEu, 0x3Du, 0xD8u, 0x00u, 0xDEu, 0x41u, 0x00u};
    TEST_ASSERT_TRUE(vfs.writeAll("/books/utf16.txt", utf16Bytes, sizeof(utf16Bytes)));
    vfs::VfsReadStream sUtf16;
    TEST_ASSERT_TRUE(sUtf16.open(vfs, "/books/utf16.txt"));
    // Odd byte inside high surrogate -> snaps to 2; low surrogate at 4 -> snaps back to high surrogate at 2!
    TEST_ASSERT_EQUAL_UINT32(2u, reader::alignOffsetToCharBoundary(sUtf16, reader::TextEncoding::kUtf16LE, 3u, 2u));
    TEST_ASSERT_EQUAL_UINT32(2u, reader::alignOffsetToCharBoundary(sUtf16, reader::TextEncoding::kUtf16LE, 4u, 2u));
    TEST_ASSERT_EQUAL_UINT32(2u, reader::alignOffsetToCharBoundary(sUtf16, reader::TextEncoding::kUtf16LE, 5u, 2u));
    TEST_ASSERT_EQUAL_UINT32(6u, reader::alignOffsetToCharBoundary(sUtf16, reader::TextEncoding::kUtf16LE, 6u, 2u));

    // 4. All layout invalidation factors produce distinct index hashes
    reader::LayoutConfig base{};
    const uint32_t hBase = base.hash();
    { auto c = base; c.fontIdentity = 123u; TEST_ASSERT_NOT_EQUAL_UINT32(hBase, c.hash()); }
    { auto c = base; c.fontPixelSize = 16u; TEST_ASSERT_NOT_EQUAL_UINT32(hBase, c.hash()); }
    { auto c = base; c.lineStepPx = 18u; TEST_ASSERT_NOT_EQUAL_UINT32(hBase, c.hash()); }
    { auto c = base; c.marginX = 12u; TEST_ASSERT_NOT_EQUAL_UINT32(hBase, c.hash()); }
    { auto c = base; c.viewportW = 400u; c.viewportH = 300u; TEST_ASSERT_NOT_EQUAL_UINT32(hBase, c.hash()); }
    { auto c = base; c.portrait = true; TEST_ASSERT_NOT_EQUAL_UINT32(hBase, c.hash()); }
    { auto c = base; c.algoVersion = 99u; TEST_ASSERT_NOT_EQUAL_UINT32(hBase, c.hash()); }

    // 5. Corrupt PageIndex is discarded & rebuilt cleanly without harming BookState
    repSt.setResume(10u);
    TEST_ASSERT_TRUE(repo.saveBookState("/books/moved_novel.txt", repSt, repDoc.identity()));
    char idxPath[128];
    TEST_ASSERT_TRUE(vfs::pageIndexPathByIdentity(repDoc.identity().contentKey(),
                                                  repDoc.identity().fileSize, idxPath, sizeof(idxPath)));
    const uint8_t junk[] = "BAD_RIDX_DATA";
    TEST_ASSERT_TRUE(vfs.writeAll(idxPath, junk, sizeof(junk)));

    reader::PageIndex idx;
    TEST_ASSERT_TRUE(repo.openPageIndex("/books/moved_novel.txt", idx, repDoc.identity(), hBase, 0u));
    TEST_ASSERT_FALSE(idx.loadedFromCache());
    // Durable BookState remains completely unaffected!
    reader::TxtDocument checkDoc;
    reader::BookState checkSt;
    TEST_ASSERT_TRUE(repo.openBook("/books/moved_novel.txt", checkDoc, checkSt));
    TEST_ASSERT_EQUAL_UINT32(10u, checkSt.resumeOffset());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_txt_document_utf16le_detection_and_pagination);
    RUN_TEST(test_book_repository_state_index_and_chapters);
    RUN_TEST(test_empty_legacy_and_split_multibyte_prefix);
    RUN_TEST(test_large_stream_short_read_and_long_line_progress);
    RUN_TEST(test_middle_replacement_and_sampling_limit);
    RUN_TEST(test_book_identity_move_replace_utf_boundaries_and_9_factor_index_invalidation);
    return UNITY_END();
}

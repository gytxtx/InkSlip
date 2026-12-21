#pragma once

#include "book_state.h"
#include "document.h"
#include "mount_table.h"
#include "page_index.h"

namespace reader {

// Domain repository pairing a VFS book path with its TxtDocument, content-fingerprinted
// BookState (/var/state/books/), and rebuildable PageIndex (/var/cache/idx/) (ADR-0009, ADR-0017).
class BookRepository {
public:
    explicit BookRepository(vfs::MountTable& vfs) : vfs_(vfs) {}

    bool openBook(const char* vfsPath, TxtDocument& outDoc, BookState& outState);
    bool saveBookState(const char* vfsPath, const BookState& state, const BookIdentity& identity);
    bool deleteBookState(const char* vfsPath);
    bool openPageIndex(const char* vfsPath, PageIndex& outIndex,
                       const BookIdentity& identity, uint32_t layoutHash, uint32_t startOffset = 0u);

private:
    vfs::MountTable& vfs_;
};

}  // namespace reader

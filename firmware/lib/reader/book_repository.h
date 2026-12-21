#pragma once

#include "book_state.h"
#include "document.h"
#include "mount_table.h"
#include "page_index.h"

namespace reader {

// Domain repository pairing a VFS book path with its TxtDocument, BookState (/var/state/books/),
// and rebuildable PageIndex (/var/cache/idx/) (GLOSSARY: BookRepository, ADR-0009).
class BookRepository {
public:
    explicit BookRepository(vfs::MountTable& vfs) : vfs_(vfs) {}

    bool openBook(const char* vfsPath, TxtDocument& outDoc, BookState& outState);
    bool saveBookState(const char* vfsPath, const BookState& state, uint32_t fileSize);
    bool deleteBookState(const char* vfsPath);
    bool openPageIndex(const char* vfsPath, PageIndex& outIndex,
                       uint32_t fileSize, uint32_t layoutHash, uint32_t startOffset = 0u);

private:
    vfs::MountTable& vfs_;
};

}  // namespace reader

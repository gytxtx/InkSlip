#pragma once

#include <cstdint>
#include "stream_if.h"

namespace hal {

struct BookEntry {
    char name[64] = {0};
    char path[128] = {0};
    uint32_t fileSize = 0;
    bool fromSd = false;
    bool isDir = false;
    bool isParent = false;
};

// Platform-independent book library & full-disk file manager abstraction.
class IBookLibrary {
public:
    virtual ~IBookLibrary() = default;
    virtual uint16_t refresh() = 0;
    virtual uint16_t count() const = 0;
    virtual bool getEntry(uint16_t index, BookEntry& out) const = 0;
    virtual const IReadStream* openBook(uint16_t index) = 0;
    virtual void closeActiveBook() = 0;

    // Optional full-disk directory browsing & file management operations.
    virtual bool supportsFileManager() const { return false; }
    virtual bool browseRoot() { return false; }
    virtual bool enterDirectory(uint16_t /*index*/) { return false; }
    virtual bool navigateUp() { return false; }
    virtual bool deleteEntry(uint16_t /*index*/) { return false; }
    virtual bool restoreEntry(uint16_t /*index*/) { return false; }
    virtual const char* currentLocation() const { return "/"; }
    virtual const IReadStream* openBookByPath(const char* /*path*/, bool /*fromSd*/) { return nullptr; }

    // Optional per-book persistence stores & active stream accessors for the currently open book.
    virtual const IReadStream* activeStream() const { return nullptr; }
    virtual IIndexStore* activeIndexStore() { return nullptr; }
    virtual IIndexStore* activeBookmarkStore() { return nullptr; }
};

}  // namespace hal

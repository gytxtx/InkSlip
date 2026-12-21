#include "book_repository.h"
#include "fhs_paths.h"
#include "record_store.h"

namespace reader {

namespace {
#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
bool isValidBookPath(const char* vfsPath) {
    char norm[vfs::MountTable::kMaxPathLen];
    return vfs::normalizePath(vfsPath, norm, sizeof(norm));
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
bool computeIdentityForPath(const vfs::MountTable& vfs, const char* normPath, BookIdentity& outId) {
    vfs::VfsReadStream rs;
    if (!rs.open(vfs, normPath)) return false;
    return computeBookIdentity(rs, normPath, outId);
}
}  // namespace

bool BookRepository::openBook(const char* vfsPath, TxtDocument& outDoc, BookState& outState) {
    if (!outDoc.open(vfs_, vfsPath, EncodingPreference::kAuto)) return false;

    const BookIdentity& id = outDoc.identity();
    char statePath[64];
    bool loaded = false;

    // 1. Primary lookup by lightweight content fingerprint (survives renames & moves).
    if (vfs::bookStatePathByIdentity(id.contentKey(), id.fileSize, statePath, sizeof(statePath))) {
        vfs::VfsRecordStore store(vfs_, statePath);
        loaded = outState.load(store, id);
    }
    // 2. Fallback lookup by legacy path-hash key (still verified against full content identity).
    if (!loaded && vfs::bookStatePath(outDoc.vfsPath(), statePath, sizeof(statePath))) {
        vfs::VfsRecordStore store(vfs_, statePath);
        loaded = outState.load(store, id);
    }

    if (loaded) {
        outDoc.setEncodingPreference(outState.preference());
        if (outDoc.stream()) {
            outState.alignAllOffsets(*outDoc.stream(), outDoc.encoding(), outDoc.bomBytes());
        }
    } else {
        outState.clear();
        outState.setResume(outDoc.bomBytes());
    }
    return true;
}

bool BookRepository::saveBookState(const char* vfsPath, const BookState& state,
                                   const BookIdentity& identity) {
    if (!isValidBookPath(vfsPath)) return false;
    char statePath[64];
    if (!vfs::bookStatePathByIdentity(identity.contentKey(), identity.fileSize,
                                      statePath, sizeof(statePath))) {
        return false;
    }
    vfs::VfsRecordStore store(vfs_, statePath);
    return state.save(store, identity);
}

bool BookRepository::deleteBookState(const char* vfsPath) {
    char norm[vfs::MountTable::kMaxPathLen];
    char statePath[64];
    if (!vfs::normalizePath(vfsPath, norm, sizeof(norm))) return false;
    bool removed = false;

    // If book file still exists, remove its identity-keyed state and PageIndex.
    BookIdentity id{};
    if (computeIdentityForPath(vfs_, norm, id)) {
        if (vfs::bookStatePathByIdentity(id.contentKey(), id.fileSize, statePath, sizeof(statePath))) {
            vfs::VfsRecordStore store(vfs_, statePath);
            removed = store.remove() || removed;
        }
        if (vfs::pageIndexPathByIdentity(id.contentKey(), id.fileSize, statePath, sizeof(statePath))) {
            removed = vfs_.remove(statePath) || removed;
        }
    }

    // Also remove any legacy path-hash state and index files.
    if (vfs::bookStatePath(norm, statePath, sizeof(statePath))) {
        vfs::VfsRecordStore store(vfs_, statePath);
        removed = store.remove() || removed;
    }
    if (vfs::pageIndexPath(norm, statePath, sizeof(statePath))) {
        removed = vfs_.remove(statePath) || removed;
    }
    return removed;
}

bool BookRepository::openPageIndex(const char* vfsPath, PageIndex& outIndex,
                                   const BookIdentity& identity, uint32_t layoutHash,
                                   uint32_t startOffset) {
    if (!isValidBookPath(vfsPath)) return false;
    char idxPath[64];
    if (!vfs::pageIndexPathByIdentity(identity.contentKey(), identity.fileSize,
                                      idxPath, sizeof(idxPath))) {
        return false;
    }
    return outIndex.open(&vfs_, idxPath, identity, layoutHash, startOffset);
}

}  // namespace reader

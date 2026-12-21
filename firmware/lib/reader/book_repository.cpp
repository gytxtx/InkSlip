#include "book_repository.h"
#include "fhs_paths.h"
#include "record_store.h"

namespace reader {

bool BookRepository::openBook(const char* vfsPath, TxtDocument& outDoc, BookState& outState) {
    char norm[vfs::MountTable::kMaxPathLen];
    if (!vfs::normalizePath(vfsPath, norm, sizeof(norm))) return false;
    if (!outDoc.open(vfs_, norm, EncodingPreference::kAuto)) return false;

    char statePath[128];
    if (vfs::bookStatePath(norm, statePath, sizeof(statePath))) {
        vfs::VfsRecordStore store(vfs_, statePath);
        if (outState.load(store, outDoc.size())) {
            outDoc.setEncodingPreference(outState.preference());
        } else {
            outState.clear();
            outState.setResume(outDoc.bomBytes());
        }
    } else {
        outState.clear();
        outState.setResume(outDoc.bomBytes());
    }
    return true;
}

bool BookRepository::saveBookState(const char* vfsPath, const BookState& state, uint32_t fileSize) {
    char norm[vfs::MountTable::kMaxPathLen];
    char statePath[128];
    if (!vfs::normalizePath(vfsPath, norm, sizeof(norm))) return false;
    if (!vfs::bookStatePath(norm, statePath, sizeof(statePath))) return false;
    vfs::VfsRecordStore store(vfs_, statePath);
    return state.save(store, fileSize);
}

bool BookRepository::deleteBookState(const char* vfsPath) {
    char norm[vfs::MountTable::kMaxPathLen];
    char statePath[128];
    char idxPath[128];
    if (!vfs::normalizePath(vfsPath, norm, sizeof(norm))) return false;
    bool removed = false;
    if (vfs::bookStatePath(norm, statePath, sizeof(statePath))) {
        vfs::VfsRecordStore store(vfs_, statePath);
        removed = store.remove() || removed;
    }
    if (vfs::pageIndexPath(norm, idxPath, sizeof(idxPath))) {
        removed = vfs_.remove(idxPath) || removed;
    }
    return removed;
}

bool BookRepository::openPageIndex(const char* vfsPath, PageIndex& outIndex,
                                   uint32_t fileSize, uint32_t layoutHash, uint32_t startOffset) {
    char norm[vfs::MountTable::kMaxPathLen];
    char idxPath[128];
    if (!vfs::normalizePath(vfsPath, norm, sizeof(norm))) return false;
    if (!vfs::pageIndexPath(norm, idxPath, sizeof(idxPath))) return false;
    return outIndex.open(&vfs_, idxPath, fileSize, layoutHash, startOffset);
}

}  // namespace reader

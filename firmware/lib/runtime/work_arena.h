#pragma once

#include <cstddef>
#include <cstdint>
#include <new>
#include "book_state.h"
#include "chapter_scanner.h"
#include "document.h"
#include "interfaces.h"
#include "page_index.h"
#include "stream_rfnt_font.h"

namespace runtime {

// Mode-scoped mutually exclusive static workspaces (ADR-0012).
// High-RAM subsystems share one static .bss region instead of staying permanently resident.
struct ReaderWorkspace {
    reader::TxtDocument doc;
    reader::BookState state;
    reader::PageIndex pageIndex;
    reader::ChapterScanner chapters;
    gfx::StreamRfntFont externalFont;
    vfs::VfsReadStream fontStream;
    char activeFontPath[96]{};
};

struct FilesWorkspace {
    static constexpr size_t kMaxEntries = 48;
    core::VfsDirEntry entries[kMaxEntries]{};
    size_t count = 0;
    char currentDir[160]{};
};

struct TransferWorkspace {
    static constexpr size_t kIoBufBytes = 2048;
    uint8_t ioBuf[kIoBufBytes]{};
    char apSsid[32]{};
    char staIp[24]{};
    char url[48]{};
    char pairingPin[8]{};
    bool isApMode = false;
    bool active = false;
};

enum class ArenaMode : uint8_t {
    kNone = 0,
    kReader = 1,
    kFiles = 2,
    kTransfer = 3,
};

// Zero-initialized static arena (.bss-safe per ADR-0011 & ADR-0012).
class WorkArena {
public:
    static constexpr size_t kMax1 =
        sizeof(ReaderWorkspace) > sizeof(FilesWorkspace) ? sizeof(ReaderWorkspace) : sizeof(FilesWorkspace);
    static constexpr size_t kStorageBytes =
        kMax1 > sizeof(TransferWorkspace) ? kMax1 : sizeof(TransferWorkspace);

    ~WorkArena() { release(); }

    ArenaMode mode() const { return mode_; }

    ReaderWorkspace* acquireReader() {
        if (mode_ == ArenaMode::kReader) {
            return reinterpret_cast<ReaderWorkspace*>(storage_);
        }
        release();
        auto* ws = new (storage_) ReaderWorkspace();
        mode_ = ArenaMode::kReader;
        return ws;
    }

    FilesWorkspace* acquireFiles() {
        if (mode_ == ArenaMode::kFiles) {
            return reinterpret_cast<FilesWorkspace*>(storage_);
        }
        release();
        auto* ws = new (storage_) FilesWorkspace();
        mode_ = ArenaMode::kFiles;
        return ws;
    }

    TransferWorkspace* acquireTransfer() {
        if (mode_ == ArenaMode::kTransfer) {
            return reinterpret_cast<TransferWorkspace*>(storage_);
        }
        release();
        auto* ws = new (storage_) TransferWorkspace();
        mode_ = ArenaMode::kTransfer;
        return ws;
    }

    ReaderWorkspace* reader() {
        return mode_ == ArenaMode::kReader ? reinterpret_cast<ReaderWorkspace*>(storage_) : nullptr;
    }
    FilesWorkspace* files() {
        return mode_ == ArenaMode::kFiles ? reinterpret_cast<FilesWorkspace*>(storage_) : nullptr;
    }
    TransferWorkspace* transfer() {
        return mode_ == ArenaMode::kTransfer ? reinterpret_cast<TransferWorkspace*>(storage_) : nullptr;
    }

    void release() {
        switch (mode_) {
            case ArenaMode::kReader:
                reinterpret_cast<ReaderWorkspace*>(storage_)->~ReaderWorkspace();
                break;
            case ArenaMode::kFiles:
                reinterpret_cast<FilesWorkspace*>(storage_)->~FilesWorkspace();
                break;
            case ArenaMode::kTransfer:
                reinterpret_cast<TransferWorkspace*>(storage_)->~TransferWorkspace();
                break;
            case ArenaMode::kNone:
                break;
        }
        mode_ = ArenaMode::kNone;
    }

private:
    alignas(std::max_align_t) uint8_t storage_[kStorageBytes];
    ArenaMode mode_;
};

}  // namespace runtime

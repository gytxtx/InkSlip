#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include "book_state.h"
#include "chapter_scanner.h"
#include "document.h"
#include "interfaces.h"
#include "page_index.h"
#include "status.h"
#include "stream_rfnt_font.h"
#include "types.h"

namespace runtime {

// Mode-scoped mutually exclusive static workspaces (ADR-0012, ADR-0014).
// High-RAM subsystems share one static .bss region instead of staying permanently resident.
struct ReaderWorkspace {
    reader::TxtDocument doc;
    reader::BookState state;
    reader::PageIndex pageIndex;
    reader::ChapterScanner chapters;
    gfx::StreamRfntFont externalFont;
    vfs::VfsReadStream fontStream;
    uint32_t fontId = 0;
    char lineUtf8[reader::TextPaginator::kMaxLineBytes + 1]{};
};

struct FilesWorkspace {
    static constexpr size_t kMaxEntries = 48;
    core::VfsDirEntry entries[kMaxEntries]{};
    size_t count = 0;
    char currentDir[160]{};
};

struct TransferWorkspace {
    static constexpr size_t kIoBufBytes = 2048;
    static constexpr size_t kMaxFileEntries = 16;
    uint8_t ioBuf[kIoBufBytes]{};
    core::VfsDirEntry fileEntries[kMaxFileEntries]{};
    reader::BookState bookState{};
    reader::BookIdentity bookIdentity{};
    vfs::VfsReadStream bookStream{};
    char apSsid[32]{};
    char apPass[16]{};
    char staSsid[33]{};
    char staIp[24]{};
    char url[48]{};
    char pairingPin[8]{};
    bool isApMode = false;
    bool staConnecting = false;
    bool active = false;
};

enum class ArenaMode : uint8_t {
    kNone = 0,
    kReader = 1,
    kFiles = 2,
    kTransfer = 3,
};

// Lightweight generation-checked handle preventing stale pointer dereference across
// workspace handoffs (ADR-0014). Zero heap, no reference counting.
template <typename T>
struct ArenaHandle {
    ArenaMode mode = ArenaMode::kNone;
    uint32_t generation = 0u;

    bool valid() const { return mode != ArenaMode::kNone && generation != 0u; }
    void reset() {
        mode = ArenaMode::kNone;
        generation = 0u;
    }
};

// Zero-initialized static arena (.bss-safe per ADR-0011, ADR-0012, ADR-0014).
// Enforces single active owner, explicit destructor lifetime ending, and generation checks.
class WorkArena {
public:
    static constexpr size_t kMax1 =
        sizeof(ReaderWorkspace) > sizeof(FilesWorkspace) ? sizeof(ReaderWorkspace) : sizeof(FilesWorkspace);
    static constexpr size_t kStorageBytes =
        kMax1 > sizeof(TransferWorkspace) ? kMax1 : sizeof(TransferWorkspace);
    static constexpr size_t kAlignment = alignof(std::max_align_t);

    static_assert(alignof(ReaderWorkspace) <= kAlignment, "ReaderWorkspace alignment exceeds WorkArena");
    static_assert(alignof(FilesWorkspace) <= kAlignment, "FilesWorkspace alignment exceeds WorkArena");
    static_assert(alignof(TransferWorkspace) <= kAlignment, "TransferWorkspace alignment exceeds WorkArena");

    ~WorkArena() { release(); }

    size_t peakBytes() const { return peakBytes_; }
    ArenaMode mode() const { return mode_; }
    bool hasOwner() const { return hasOwner_; }
    core::AppId owner() const { return owner_; }
    uint32_t generation() const { return generation_; }
    static constexpr size_t capacityBytes() { return kStorageBytes; }

    // Explicit runtime capacity & alignment check for dynamic/future workspace requests (ADR-0015).
    static core::Status checkCapacity(size_t requiredBytes, size_t requiredAlign = 1u) {
        if (requiredBytes == 0u || requiredAlign == 0u) {
            return core::Status::Fail(core::ErrorCode::kInvalidArgument);
        }
        if (requiredBytes > kStorageBytes || requiredAlign > kAlignment) {
            return core::Status::Fail(core::ErrorCode::kResourceExhausted);
        }
        return core::Status::Ok();
    }

    ReaderWorkspace* acquireReader(core::AppId owner = core::AppId::kReader,
                                   ArenaHandle<ReaderWorkspace>* outHandle = nullptr) {
        if (mode_ == ArenaMode::kReader && hasOwner_ && owner_ == owner) {
            if (outHandle) *outHandle = {ArenaMode::kReader, generation_};
            return reinterpret_cast<ReaderWorkspace*>(storage_);
        }
        release();
        auto* ws = new (storage_) ReaderWorkspace();
        mode_ = ArenaMode::kReader;
        if (sizeof(*ws) > peakBytes_) peakBytes_ = sizeof(*ws);
        owner_ = owner;
        hasOwner_ = true;
        ++generation_;
        if (generation_ == 0u) ++generation_;
        if (outHandle) *outHandle = {ArenaMode::kReader, generation_};
        return ws;
    }

    FilesWorkspace* acquireFiles(core::AppId owner = core::AppId::kFiles,
                                 ArenaHandle<FilesWorkspace>* outHandle = nullptr) {
        if (mode_ == ArenaMode::kFiles && hasOwner_ && owner_ == owner) {
            if (outHandle) *outHandle = {ArenaMode::kFiles, generation_};
            return reinterpret_cast<FilesWorkspace*>(storage_);
        }
        release();
        auto* ws = new (storage_) FilesWorkspace();
        mode_ = ArenaMode::kFiles;
        if (sizeof(*ws) > peakBytes_) peakBytes_ = sizeof(*ws);
        owner_ = owner;
        hasOwner_ = true;
        ++generation_;
        if (generation_ == 0u) ++generation_;
        if (outHandle) *outHandle = {ArenaMode::kFiles, generation_};
        return ws;
    }

    TransferWorkspace* acquireTransfer(core::AppId owner = core::AppId::kTransfer,
                                       ArenaHandle<TransferWorkspace>* outHandle = nullptr) {
        if (mode_ == ArenaMode::kTransfer && hasOwner_ && owner_ == owner) {
            if (outHandle) *outHandle = {ArenaMode::kTransfer, generation_};
            return reinterpret_cast<TransferWorkspace*>(storage_);
        }
        release();
        auto* ws = new (storage_) TransferWorkspace();
        mode_ = ArenaMode::kTransfer;
        if (sizeof(*ws) > peakBytes_) peakBytes_ = sizeof(*ws);
        owner_ = owner;
        hasOwner_ = true;
        ++generation_;
        if (generation_ == 0u) ++generation_;
        if (outHandle) *outHandle = {ArenaMode::kTransfer, generation_};
        return ws;
    }

    template <typename T>
    bool isValid(ArenaHandle<T> handle) const {
        return handle.valid() && mode_ == handle.mode && generation_ == handle.generation;
    }

    ReaderWorkspace* resolve(ArenaHandle<ReaderWorkspace> handle) {
        return (handle.mode == ArenaMode::kReader && isValid(handle))
                   ? reinterpret_cast<ReaderWorkspace*>(storage_)
                   : nullptr;
    }
    const ReaderWorkspace* resolve(ArenaHandle<ReaderWorkspace> handle) const {
        return (handle.mode == ArenaMode::kReader && isValid(handle))
                   ? reinterpret_cast<const ReaderWorkspace*>(storage_)
                   : nullptr;
    }

    FilesWorkspace* resolve(ArenaHandle<FilesWorkspace> handle) {
        return (handle.mode == ArenaMode::kFiles && isValid(handle))
                   ? reinterpret_cast<FilesWorkspace*>(storage_)
                   : nullptr;
    }
    const FilesWorkspace* resolve(ArenaHandle<FilesWorkspace> handle) const {
        return (handle.mode == ArenaMode::kFiles && isValid(handle))
                   ? reinterpret_cast<const FilesWorkspace*>(storage_)
                   : nullptr;
    }

    TransferWorkspace* resolve(ArenaHandle<TransferWorkspace> handle) {
        return (handle.mode == ArenaMode::kTransfer && isValid(handle))
                   ? reinterpret_cast<TransferWorkspace*>(storage_)
                   : nullptr;
    }
    const TransferWorkspace* resolve(ArenaHandle<TransferWorkspace> handle) const {
        return (handle.mode == ArenaMode::kTransfer && isValid(handle))
                   ? reinterpret_cast<const TransferWorkspace*>(storage_)
                   : nullptr;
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

    // Release only if the caller still holds the active generation (prevents stale releases).
    template <typename T>
    bool release(ArenaHandle<T>& handle) {
        if (!isValid(handle)) {
            handle.reset();
            return false;
        }
        handle.reset();
        release();
        return true;
    }

    void release() {
        if (mode_ == ArenaMode::kNone) {
            hasOwner_ = false;
            return;
        }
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
#if defined(UNIT_TEST)
        // Poison freed storage in unit tests to catch any dangling-pointer reads immediately.
        std::memset(storage_, 0xDD, sizeof(storage_));
#endif
        mode_ = ArenaMode::kNone;
        owner_ = core::AppId::kLauncher;
        hasOwner_ = false;
        ++generation_;
        if (generation_ == 0u) ++generation_;
    }

private:
    alignas(std::max_align_t) uint8_t storage_[kStorageBytes];
    size_t peakBytes_ = 0u;
    uint32_t generation_;
    ArenaMode mode_;
    core::AppId owner_;
    bool hasOwner_;
};

}  // namespace runtime

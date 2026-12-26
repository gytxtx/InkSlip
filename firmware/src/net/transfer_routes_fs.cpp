#include "net/transfer_server_internal.h"

namespace net {

bool TransferServer::normalizeUserPathArg(const char* name, char* out, size_t cap, bool allowRoot) {
    if (!server_.hasArg(name)) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return false;
    }
    const String raw = server_.arg(name);
    if (!vfs::normalizePath(raw.c_str(), out, cap) ||
        (!allowRoot && !vfs::isUserVisiblePath(out)) ||
        (allowRoot && std::strcmp(out, "/") != 0 && !vfs::isUserVisiblePath(out))) {
        sendError(api::kErrForbiddenPath, api::kErrForbiddenPathStatus);
        return false;
    }
    return true;
}

void TransferServer::handleFsList() {
    if (!authorize(services::AuthLevel::kToken, false)) return;
    char path[vfs::MountTable::kMaxPathLen];
    if (!normalizeUserPathArg("path", path, sizeof(path), true)) return;
    runtime::TransferWorkspace* ws = rt_.arena().transfer();
    if (!ws || !rt_.vfs()) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    if (std::strcmp(path, "/") != 0) {
        const core::VfsStat st = rt_.vfs()->stat(path);
        if (!st.exists || !st.isDir) {
            sendError(api::kErrNotFound, api::kErrNotFoundStatus);
            return;
        }
    }
    vfs::FileBrowser browser(*rt_.vfs(), rt_.sdStorage());
    const size_t count = browser.list(path, ws->fileEntries, runtime::TransferWorkspace::kMaxFileEntries,
                                      nullptr, rt_.config().showSystemFilesEnabled);
    beginJson(200);
    JsonWriter w;
    w.begin(sink, &server_);
    w.objectStart();
    w.key(PGM_C(api::kModelFsListResponsePath));
    w.str(path);
    w.key(PGM_C(api::kModelFsListResponseEntries));
    w.arrayStart();
    for (size_t i = 0; i < count; ++i) {
        const core::VfsDirEntry& entry = ws->fileEntries[i];
        w.objectStart();
        w.key(PGM_C(api::kModelFsEntryName));
        w.str(entry.name);
        w.key(PGM_C(api::kModelFsEntrySize));
        w.u32(entry.size);
        w.key(PGM_C(api::kModelFsEntryIsDir));
        w.boolean(entry.isDir);
        w.objectEnd();
    }
    w.arrayEnd();
    w.objectEnd();
    endJson(w);
}

void TransferServer::handleFsDownload() {
    if (!authorize(services::AuthLevel::kToken, false)) return;
    char path[vfs::MountTable::kMaxPathLen];
    if (!normalizeUserPathArg("path", path, sizeof(path), false)) return;
    if (!rt_.vfs()) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    const core::VfsStat st = rt_.vfs()->stat(path);
    if (!st.exists || st.isDir) {
        sendError(api::kErrNotFound, api::kErrNotFoundStatus);
        return;
    }
    runtime::TransferWorkspace* ws = rt_.arena().transfer();
    if (!ws) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    server_.sendHeader(String(F("Cache-Control")), api::kHeaderCacheControl);
    server_.setContentLength(st.size);
    server_.send(200, String(F("application/octet-stream")), String());
    uint32_t offset = 0u;
    while (offset < st.size) {
        const size_t want = (st.size - offset) < sizeof(ws->ioBuf) ? st.size - offset : sizeof(ws->ioBuf);
        const size_t got = rt_.vfs()->readAt(path, offset, ws->ioBuf, want);
        if (got == 0u || got > want) {
            // Headers already advertised the full file. Signal a truncated response.
            server_.client().stop();
            return;
        }
        server_.sendContent(reinterpret_cast<const char*>(ws->ioBuf), got);
        offset += static_cast<uint32_t>(got);
        platform::yieldCpu();
    }
}

void TransferServer::handleFsUploadChunk() {
    HTTPUpload& upload = server_.upload();
    if (upload.status == UPLOAD_FILE_START) {
        if (uploadWriter_) uploadWriter_->abort();
        uploadFailed_ = false;
        uploadResponded_ = false;
        uploadAuthorized_ = authorize(services::AuthLevel::kToken, true);
        uploadWriter_ = nullptr;
        uploadPath_[0] = '\0';
        if (!uploadAuthorized_) {
            uploadFailed_ = true;
            return;
        }
        if (!normalizeUserPathArg("path", uploadPath_, sizeof(uploadPath_), false)) {
            uploadResponded_ = true;
            uploadFailed_ = true;
            return;
        }
        if (!rt_.vfs()) {
            uploadFailed_ = true;
            return;
        }
        uploadWriter_ = rt_.vfs()->openWriteStream(uploadPath_);
        if (!uploadWriter_) uploadFailed_ = true;
        return;
    }
    if (!uploadAuthorized_ || uploadFailed_ || !uploadWriter_) return;
    if (upload.status == UPLOAD_FILE_WRITE) {
        if (!uploadWriter_->write(upload.buf, upload.currentSize)) uploadFailed_ = true;
    } else if (upload.status == UPLOAD_FILE_END) {
        if (!uploadWriter_->commit()) uploadFailed_ = true;
        uploadWriter_ = nullptr;
    } else if (upload.status == UPLOAD_FILE_ABORTED) {
        uploadWriter_->abort();
        uploadWriter_ = nullptr;
        uploadFailed_ = true;
    }
}

void TransferServer::handleFsUploadRequest() {
    if (!uploadAuthorized_ || uploadResponded_) return;
    if (uploadWriter_) {
        uploadWriter_->abort();
        uploadWriter_ = nullptr;
        uploadFailed_ = true;
    }
    if (uploadFailed_) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    sendOk();
}

void TransferServer::handleFsMkdir() {
    if (!authorize(services::AuthLevel::kToken, true)) return;
    char path[vfs::MountTable::kMaxPathLen];
    if (!normalizeUserPathArg("path", path, sizeof(path), false) || !rt_.vfs()) return;
    vfs::FileBrowser browser(*rt_.vfs(), rt_.sdStorage());
    if (!browser.mkdir(path)) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    sendOk();
}

void TransferServer::handleFsMove() {
    if (!authorize(services::AuthLevel::kToken, true)) return;
    runtime::TransferWorkspace* ws = rt_.arena().transfer();
    if (!ws || !rt_.vfs()) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    static_assert(sizeof(ws->ioBuf) >= vfs::MountTable::kMaxPathLen * 4u);
    char* from = reinterpret_cast<char*>(ws->ioBuf);
    char* to = from + vfs::MountTable::kMaxPathLen;
    char* rawFrom = to + vfs::MountTable::kMaxPathLen;
    char* rawTo = rawFrom + vfs::MountTable::kMaxPathLen;
    String body = server_.arg(String(F("plain")));
    if (body.length() == 0u || body.length() > 360u ||
        !services::jsonFindString(body.c_str(), "from", rawFrom, vfs::MountTable::kMaxPathLen) ||
        !services::jsonFindString(body.c_str(), "to", rawTo, vfs::MountTable::kMaxPathLen)) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    const services::PolicyError policy =
        services::checkMove(rawFrom, rawTo, from, to, vfs::MountTable::kMaxPathLen);
    if (policy == services::PolicyError::kCrossMount) {
        sendError(api::kErrCrossMount, api::kErrCrossMountStatus);
        return;
    }
    if (policy == services::PolicyError::kForbiddenPath) {
        sendError(api::kErrForbiddenPath, api::kErrForbiddenPathStatus);
        return;
    }
    if (policy != services::PolicyError::kOk || !rt_.vfs()) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    vfs::FileBrowser browser(*rt_.vfs(), rt_.sdStorage());
    if (!browser.rename(from, to)) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    sendOk();
}

void TransferServer::handleFsDelete() {
    if (!authorize(services::AuthLevel::kToken, true)) return;
    if (server_.hasArg("soft") && server_.arg("soft") == "1") {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    char path[vfs::MountTable::kMaxPathLen];
    if (!normalizeUserPathArg("path", path, sizeof(path), false) || !rt_.vfs()) return;
    vfs::FileBrowser browser(*rt_.vfs(), rt_.sdStorage());
    if (!browser.remove(path)) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    sendOk();
}

bool TransferServer::loadBookState(const char* path, runtime::TransferWorkspace& ws) {
    if (!rt_.vfs() || !ws.bookStream.open(*rt_.vfs(), path)) return false;
    if (!reader::computeBookIdentity(ws.bookStream, path, ws.bookIdentity)) return false;
    char statePath[64];
    if (!vfs::bookStatePathByIdentity(ws.bookIdentity.contentKey(), ws.bookIdentity.fileSize,
                                     statePath, sizeof(statePath))) return false;
    vfs::VfsRecordStore store(*rt_.vfs(), statePath);
    return ws.bookState.load(store, ws.bookIdentity);
}

void TransferServer::handleBookStateGet() {
    if (!authorize(services::AuthLevel::kToken, false)) return;
    char path[vfs::MountTable::kMaxPathLen];
    if (!normalizeUserPathArg("path", path, sizeof(path), false) || !rt_.vfs()) return;
    const core::VfsStat st = rt_.vfs()->stat(path);
    if (!st.exists || st.isDir) {
        sendError(api::kErrNotFound, api::kErrNotFoundStatus);
        return;
    }
    runtime::TransferWorkspace* ws = rt_.arena().transfer();
    if (!ws || !loadBookState(path, *ws)) {
        sendError(api::kErrNotFound, api::kErrNotFoundStatus);
        return;
    }
    beginJson(200);
    JsonWriter w;
    w.begin(sink, &server_);
    w.objectStart();
    w.key(PGM_C(api::kModelBookStateResponsePath));
    w.str(path);
    w.key(PGM_C(api::kModelBookStateResponseFileSize));
    w.u32(ws->bookIdentity.fileSize);
    w.key(PGM_C(api::kModelBookStateResponseHasResume));
    w.boolean(ws->bookState.hasResume());
    w.key(PGM_C(api::kModelBookStateResponseResumeOffset));
    w.u32(ws->bookState.resumeOffset());
    w.key(PGM_C(api::kModelBookStateResponsePreference));
    w.u32(static_cast<uint32_t>(ws->bookState.preference()));
    w.key(PGM_C(api::kModelBookStateResponseBookmarks));
    w.arrayStart();
    for (uint8_t i = 0; i < ws->bookState.bookmarkCount(); ++i) w.u32(ws->bookState.bookmarkAt(i));
    w.arrayEnd();
    w.objectEnd();
    endJson(w);
}

void TransferServer::handleBookStateDelete() {
    if (!authorize(services::AuthLevel::kToken, true)) return;
    char path[vfs::MountTable::kMaxPathLen];
    if (!normalizeUserPathArg("path", path, sizeof(path), false) || !rt_.vfs()) return;
    reader::BookRepository repo(*rt_.vfs());
    if (!repo.deleteBookState(path)) {
        sendError(api::kErrNotFound, api::kErrNotFoundStatus);
        return;
    }
    sendOk();
}

}  // namespace net

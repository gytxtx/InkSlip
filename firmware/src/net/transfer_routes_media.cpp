#include "net/transfer_server_internal.h"
#include "net/weather_sync.h"

namespace net {

bool TransferServer::appendFonts(const char* dir, runtime::TransferWorkspace& ws, size_t& count) {
    if (!rt_.vfs() || count >= runtime::TransferWorkspace::kMaxFileEntries) return true;
    static_assert(sizeof(ws.ioBuf) >=
                  sizeof(core::VfsDirEntry) * runtime::TransferWorkspace::kMaxFileEntries +
                      vfs::MountTable::kMaxPathLen);
    auto* entries = reinterpret_cast<core::VfsDirEntry*>(ws.ioBuf);
    char* path = reinterpret_cast<char*>(ws.ioBuf + sizeof(core::VfsDirEntry) *
                                                        runtime::TransferWorkspace::kMaxFileEntries);
    const size_t n = rt_.vfs()->listDir(dir, entries,
                                         runtime::TransferWorkspace::kMaxFileEntries);
    for (size_t i = 0; i < n && count < runtime::TransferWorkspace::kMaxFileEntries; ++i) {
        if (entries[i].isDir || !vfs::hasExtensionIgnoreCase(entries[i].name, ".rfnt")) continue;
        if (!vfs::joinPath(dir, entries[i].name, path, vfs::MountTable::kMaxPathLen)) continue;
        const size_t pathLen = std::strlen(path);
        if (pathLen >= sizeof(ws.fileEntries[count].name)) continue;
        std::memcpy(ws.fileEntries[count].name, path, pathLen + 1u);
        ws.fileEntries[count].size = entries[i].size;
        ws.fileEntries[count].isDir = false;
        ++count;
    }
    return true;
}

void TransferServer::handleFontsList() {
    if (!authorize(services::AuthLevel::kToken, false)) return;
    runtime::TransferWorkspace* ws = rt_.arena().transfer();
    if (!ws || !rt_.vfs()) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    size_t count = 0u;
    appendFonts(vfs::kSystemFontsDir, *ws, count);
    appendFonts(vfs::kFontsDir, *ws, count);
    if (const core::ISdStorage* sd = rt_.sdStorage()) {
        const uint8_t total = sd->partitionCount();
        for (uint8_t i = 0u; i < total && count < runtime::TransferWorkspace::kMaxFileEntries; ++i) {
            core::PartitionInfo info{};
            if (!sd->partitionAt(i, info) || info.state != core::PartitionState::kMounted) continue;
            char dir[48]{};
            if (std::snprintf(dir, sizeof(dir), "%s/fonts", info.path) > 0) {
                appendFonts(dir, *ws, count);
            }
        }
    }
    beginJson(200);
    JsonWriter w;
    w.begin(sink, &server_);
    w.objectStart();
    w.key(PGM_C(api::kModelFontsListResponseActivePath));
    w.str(rt_.config().readingFontPath);
    w.key(PGM_C(api::kModelFontsListResponseActiveUiPath));
    w.str(rt_.config().uiFontPath);
    w.key(PGM_C(api::kModelFontsListResponseEntries));
    w.arrayStart();
    for (size_t i = 0; i < count; ++i) {
        const auto& entry = ws->fileEntries[i];
        w.objectStart();
        w.key(PGM_C(api::kModelFontEntryPath));
        w.str(entry.name);
        w.key(PGM_C(api::kModelFontEntrySize));
        w.u32(entry.size);
        const bool system = vfs::pathHasPrefix(entry.name, vfs::kSystemFontsDir);
        w.key(PGM_C(api::kModelFontEntrySystem));
        w.boolean(system);
        w.key(PGM_C(api::kModelFontEntryValid));
        w.boolean(services::ResourcePackageValidator::validateRfntFile(*rt_.vfs(), entry.name).ok());
        w.objectEnd();
    }
    w.arrayEnd();
    w.objectEnd();
    endJson(w);
}

void TransferServer::handleFontsSetActive() {
    if (!authorize(services::AuthLevel::kToken, true)) return;
    String body = server_.arg(String(F("plain")));
    char raw[vfs::MountTable::kMaxPathLen];
    char path[vfs::MountTable::kMaxPathLen];
    char target[12] = "reading";
    if (std::strstr(body.c_str(), "\"target\"") != nullptr &&
        !services::jsonFindString(body.c_str(), "target", target, sizeof(target))) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    const bool uiFont = std::strcmp(target, "ui") == 0;
    if (!uiFont && std::strcmp(target, "reading") != 0) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    if (body.length() == 0u || body.length() > 220u ||
        !services::jsonFindString(body.c_str(), "path", raw, sizeof(raw)) ||
        !vfs::normalizePath(raw, path, sizeof(path)) ||
        std::strlen(path) >= sizeof(rt_.config().readingFontPath) ||
        (!vfs::isUserVisiblePath(path) && !vfs::pathHasPrefix(path, vfs::kSystemFontsDir)) ||
        services::ResourcePackageValidator::validateRfntFile(*rt_.vfs(), path).ok() == false) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    char* targetPath = uiFont ? rt_.config().uiFontPath : rt_.config().readingFontPath;
    const size_t targetCap =
        uiFont ? sizeof(rt_.config().uiFontPath) : sizeof(rt_.config().readingFontPath);
    const size_t pathLen = std::strlen(path);
    if (pathLen >= targetCap) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    std::memcpy(targetPath, path, pathLen + 1u);
    if (!rt_.commands().push(core::Command::simple(core::CommandType::kSaveConfig))) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    sendOk();
}

void TransferServer::handleFontsInstallSystem() {
    if (!authorize(services::AuthLevel::kToken, true)) return;
    if (!rt_.vfs()) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    char sdFontPath[64]{};
    bool haveSdFont = false;
    if (const core::ISdStorage* sd = rt_.sdStorage()) {
        const uint8_t total = sd->partitionCount();
        for (uint8_t i = 0u; i < total; ++i) {
            core::PartitionInfo info{};
            if (!sd->partitionAt(i, info) || info.state != core::PartitionState::kMounted) continue;
            char candidate[64]{};
            if (std::snprintf(candidate, sizeof(candidate), "%s/fonts/fusion12.rfnt", info.path) > 0 &&
                rt_.vfs()->exists(candidate)) {
                std::snprintf(sdFontPath, sizeof(sdFontPath), "%s", candidate);
                haveSdFont = true;
                break;
            }
        }
    }
    const char* source = haveSdFont
                             ? sdFontPath
                             : (rt_.vfs()->exists(vfs::kFontsDefaultFont) ? vfs::kFontsDefaultFont
                                                                          : nullptr);
    runtime::TransferWorkspace* ws = rt_.arena().transfer();
    if (!source || !ws || !ws->bookStream.open(*rt_.vfs(), source)) {
        sendError(api::kErrNotFound, api::kErrNotFoundStatus);
        return;
    }
    core::IStreamWriter* writer = rt_.vfs()->openWriteStream(vfs::kSystemDefaultFontTmp);
    if (!writer) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    bool ok = true;
    uint32_t offset = 0u;
    while (offset < ws->bookStream.size()) {
        const size_t want = (ws->bookStream.size() - offset) < sizeof(ws->ioBuf)
                                ? ws->bookStream.size() - offset : sizeof(ws->ioBuf);
        const size_t got = ws->bookStream.readAt(offset, ws->ioBuf, want);
        if (got == 0u || got > want || !writer->write(ws->ioBuf, got)) { ok = false; break; }
        offset += static_cast<uint32_t>(got);
        platform::yieldCpu();
    }
    if (ok) ok = writer->commit(); else writer->abort();
    if (!ok || !services::ResourcePackageValidator::installValidatedFont(
                   *rt_.vfs(), vfs::kSystemDefaultFontTmp, vfs::kSystemDefaultFont).ok()) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    // Empty uiFontPath selects the system default, so a font installation must
    // reopen the permanent UI source to pick up the replaced file and clear stale caches.
    const char* activeUi = rt_.config().uiFontPath;
    if (activeUi[0] == '\0' || std::strcmp(activeUi, vfs::kSystemDefaultFont) == 0) {
        (void)rt_.reloadUiFont(true, true);
    }
    sendOk();
}

void TransferServer::handleWallpaperChunk() {
    HTTPUpload& upload = server_.upload();
    if (upload.status == UPLOAD_FILE_START) {
        if (wallpaperWriter_) wallpaperWriter_->abort();
        wallpaperAuthorized_ = authorize(services::AuthLevel::kToken, true);
        wallpaperFailed_ = !wallpaperAuthorized_;
        wallpaperBytes_ = 0u;
        wallpaperWriter_ = nullptr;
        if (!wallpaperFailed_ && rt_.vfs()) {
            wallpaperWriter_ = rt_.vfs()->openWriteStream(vfs::kWallpaperStatePath);
            if (!wallpaperWriter_) wallpaperFailed_ = true;
        } else {
            wallpaperFailed_ = true;
        }
        return;
    }
    if (!wallpaperAuthorized_ || wallpaperFailed_ || !wallpaperWriter_) return;
    if (upload.status == UPLOAD_FILE_WRITE) {
        if (upload.currentSize > kMaxWallpaperBytes - wallpaperBytes_ ||
            !wallpaperWriter_->write(upload.buf, upload.currentSize)) {
            wallpaperFailed_ = true;
        } else {
            wallpaperBytes_ += static_cast<uint32_t>(upload.currentSize);
        }
    } else if (upload.status == UPLOAD_FILE_END) {
        if (wallpaperBytes_ == 0u || !wallpaperWriter_->commit()) wallpaperFailed_ = true;
        wallpaperWriter_ = nullptr;
    } else if (upload.status == UPLOAD_FILE_ABORTED) {
        wallpaperWriter_->abort();
        wallpaperWriter_ = nullptr;
        wallpaperFailed_ = true;
    }
}

void TransferServer::handleWallpaperRequest() {
    if (!wallpaperAuthorized_) return;
    if (wallpaperWriter_) {
        wallpaperWriter_->abort();
        wallpaperWriter_ = nullptr;
        wallpaperFailed_ = true;
    }
    if (wallpaperFailed_) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    sendOk();
}

void TransferServer::handleWallpaperDelete() {
    if (!authorize(services::AuthLevel::kToken, true)) return;
    if (!rt_.vfs() || !rt_.vfs()->remove(vfs::kWallpaperStatePath)) {
        sendError(api::kErrNotFound, api::kErrNotFoundStatus);
        return;
    }
    sendOk();
}

void TransferServer::handleWeatherGet() {
    if (!authorize(services::AuthLevel::kToken, false)) return;
    const auto& st = rt_.state();
    const bool stale = st.timeValid && st.weather.isStale(st.utcSeconds);
    const bool indoorSupported = (st.boardCaps & core::kCapTempHumi) != 0u;
    const int16_t indoorTempTenths = static_cast<int16_t>(
        st.indoorTempC >= 0.0f ? (st.indoorTempC * 10.0f + 0.5f)
                               : (st.indoorTempC * 10.0f - 0.5f));
    const uint8_t indoorHumiPct = st.indoorHumiPct < 0.0f
                                      ? 0u
                                      : (st.indoorHumiPct > 100.0f
                                             ? 100u
                                             : static_cast<uint8_t>(st.indoorHumiPct + 0.5f));
    beginJson(200u);
    JsonWriter w;
    w.begin(sink, this);
    (void)services::writeWeatherStatusJson(st.weather, stale, indoorSupported, st.indoorValid,
                                           indoorTempTenths, indoorHumiPct, st.indoorRange,
                                           st.weatherSync, w);
    endJson(w);
}

void TransferServer::handleWeatherPut() {
    if (!authorize(services::AuthLevel::kToken, true)) return;
    if (!rt_.vfs()) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    String body = server_.arg(String(F("plain")));
    if (body.length() == 0u || body.length() > 900u) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    services::WeatherSnapshot snap;
    if (!services::parseWeatherJson(body.c_str(), rt_.state().utcSeconds, snap)) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    vfs::VfsRecordStore store(*rt_.vfs(), vfs::kWeatherStatePath);
    if (!services::WeatherStore::save(store, snap)) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    rt_.mutableState().weather = snap;
    rt_.notifyWeatherUpdated();
    sendOk();
}

void TransferServer::handleWeatherSync() {
    if (!authorize(services::AuthLevel::kToken, true)) return;
    requestWeatherSync(rt_, true, platform::millisNow());
    sendOk();
}

void TransferServer::handleMemoGet() {
    if (!authorize(services::AuthLevel::kToken, false)) return;
    if (!rt_.vfs()) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    services::MemoSlip slip;
    vfs::VfsRecordStore store(*rt_.vfs(), vfs::kMemoSlipStatePath);
    if (!services::MemoSlipStore::load(store, slip)) {
        sendError(api::kErrNotFound, api::kErrNotFoundStatus);
        return;
    }
    beginJson(200);
    JsonWriter w;
    w.begin(sink, &server_);
    (void)services::writeMemoSlipJson(slip, w);
    endJson(w);
}

void TransferServer::handleMemoPut() {
    if (!authorize(services::AuthLevel::kToken, true)) return;
    if (!rt_.vfs()) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    String body = server_.arg(String(F("plain")));
    if (body.length() == 0u || body.length() > 420u) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    services::MemoSlip slip;
    if (!services::parseMemoSlipJson(body.c_str(), slip)) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    vfs::VfsRecordStore store(*rt_.vfs(), vfs::kMemoSlipStatePath);
    if (!services::MemoSlipStore::save(store, slip)) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    sendOk();
}

void TransferServer::handleOtaChunk() {
    HTTPUpload& upload = server_.upload();
    if (upload.status == UPLOAD_FILE_START) {
        otaAuthorized_ = authorize(services::AuthLevel::kToken, true);
        otaFinished_ = false;
        otaFailed_ = !otaAuthorized_ || !platform::otaSupported() ||
                     !platform::otaBegin(upload.totalSize);
        otaBytes_ = 0u;
        if (otaFailed_ && otaAuthorized_ && platform::otaSupported()) platform::otaAbort();
        return;
    }
    if (!otaAuthorized_ || otaFailed_) return;
    if (upload.status == UPLOAD_FILE_WRITE) {
        const size_t written = platform::otaWrite(upload.buf, upload.currentSize);
        otaBytes_ += static_cast<uint32_t>(written);
        if (written != upload.currentSize) otaFailed_ = true;
    } else if (upload.status == UPLOAD_FILE_END) {
        if (otaBytes_ == 0u || !platform::otaEnd()) otaFailed_ = true;
        otaFinished_ = !otaFailed_;
    } else if (upload.status == UPLOAD_FILE_ABORTED) {
        platform::otaAbort();
        otaFailed_ = true;
    }
}

void TransferServer::handleOtaRequest() {
    if (!otaAuthorized_) return;
    if (otaFailed_ || !otaFinished_) {
        platform::otaAbort();
        if (platform::otaSupported()) sendError(api::kErrInternal, api::kErrInternalStatus);
        else sendError(api::kErrUnsupported, api::kErrUnsupportedStatus);
        otaAuthorized_ = false;
        return;
    }
    sendOk();
    otaAuthorized_ = false;
    otaFinished_ = false;
    (void)rt_.commands().push(core::Command::simple(core::CommandType::kReboot));
}

}  // namespace net

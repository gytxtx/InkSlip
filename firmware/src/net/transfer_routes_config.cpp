#include "net/transfer_server_internal.h"

namespace net {

void TransferServer::handleSystemInfo() {
    if (!authorize(services::AuthLevel::kToken, false)) return;
    const runtime::AppState& st = rt_.state();
    beginJson(200);
    JsonWriter w;
    w.begin(sink, &server_);
    w.objectStart();
    w.key(PGM_C(api::kModelSystemInfoApiVersion));
    w.u32(api::kApiVersion);
    w.key(PGM_C(api::kModelSystemInfoBoard));
    w.str(board::kBoardName);
    w.key(PGM_C(api::kModelSystemInfoCaps));
    w.u32(st.boardCaps);
    w.key(PGM_C(api::kModelSystemInfoWifiMode));
    PGM_P wifiMode = PSTR("off");
    switch (wifi_.mode()) {
        case WifiManager::Mode::kAp: wifiMode = PSTR("ap"); break;
        case WifiManager::Mode::kStaConnecting: wifiMode = PSTR("sta_connecting"); break;
        case WifiManager::Mode::kSta: wifiMode = PSTR("sta_connected"); break;
        case WifiManager::Mode::kOff: break;
    }
    char modeBuf[16];
    strncpy_P(modeBuf, wifiMode, sizeof(modeBuf) - 1u);
    modeBuf[sizeof(modeBuf) - 1u] = '\0';
    w.str(modeBuf);
    w.key(PGM_C(api::kModelSystemInfoTransferActive));
    w.boolean(st.transferActive);
    w.key(PGM_C(api::kModelSystemInfoSdMounted));
    w.boolean(st.sdMounted);
    w.key(PGM_C(api::kModelSystemInfoTimeValid));
    w.boolean(st.timeValid);
    w.key(PGM_C(api::kModelSystemInfoUtcSeconds));
    w.u32(st.timeValid ? services::systemUnixSeconds(st.utcSeconds) : 0u);
    w.key(PGM_C(api::kModelSystemInfoBatteryValid));
    w.boolean(st.batteryValid);
    w.key(PGM_C(api::kModelSystemInfoBatteryPct));
    w.u32(st.batteryPct);
    w.key(PGM_C(api::kModelSystemInfoFreeHeap));
    w.u32(platform::freeHeapBytes());
    w.key(PGM_C(api::kModelSystemInfoMaxFreeBlock));
    w.u32(platform::maxFreeBlockBytes());
    w.key(PGM_C(api::kModelSystemInfoUptimeMs));
    w.u32(platform::millisNow());
    if (core::ISdStorage* sd = rt_.sdStorage()) {
        sd->refreshStorageStats();
        w.key(PGM_C(api::kModelSystemInfoPartitions));
        w.arrayStart();
        const uint8_t total = sd->partitionCount();
        for (uint8_t i = 0u; i < total; ++i) {
            core::PartitionInfo info{};
            if (!sd->partitionAt(i, info)) continue;
            w.objectStart();
            w.key(PGM_C(api::kModelPartitionInfoNumber));
            w.u32(info.number);
            w.key(PGM_C(api::kModelPartitionInfoPath));
            w.str(info.path);
            w.key(PGM_C(api::kModelPartitionInfoLabel));
            w.str(info.label);
            w.key(PGM_C(api::kModelPartitionInfoState));
            PGM_P stateText = PSTR("mount_failed");
            switch (info.state) {
                case core::PartitionState::kMounted: stateText = PSTR("mounted"); break;
                case core::PartitionState::kUnsupportedFs: stateText = PSTR("unsupported_fs"); break;
                case core::PartitionState::kLimitExceeded: stateText = PSTR("limit_exceeded"); break;
                case core::PartitionState::kMountFailed:
                default: break;
            }
            char stateBuf[16];
            strncpy_P(stateBuf, stateText, sizeof(stateBuf) - 1u);
            stateBuf[sizeof(stateBuf) - 1u] = '\0';
            w.str(stateBuf);
            if (info.state == core::PartitionState::kMounted) {
                w.key(PGM_C(api::kModelPartitionInfoTotalBytes));
                w.u64(info.totalBytes);
                w.key(PGM_C(api::kModelPartitionInfoFreeBytes));
                w.u64(info.freeBytes);
            }
            w.objectEnd();
        }
        w.arrayEnd();
    }
    w.objectEnd();
    endJson(w);
}

void TransferServer::handleSystemTime() {
    if (!authorize(services::AuthLevel::kToken, true)) return;
    String body = server_.arg(String(F("plain")));
    uint32_t parsed;
    if (body.length() > 64u || !services::parseSystemTimeJson(body.c_str(), parsed)) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    syncAttempted_ = true;
    stopTimeSync();
    if (!rt_.syncUtcSeconds(parsed)) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    rt_.mutableState().timeValid = true;
    rt_.mutableState().utcSeconds = parsed;
    sendOk();
}

void TransferServer::handleSystemScreen() {
    if (!authorize(services::AuthLevel::kToken, false)) return;
    const uint8_t* data = nullptr;
    size_t bytes = 0u;
    uint16_t width = 0u, height = 0u;
    if (!rt_.screenSnapshot(data, bytes, width, height) || !data || bytes == 0u) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    char header[32];
    const int headerLen = std::snprintf(header, sizeof(header), "P4\n%u %u\n",
                                        static_cast<unsigned>(width), static_cast<unsigned>(height));
    if (headerLen <= 0 || static_cast<size_t>(headerLen) >= sizeof(header)) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    server_.sendHeader(String(F("Cache-Control")), api::kHeaderCacheControl);
    server_.setContentLength(static_cast<size_t>(headerLen) + bytes);
    server_.send(200, String(F("image/x-portable-bitmap")), String());
    server_.sendContent(header, static_cast<size_t>(headerLen));
    // Canvas stores 1 = white, 0 = black; PBM P4 requires 1 = black, 0 = white.
    uint8_t chunk[128];
    size_t offset = 0u;
    while (offset < bytes) {
        const size_t remaining = bytes - offset;
        const size_t count = remaining < sizeof(chunk) ? remaining : sizeof(chunk);
        for (size_t i = 0; i < count; ++i) {
            chunk[i] = static_cast<uint8_t>(data[offset + i] ^ 0xFFu);
        }
        server_.sendContent(reinterpret_cast<const char*>(chunk), count);
        offset += count;
    }
}

void TransferServer::handleSystemAction() {
    if (!authorize(services::AuthLevel::kToken, true)) return;
    String body = server_.arg(String(F("plain")));
    char action[24];
    if (body.length() == 0u || body.length() > 96u ||
        !services::jsonFindString(body.c_str(), "action", action, sizeof(action))) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    core::Command command{};
    if (strcmp_P(action, PSTR("sleep")) == 0) {
        command = core::Command::sleep(core::SleepReason::kManual);
    } else if (strcmp_P(action, PSTR("reboot")) == 0) {
        command = core::Command::simple(core::CommandType::kReboot);
    } else if (strcmp_P(action, PSTR("exitTransfer")) == 0) {
        command = core::Command::simple(core::CommandType::kExitTransfer);
    } else if (strcmp_P(action, PSTR("storageClear")) == 0) {
        command = core::Command::simple(core::CommandType::kStorageClear);
    } else {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    if (!rt_.commands().push(command)) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    sendOk();
}

void TransferServer::handleCacheClear() {
    if (!authorize(services::AuthLevel::kToken, true)) return;
    if (!rt_.commands().push(core::Command::simple(core::CommandType::kClearCache))) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    sendOk();
}

void TransferServer::handleConfigGet() {
    if (!authorize(services::AuthLevel::kToken, false)) return;
    beginJson(200);
    JsonWriter w;
    w.begin(sink, &server_);
    if (!services::writePublicConfigJson(rt_.config(), w)) {
        endJson(w);
        return;
    }
    endJson(w);
}

void TransferServer::handleConfigPatch() {
    if (!authorize(services::AuthLevel::kToken, true)) return;
    String body = server_.arg(String(F("plain")));
    if (body.length() == 0u || body.length() > 512u) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    services::Config scratch = rt_.config();
    if (!services::applyConfigPatchJson(body.c_str(), scratch)) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    const bool wifiChanged =
        std::strcmp(rt_.config().wifiSsid, scratch.wifiSsid) != 0 ||
        std::strcmp(rt_.config().wifiPassword, scratch.wifiPassword) != 0;
    if (wifiChanged) {
        const bool historyChanged =
            history_.syncWithConfig(scratch.wifiSsid, scratch.wifiPassword);
        if ((historyChanged || !historyPersisted_) && !saveWifiHistory()) {
            (void)reloadWifiHistory();
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
    }
    if (!rt_.commands().push(core::Command::simple(core::CommandType::kSaveConfig))) {
        if (wifiChanged) {
            (void)history_.syncWithConfig(rt_.config().wifiSsid, rt_.config().wifiPassword);
            (void)saveWifiHistory();
        }
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    rt_.config() = scratch;
    sendOk();
}

void TransferServer::handleConfigReset() {
    if (!authorize(services::AuthLevel::kToken, true)) return;
    services::Config scratch = rt_.config();
    services::ConfigStore::resetDefaults(scratch, true);
    const bool wifiChanged =
        std::strcmp(rt_.config().wifiSsid, scratch.wifiSsid) != 0 ||
        std::strcmp(rt_.config().wifiPassword, scratch.wifiPassword) != 0;
    if (wifiChanged) {
        const bool historyChanged =
            history_.syncWithConfig(scratch.wifiSsid, scratch.wifiPassword);
        if ((historyChanged || !historyPersisted_) && !saveWifiHistory()) {
            (void)reloadWifiHistory();
            sendError(api::kErrInternal, api::kErrInternalStatus);
            return;
        }
    }
    if (!rt_.commands().push(core::Command::simple(core::CommandType::kSaveConfig))) {
        if (wifiChanged) {
            (void)history_.syncWithConfig(rt_.config().wifiSsid, rt_.config().wifiPassword);
            (void)saveWifiHistory();
        }
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    rt_.config() = scratch;
    sendOk();
}

void TransferServer::loadWifiHistory() {
    history_.reset();
    historyPersisted_ = false;
    bool loaded = false;
    if (rt_.vfs()) {
        vfs::VfsRecordStore store(*rt_.vfs(), vfs::kWifiHistoryStatePath);
        loaded = services::WifiHistoryStore::load(store, history_);
    }
    const bool changed =
        history_.syncWithConfig(rt_.config().wifiSsid, rt_.config().wifiPassword);
    if (loaded && !changed) {
        historyPersisted_ = true;
    } else {
        historyPersisted_ = saveWifiHistory();
    }
}

bool TransferServer::reloadWifiHistory() {
    history_.reset();
    historyPersisted_ = false;
    if (!rt_.vfs()) return false;
    vfs::VfsRecordStore store(*rt_.vfs(), vfs::kWifiHistoryStatePath);
    historyPersisted_ = services::WifiHistoryStore::load(store, history_);
    return historyPersisted_;
}

bool TransferServer::saveWifiHistory() {
    if (!rt_.vfs()) return false;
    vfs::VfsRecordStore store(*rt_.vfs(), vfs::kWifiHistoryStatePath);
    const bool ok = services::WifiHistoryStore::save(store, history_);
    if (ok) historyPersisted_ = true;
    return ok;
}

void TransferServer::handleWifiScan() {
    if (!authorize(services::AuthLevel::kToken, false)) return;
    WifiManager::ScanNetwork networks[WifiManager::kMaxScanNetworks]{};
    const size_t count = wifi_.scan(networks, WifiManager::kMaxScanNetworks);
    beginJson(200);
    JsonWriter w;
    w.begin(sink, &server_);
    w.objectStart();
    w.key(PGM_C(api::kModelWifiScanResponseNetworks));
    w.arrayStart();
    for (size_t i = 0; i < count; ++i) {
        w.objectStart();
        w.key(PGM_C(api::kModelWifiNetworkSsid));
        w.str(networks[i].ssid);
        w.key(PGM_C(api::kModelWifiNetworkRssi));
        w.i32(networks[i].rssi);
        w.key(PGM_C(api::kModelWifiNetworkChannel));
        w.u32(networks[i].channel);
        w.key(PGM_C(api::kModelWifiNetworkEncrypted));
        w.boolean(networks[i].encrypted);
        w.objectEnd();
    }
    w.arrayEnd();
    w.objectEnd();
    endJson(w);
}

void TransferServer::handleWifiNetworks() {
    if (!authorize(services::AuthLevel::kToken, false)) return;
    beginJson(200);
    JsonWriter w;
    w.begin(sink, &server_);
    w.objectStart();
    w.key(PGM_C(api::kModelWifiSavedNetworksResponseMaxNetworks));
    w.u32(services::WifiHistory::kMaxSavedNetworks);
    w.key(PGM_C(api::kModelWifiSavedNetworksResponseNetworks));
    w.arrayStart();
    for (uint8_t i = 0u; i < history_.count && i < services::WifiHistory::kMaxSavedNetworks; ++i) {
        w.objectStart();
        w.key(PGM_C(api::kModelWifiSavedNetworkSsid));
        w.str(history_.entries[i].ssid);
        w.key(PGM_C(api::kModelWifiSavedNetworkActive));
        w.boolean(history_.activeIndex == i);
        w.objectEnd();
    }
    w.arrayEnd();
    w.objectEnd();
    endJson(w);
}

void TransferServer::handleWifiSetActive() {
    if (!authorize(services::AuthLevel::kToken, true)) return;
    String body = server_.arg(String(F("plain")));
    char raw[64]{};
    if (body.length() == 0u || body.length() > 160u ||
        !services::jsonFindString(body.c_str(), "ssid", raw, sizeof(raw)) ||
        !services::WifiHistory::validSsid(raw)) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    const int idx = history_.find(raw);
    if (idx < 0) {
        sendError(api::kErrNotFound, api::kErrNotFoundStatus);
        return;
    }
    const uint8_t oldActive = history_.activeIndex;
    history_.activeIndex = static_cast<uint8_t>(idx);
    if (!saveWifiHistory()) {
        history_.activeIndex = oldActive;
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    const services::WifiSavedNetwork* active = history_.active();
    if (!active) {
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    if (!rt_.commands().push(core::Command::simple(core::CommandType::kSaveConfig))) {
        history_.activeIndex = oldActive;
        (void)saveWifiHistory();
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    std::snprintf(rt_.config().wifiSsid, sizeof(rt_.config().wifiSsid), "%s", active->ssid);
    std::snprintf(rt_.config().wifiPassword, sizeof(rt_.config().wifiPassword), "%s", active->pass);
    sendOk();
}

void TransferServer::handleWifiForget() {
    if (!authorize(services::AuthLevel::kToken, true)) return;
    if (!server_.hasArg("ssid")) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    const String arg = server_.arg(String(F("ssid")));
    char ssid[33]{};
    if (arg.length() == 0u || arg.length() >= sizeof(ssid)) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    std::memcpy(ssid, arg.c_str(), arg.length());
    ssid[arg.length()] = '\0';
    if (!services::WifiHistory::validSsid(ssid)) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    const int idx = history_.find(ssid);
    if (idx < 0) {
        sendError(api::kErrNotFound, api::kErrNotFoundStatus);
        return;
    }
    const uint8_t pos = static_cast<uint8_t>(idx);
    const uint8_t oldActive = history_.activeIndex;
    const bool wasActive = oldActive == pos;
    const services::WifiSavedNetwork removed = history_.entries[pos];
    if (!history_.forget(ssid)) {
        sendError(api::kErrBadRequest, api::kErrBadRequestStatus);
        return;
    }
    if (!saveWifiHistory()) {
        (void)reloadWifiHistory();
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    if (wasActive &&
        !rt_.commands().push(core::Command::simple(core::CommandType::kSaveConfig))) {
        if (history_.count < services::WifiHistory::kMaxSavedNetworks) {
            for (uint8_t i = history_.count; i > pos; --i) {
                history_.entries[i] = history_.entries[i - 1u];
            }
            history_.entries[pos] = removed;
            ++history_.count;
            history_.activeIndex = oldActive;
            (void)saveWifiHistory();
        }
        sendError(api::kErrInternal, api::kErrInternalStatus);
        return;
    }
    if (wasActive) {
        rt_.config().wifiSsid[0] = '\0';
        rt_.config().wifiPassword[0] = '\0';
    }
    sendOk();
}

}  // namespace net

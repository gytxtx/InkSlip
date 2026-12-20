#include "config_store.h"
#include "telemetry.h"

#include <cstddef>
#include <cstring>

namespace services {

uint32_t ConfigStore::computeChecksum(const ReaderConfig& cfg) {
    return hal::checksum32(reinterpret_cast<const uint8_t*>(&cfg), offsetof(ReaderConfig, checksum));
}

bool ConfigStore::validate(const ReaderConfig& cfg) {
    if (std::memcmp(cfg.magic, "RCFG", 4) != 0) return false;
    if (cfg.version != ReaderConfig::kCurrentVersion) return false;
    if (!telemetry::validOffset(cfg.utcOffsetMinutes) ||
        cfg.fullCleanEveryPages < 1 || cfg.fullCleanEveryPages > 50 ||
        cfg.autoSleepMinutes > 120 || cfg.rightHold2sAction > 2 ||
        cfg.batteryCalMv < -200 || cfg.batteryCalMv > 200 ||
        cfg.rtcChipType > 1 || cfg.lastBookFromSd > 1 ||
        (cfg.rightKeyPin != 0 && cfg.rightKeyPin != 3 && cfg.rightKeyPin != 5) ||
        cfg.fontPixelSize < 12 || cfg.fontPixelSize > 24) return false;
    if (!std::memchr(cfg.lastBookPath, 0, sizeof(cfg.lastBookPath)) ||
        !std::memchr(cfg.activeFontPath, 0, sizeof(cfg.activeFontPath)) ||
        !std::memchr(cfg.wifiSsid, 0, sizeof(cfg.wifiSsid)) ||
        !std::memchr(cfg.wifiPass, 0, sizeof(cfg.wifiPass)) ||
        !std::memchr(cfg.ntpServer, 0, sizeof(cfg.ntpServer)) ||
        !std::memchr(cfg.locale, 0, sizeof(cfg.locale)) ||
        cfg.locale[0] == '\0') return false;
    for (size_t i = 0; cfg.ntpServer[i] != '\0'; ++i) {
        const unsigned char c = static_cast<unsigned char>(cfg.ntpServer[i]);
        if (c <= 0x20u || c >= 0x7Fu) return false;
    }
    for (size_t i = 0; cfg.locale[i] != '\0'; ++i) {
        const unsigned char c = static_cast<unsigned char>(cfg.locale[i]);
        const bool okChar = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                            (c >= '0' && c <= '9') || c == '-';
        if (!okChar) return false;
    }
    if (cfg.checksum != computeChecksum(cfg)) return false;
    return true;
}

bool ConfigStore::load(const hal::IIndexStore& store, ReaderConfig& out) {
    out = ReaderConfig{};
    ReaderConfig tmp{};
    constexpr size_t v1Prefix = offsetof(ReaderConfig, utcOffsetMinutes);
    constexpr size_t v2Prefix = offsetof(ReaderConfig, ntpServer);
    constexpr size_t v3Prefix = offsetof(ReaderConfig, locale);
    uint8_t* bytes = reinterpret_cast<uint8_t*>(&tmp);
    auto decode = [&](size_t n) {
        if (n == v1Prefix + 4 && tmp.version == 1) {
            uint32_t stored;
            std::memcpy(&stored, bytes + v1Prefix, sizeof(stored));
            if (stored != hal::checksum32(bytes, v1Prefix)) return false;
            tmp.version = ReaderConfig::kCurrentVersion;
            tmp.utcOffsetMinutes = 480;  // Legacy firmware displayed China local time.
            std::memset(tmp.ntpServer, 0, sizeof(tmp.ntpServer));
            tmp.setLocale((tmp.flags & ReaderConfig::kLangMask) ? "en" : "zh-CN");
            tmp.checksum = computeChecksum(tmp);
        } else if (n == v2Prefix + 4 && tmp.version == 2) {
            uint32_t stored;
            std::memcpy(&stored, bytes + v2Prefix, sizeof(stored));
            if (stored != hal::checksum32(bytes, v2Prefix)) return false;
            tmp.version = ReaderConfig::kCurrentVersion;
            std::memset(tmp.ntpServer, 0, sizeof(tmp.ntpServer));
            tmp.setLocale((tmp.flags & ReaderConfig::kLangMask) ? "en" : "zh-CN");
            tmp.checksum = computeChecksum(tmp);
        } else if (n == v3Prefix + 4 && tmp.version == 3) {
            uint32_t stored;
            std::memcpy(&stored, bytes + v3Prefix, sizeof(stored));
            if (stored != hal::checksum32(bytes, v3Prefix)) return false;
            tmp.version = ReaderConfig::kCurrentVersion;
            tmp.setLocale((tmp.flags & ReaderConfig::kLangMask) ? "en" : "zh-CN");
            tmp.checksum = computeChecksum(tmp);
        } else if (n != sizeof(tmp)) return false;
        return validate(tmp);
    };
    if (!decode(store.readAt(0, bytes, sizeof(tmp))) &&
        !decode(store.previous(bytes, sizeof(tmp)))) return false;
    out = tmp;
    return true;
}

bool ConfigStore::save(hal::IIndexStore& store, ReaderConfig cfg) {
    std::memcpy(cfg.magic, "RCFG", 4);
    cfg.version = ReaderConfig::kCurrentVersion;
    cfg.checksum = computeChecksum(cfg);
    return validate(cfg) && store.replace(reinterpret_cast<const uint8_t*>(&cfg), sizeof(cfg));
}

void ConfigStore::resetDefaults(ReaderConfig& cfg, bool keepNetworkAndBook) {
    ReaderConfig fresh{};
    if (keepNetworkAndBook) {
        fresh.lastBookOffset = cfg.lastBookOffset;
        fresh.lastBookFromSd = cfg.lastBookFromSd;
        std::memcpy(fresh.lastBookPath, cfg.lastBookPath, sizeof(fresh.lastBookPath));
        std::memcpy(fresh.wifiSsid, cfg.wifiSsid, sizeof(fresh.wifiSsid));
        std::memcpy(fresh.wifiPass, cfg.wifiPass, sizeof(fresh.wifiPass));
        std::memcpy(fresh.ntpServer, cfg.ntpServer, sizeof(fresh.ntpServer));
        fresh.setLocale(cfg.localeCode());
    }
    cfg = fresh;
}

}  // namespace services

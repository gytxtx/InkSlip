#include "weather_cache.h"

#include <cstddef>
#include <cstdio>
#include <cstring>

namespace services {

uint32_t WeatherStore::computeChecksum(const WeatherSnapshot& snap) {
    return hal::checksum32(&snap, offsetof(WeatherSnapshot, checksum));
}

bool WeatherStore::validate(const WeatherSnapshot& snap) {
    if (std::memcmp(snap.magic, "RWTH", 4) != 0) return false;
    if (snap.version != WeatherSnapshot::kVersion) return false;
    if (snap.forecastCount > 3u) return false;
    if (snap.humidityPct > 100u && snap.humidityPct != 0xFFu) return false;
    if (snap.tempTenths != WeatherSnapshot::kTempUnset &&
        (snap.tempTenths < -600 || snap.tempTenths > 700)) {
        return false;
    }
    if (!std::memchr(snap.city, 0, sizeof(snap.city)) ||
        !std::memchr(snap.condition, 0, sizeof(snap.condition))) {
        return false;
    }
    for (uint8_t i = 0; i < snap.forecastCount; ++i) {
        if (!std::memchr(snap.days[i].label, 0, sizeof(snap.days[i].label)) ||
            !std::memchr(snap.days[i].cond, 0, sizeof(snap.days[i].cond))) {
            return false;
        }
    }
    if (snap.condCode >= static_cast<uint8_t>(WeatherCondCode::kCount)) return false;
    for (uint8_t i = 0; i < 3u; ++i) {
        if (snap.dayCondCodes[i] >= static_cast<uint8_t>(WeatherCondCode::kCount)) return false;
        if (snap.dayLabelSlots[i] >= static_cast<uint8_t>(WeatherDaySlot::kCount)) return false;
    }
    return snap.checksum == computeChecksum(snap);
}

bool WeatherStore::load(const hal::IIndexStore& store, WeatherSnapshot& out) {
    WeatherSnapshot tmp{};
    constexpr size_t v1Prefix = offsetof(WeatherSnapshot, condCode);
    auto* bytes = reinterpret_cast<uint8_t*>(&tmp);
    auto decode = [&](size_t n) {
        if (n == v1Prefix + 4 && tmp.version == 1u) {
            uint32_t stored = 0;
            std::memcpy(&stored, bytes + v1Prefix, sizeof(stored));
            if (stored != hal::checksum32(bytes, v1Prefix)) return false;
            tmp.version = WeatherSnapshot::kVersion;
            tmp.condCode = 0u;
            std::memset(tmp.dayCondCodes, 0, sizeof(tmp.dayCondCodes));
            std::memset(tmp.dayLabelSlots, 0, sizeof(tmp.dayLabelSlots));
            tmp.checksum = computeChecksum(tmp);
            return validate(tmp);
        }
        return n == sizeof(tmp) && validate(tmp);
    };
    if (!decode(store.readAt(0, bytes, sizeof(tmp))) &&
        !decode(store.previous(bytes, sizeof(tmp)))) {
        out = WeatherSnapshot{};
        return false;
    }
    out = tmp;
    return true;
}

bool WeatherStore::save(hal::IIndexStore& store, WeatherSnapshot snap) {
    std::memcpy(snap.magic, "RWTH", 4);
    snap.version = WeatherSnapshot::kVersion;
    snap.city[sizeof(snap.city) - 1] = '\0';
    snap.condition[sizeof(snap.condition) - 1] = '\0';
    if (snap.forecastCount > 3u) snap.forecastCount = 3u;
    for (uint8_t i = 0; i < snap.forecastCount; ++i) {
        snap.days[i].label[sizeof(snap.days[i].label) - 1] = '\0';
        snap.days[i].cond[sizeof(snap.days[i].cond) - 1] = '\0';
    }
    snap.checksum = computeChecksum(snap);
    return validate(snap) && store.replace(reinterpret_cast<const uint8_t*>(&snap), sizeof(snap));
}

void WeatherStore::formatSummary(const WeatherSnapshot& snap, char* out, size_t cap,
                                 bool stale, const char* condOverride) {
    if (!out || cap == 0) return;
    if (!snap.hasData()) {
        std::snprintf(out, cap, "--");
        return;
    }
    const char* cond = (condOverride && condOverride[0] != '\0') ? condOverride : snap.condition;
    const int whole = (snap.tempTenths >= 0) ? ((snap.tempTenths + 5) / 10)
                                             : ((snap.tempTenths - 5) / 10);
    std::snprintf(out, cap, "%s %dC%s", cond, whole, stale ? "!" : "");
}

void WeatherStore::formatDetail(const WeatherSnapshot& snap, char* out, size_t cap,
                                bool stale, const char* condOverride) {
    if (!out || cap == 0) return;
    if (!snap.hasData()) {
        std::snprintf(out, cap, "--");
        return;
    }
    const char* cond = (condOverride && condOverride[0] != '\0') ? condOverride : snap.condition;
    const int tWhole = (snap.tempTenths >= 0) ? ((snap.tempTenths + 5) / 10)
                                              : ((snap.tempTenths - 5) / 10);
    if (snap.minTenths != WeatherSnapshot::kTempUnset &&
        snap.maxTenths != WeatherSnapshot::kTempUnset) {
        const int lo = (snap.minTenths >= 0) ? ((snap.minTenths + 5) / 10)
                                             : ((snap.minTenths - 5) / 10);
        const int hi = (snap.maxTenths >= 0) ? ((snap.maxTenths + 5) / 10)
                                             : ((snap.maxTenths - 5) / 10);
        if (snap.city[0]) {
            std::snprintf(out, cap, "%s %s %dC (%d~%dC)%s",
                          snap.city, cond, tWhole, lo, hi, stale ? " *" : "");
        } else {
            std::snprintf(out, cap, "%s %dC (%d~%dC)%s",
                          cond, tWhole, lo, hi, stale ? " *" : "");
        }
    } else if (snap.city[0]) {
        std::snprintf(out, cap, "%s %s %dC%s",
                      snap.city, cond, tWhole, stale ? " *" : "");
    } else {
        std::snprintf(out, cap, "%s %dC%s", cond, tWhole, stale ? " *" : "");
    }
}

}  // namespace services

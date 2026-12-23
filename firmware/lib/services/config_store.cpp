#include "config_store.h"
#include "fhs_paths.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace services {

namespace {

inline void fnv1aUpdate(uint32_t& hash, const uint8_t* data, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        hash ^= data[i];
        hash *= 16777619u;
    }
}

inline void fnv1aUpdateStr(uint32_t& hash, const char* s) {
    fnv1aUpdate(hash, reinterpret_cast<const uint8_t*>(s), std::strlen(s));
}

bool loadSingleFile(const vfs::MountTable& vfs, const char* path, Config* out, uint32_t* checksum = nullptr) {
    const core::VfsStat st = vfs.stat(path);
    if (!st.exists || st.isDir || st.size == 0u) return false;

    if (out) configInitDefaults(*out, false);

    // Stack-safe streaming parser: 128 B chunk buffer + 160 B line buffer (<= 288 B total).
    // Larger chunks halve LittleFS open/seek/read cycles compared with 64 B reads.
    uint8_t chunk[128];
    char line[160];
    size_t lineLen = 0;
    bool lineOverflow = false;
    bool sawVersion = false;
    bool sawCrc = false;
    uint32_t expectedCrc = 0;
    uint32_t computedCrc = 2166136261u;

    auto processLine = [&]() -> bool {
        if (lineOverflow || sawCrc) return false;
        while (lineLen > 0u && (line[lineLen - 1u] == '\r' || line[lineLen - 1u] == '\n')) {
            --lineLen;
        }
        line[lineLen] = '\0';
        if (lineLen == 0u) return true;

        if (std::strncmp(line, "# version=", 10) == 0) {
            char* end = nullptr;
            const unsigned long ver = std::strtoul(line + 10, &end, 10);
            // v2..v4 -> v5 migration: defaults fill new fields, legacy keys map to renamed fields.
            if (sawVersion || *end ||
                (ver < 2u || ver > kConfigSchemaVersion)) return false;
            sawVersion = true;
            fnv1aUpdateStr(computedCrc, line);
            const uint8_t nl = '\n';
            fnv1aUpdate(computedCrc, &nl, 1u);
            return true;
        }
        if (std::strncmp(line, "# crc=", 6) == 0) {
            char* end = nullptr;
            const unsigned long crc = std::strtoul(line + 6, &end, 16);
            if (std::strlen(line + 6) != 8u || !end || end == line + 6 || *end != '\0') return false;
            expectedCrc = static_cast<uint32_t>(crc);
            sawCrc = true;
            return true;
        }
        if (line[0] == '#') {
            return true;
        }

        // Data line contributes to running CRC before parsing.
        fnv1aUpdateStr(computedCrc, line);
        const uint8_t nl = '\n';
        fnv1aUpdate(computedCrc, &nl, 1u);

        char* eq = std::strchr(line, '=');
        if (!eq || eq == line) return true;  // Ignore malformed non-key line gracefully
        *eq = '\0';
        const char* key = line;
        const char* val = eq + 1;
        size_t idx = findConfigField(key);
        if (idx >= configFieldCount()) idx = findLegacyConfigField(key);
        if (out && idx < configFieldCount()) {
            if (!configParseField(*out, idx, val)) return false;
        }
        return true;
    };

    uint32_t offset = 0;
    while (offset < st.size) {
        const size_t got = vfs.readAt(path, offset, chunk, sizeof(chunk));
        if (got == 0u) return false;
        offset += static_cast<uint32_t>(got);

        for (size_t i = 0; i < got; ++i) {
            const char ch = static_cast<char>(chunk[i]);
            if (ch == '\0') return false;
            if (ch == '\n') {
                if (!processLine()) return false;
                lineLen = 0;
                lineOverflow = false;
            } else if (lineLen + 1u < sizeof(line)) {
                line[lineLen++] = ch;
            } else {
                lineOverflow = true;
            }
        }
    }

    if (lineLen > 0u) {
        if (!processLine()) return false;
    }

    if (checksum) *checksum = computedCrc;
    return sawVersion && sawCrc && (computedCrc == expectedCrc);
}

bool writeText(core::IStreamWriter* w, uint32_t* crc, const char* s) {
    const size_t len = std::strlen(s);
    if (len == 0u) return true;
    const auto* bytes = reinterpret_cast<const uint8_t*>(s);
    if (!w->write(bytes, len)) return false;
    if (crc) fnv1aUpdate(*crc, bytes, len);
    return true;
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
bool writeTempConfig(vfs::MountTable& vfs, const char* tmpPath, const Config& cfg, uint32_t& outCrc) {
    core::IStreamWriter* writer = vfs.openWriteStream(tmpPath);
    if (!writer) return false;

    uint32_t crc = 2166136261u;
    // Single reusable 144 B line/value buffer keeps ESP8266 stack usage tiny (ADR-0011).
    char buf[144];
    std::snprintf(buf, sizeof(buf), "# version=%u\n", static_cast<unsigned>(kConfigSchemaVersion));
    if (!writeText(writer, &crc, buf)) {
        writer->abort();
        return false;
    }

    const size_t count = configFieldCount();
    for (size_t i = 0; i < count; ++i) {
        const ConfigFieldMeta meta = configFieldAt(i);
        if (!configFormatField(cfg, i, buf, sizeof(buf))) {
            writer->abort();
            return false;
        }
        if (!writeText(writer, &crc, meta.id) ||
            !writeText(writer, &crc, "=") ||
            !writeText(writer, &crc, buf) ||
            !writeText(writer, &crc, "\n")) {
            writer->abort();
            return false;
        }
    }

    std::snprintf(buf, sizeof(buf), "# crc=%08lx\n", static_cast<unsigned long>(crc));
    if (!writeText(writer, nullptr, buf) || !writer->commit()) {
        writer->abort();
        return false;
    }
    outCrc = crc;
    return true;
}

}  // namespace

bool ConfigStore::load(const vfs::MountTable& vfs, Config& out) {
    if (loadSingleFile(vfs, vfs::kConfigPath, &out)) {
        return true;
    }
    if (loadSingleFile(vfs, vfs::kConfigBackupPath, &out)) {
        return true;
    }
    configInitDefaults(out, false);
    return false;
}

bool ConfigStore::save(vfs::MountTable& vfs, const Config& cfg) {
    uint32_t crc = 0;
    if (!writeTempConfig(vfs, vfs::kConfigTmpPath, cfg, crc)) {
        return false;
    }

    // Check the closed file before touching either durable copy. Never rotate
    // a corrupt primary over the last valid backup. LittleFS rename replaces atomically.
    Config checked{};
    uint32_t stored = 0;
    if (!loadSingleFile(vfs, vfs::kConfigTmpPath, &checked, &stored) || stored != crc ||
        (loadSingleFile(vfs, vfs::kConfigPath, &checked) &&
         !vfs.rename(vfs::kConfigPath, vfs::kConfigBackupPath))) {
        vfs.remove(vfs::kConfigTmpPath);
        return false;
    }
    if (!vfs.rename(vfs::kConfigTmpPath, vfs::kConfigPath)) {
        vfs.remove(vfs::kConfigTmpPath);
        return false;
    }
    return true;
}

}  // namespace services

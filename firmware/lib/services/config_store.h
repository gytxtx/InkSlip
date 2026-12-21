#pragma once

#include "config_generated.h"
#include "mount_table.h"

namespace services {

// Streaming line-by-line configuration persistence over /etc/config.cfg (+ .bak fallback).
// Keeps all stack buffers <= 160 B for ESP8266 4 KB stack safety (ADR-0011).
class ConfigStore {
public:
    // Load from primary (/etc/config.cfg) with automatic fallback to /etc/config.cfg.bak.
    // Populates schema defaults first so missing optional keys get deterministic defaults.
    // Returns true if either primary or backup validated (matching version and CRC).
    static bool load(const vfs::MountTable& vfs, Config& out);

    // Stream-write to /etc/config.cfg.tmp, rotate primary -> .bak, and rename .tmp -> primary.
    static bool save(vfs::MountTable& vfs, const Config& cfg);

    static void resetDefaults(Config& cfg, bool preserveNetworkAndBook = true) {
        configInitDefaults(cfg, preserveNetworkAndBook);
    }
};

}  // namespace services

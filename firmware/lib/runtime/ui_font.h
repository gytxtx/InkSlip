#pragma once

#include <cstdint>

#include "mount_table.h"
#include "stream_rfnt_font.h"

namespace runtime {

// Permanent, mode-independent UI External Font source. ReaderWorkspace owns the separate
// Reading External Font, so at most two font streams are open at once (ADR-0024).
// The smaller 8-slot LRU cache keeps the ESP8266 static RAM ceiling intact.
struct UiFontWorkspace {
    static constexpr uint16_t kCacheSlots = 8u;
    static constexpr size_t kMaxGlyphBytes = 72u;

    gfx::BasicStreamRfntFont<kCacheSlots, kMaxGlyphBytes> font{};
    vfs::VfsReadStream stream{};
    uint32_t pathHash = 0u;
    bool attempted = false;
};

}  // namespace runtime

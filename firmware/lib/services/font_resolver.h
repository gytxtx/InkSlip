#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace services {

// Replace or insert a numeric pixel-size suffix before the file extension.
// Example: "/fonts/song16.rfnt" + 18 -> "/fonts/song18.rfnt".
inline bool buildSizedFontPath(const char* basePath, uint8_t targetPx, char* out, size_t cap) {
    if (!basePath || basePath[0] == '\0' || targetPx == 0 || cap < 16) return false;
    const char* dot = std::strrchr(basePath, '.');
    if (!dot || dot <= basePath) return false;
    const char* end = dot;
    while (end > basePath && end[-1] >= '0' && end[-1] <= '9') {
        --end;
    }
    const size_t prefixLen = static_cast<size_t>(end - basePath);
    if (prefixLen == 0 || prefixLen + 10 >= cap) return false;
    std::snprintf(out, cap, "%.*s%u%s",
                  static_cast<int>(prefixLen), basePath,
                  static_cast<unsigned>(targetPx), dot);
    return true;
}

// Produce deduplicated .rfnt candidate paths in priority order:
//   1) Same family at native targetPx (e.g. /fonts/kai18.rfnt)
//   2) Default SimSun at native targetPx (/fonts/song18.rfnt)
//   3) Configured activeFontPath as-is (scaled if needed)
//   4) Default /fonts/song16.rfnt fallback
inline uint8_t resolveFontCandidates(const char* activeFontPath, uint8_t requestedPx,
                                     char (&out)[4][64], uint8_t& sanitizedPx) {
    sanitizedPx = (requestedPx >= 12u && requestedPx <= 24u) ? requestedPx : 16u;
    const char* basePath = (activeFontPath && activeFontPath[0] != '\0')
                               ? activeFontPath
                               : "/fonts/song16.rfnt";

    uint8_t count = 0;
    auto pushUnique = [&](const char* path) {
        if (!path || path[0] == '\0' || count >= 4u) return;
        if (std::strlen(path) >= 64u) return;
        for (uint8_t i = 0; i < count; ++i) {
            if (std::strcmp(out[i], path) == 0) return;
        }
        std::snprintf(out[count++], 64u, "%s", path);
    };

    char sized[64]{};
    if (buildSizedFontPath(basePath, sanitizedPx, sized, sizeof(sized))) {
        pushUnique(sized);
    }
    char defaultSized[32]{};
    std::snprintf(defaultSized, sizeof(defaultSized), "/fonts/song%u.rfnt",
                  static_cast<unsigned>(sanitizedPx));
    pushUnique(defaultSized);
    pushUnique(basePath);
    pushUnique("/fonts/song16.rfnt");
    return count;
}

}  // namespace services

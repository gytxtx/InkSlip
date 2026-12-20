#pragma once
#include <cstdint>
#include <cstring>
#include <cstdio>
#include "config_store.h"

namespace ui {

constexpr uint16_t kLibraryCount = 4;
inline const char* const kLibraryTitles[kLibraryCount] = {
    "Three-Body Problem.txt",
    "Dune (UTF-8).txt",
    "Notes_ESP8266.txt",
    "Walden.txt",
};
inline const char* const kLibraryMeta[kLibraryCount] = {"42%", "12%", "88%", nullptr};

constexpr int16_t kListTopY = 24;
constexpr int16_t kListRowH = 22;
constexpr int16_t kListRowStep = 24;
constexpr uint16_t kListPageRows = 4;
constexpr uint16_t kListPageRowsPortrait = 10;
inline const char* baseFileName(const char* path) {
    if (!path || path[0] == '\0') return "builtin";
    const char* slash = std::strrchr(path, '/');
    return (slash && slash[1] != '\0') ? (slash + 1) : path;
}

inline uint8_t sanitizeFontSize(uint8_t raw) {
    for (uint16_t p : services::kReaderFontSizes) {
        if (raw == p) return raw;
    }
    return 12u;
}

inline void formatZone(char* out, size_t size, int minutes) {
    const unsigned magnitude = minutes < 0 ? -minutes : minutes;
    std::snprintf(out, size, "UTC%c%02u:%02u", minutes < 0 ? '-' : '+',
                  magnitude / 60, magnitude % 60);
}

// Advance a circular paged-list focus index safely, returning true if the visible page changed.
inline bool stepPagedFocus(uint16_t& focus, uint16_t total, uint16_t pageRows, bool forward,
                           uint16_t& outPrev) {
    outPrev = (total > 0u) ? static_cast<uint16_t>(focus % total) : 0u;
    if (total == 0u) {
        focus = 0u;
        return false;
    }
    focus = forward ? static_cast<uint16_t>((outPrev + 1u) % total)
                    : static_cast<uint16_t>((outPrev + total - 1u) % total);
    return (outPrev / pageRows) != (focus / pageRows);
}

}  // namespace ui

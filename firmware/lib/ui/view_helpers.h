#pragma once
#include <cstdint>
#include <cstring>
#include <cstdio>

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
constexpr uint8_t kListMaxFontPx = 16u;

inline uint8_t listRowTargetFontPx(uint8_t nativePx) {
    return (nativePx > kListMaxFontPx) ? kListMaxFontPx : 0u;
}

inline const char* baseFileName(const char* path) {
    if (!path || path[0] == '\0') return "builtin";
    const char* slash = std::strrchr(path, '/');
    return (slash && slash[1] != '\0') ? (slash + 1) : path;
}

constexpr uint16_t kFontSizePresets[] = {12, 14, 16, 18, 20, 24};
inline uint8_t sanitizeFontSize(uint8_t raw) {
    for (uint16_t p : kFontSizePresets) {
        if (raw == p) return raw;
    }
    return 16u;
}

inline void formatZone(char* out, size_t size, int minutes) {
    const unsigned magnitude = minutes < 0 ? -minutes : minutes;
    std::snprintf(out, size, "UTC%c%02u:%02u", minutes < 0 ? '-' : '+',
                  magnitude / 60, magnitude % 60);
}

}  // namespace ui

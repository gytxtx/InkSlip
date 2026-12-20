#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include "stream_if.h"

namespace services {

inline constexpr uint16_t kReaderFontSizes[] = {12, 14, 16, 18, 20, 24};

// Runtime settings. ConfigStore defines their representation in LittleFS.
struct ReaderConfig {
    static constexpr uint16_t kCurrentVersion = 6;

    uint16_t fullCleanEveryPages = 10;
    uint16_t autoSleepMinutes = 10;
    int16_t batteryCalMv = 0;
    uint8_t rightHold2sAction = 0;  // Sleep, Web Transfer, Full Refresh
    uint8_t rtcChipType = 0;        // BL8025T, RX8025T
    uint8_t rightKeyPin = 0;        // Auto, GPIO3, GPIO5
    uint8_t fontPixelSize = 12;
    uint8_t layout = 0;             // Standard, Compact, Comfort, Large
    uint8_t orientation = 0;       // Landscape, Portrait
    uint8_t startupPage = 0;       // Mode Select, Reader
    uint8_t sleepMode = 0;          // 0=Card, 1=Freeze Page, 2=Memo Slip, 3=Custom Wallpaper
    bool enableKinsoku = true;
    bool wrapAsciiWords = true;
    bool showStatusBar = true;
    bool invertDisplay = false;
    bool lowPowerIdle = true;

    uint32_t lastBookOffset = 0;
    char lastBookPath[96] = {};
    uint8_t lastBookFromSd = 0;
    char activeFontPath[48] = {};
    char wifiSsid[33] = {};
    char wifiPass[33] = {};
    int16_t utcOffsetMinutes = 0;
    char ntpServer[33] = {};
    char locale[8] = "zh-CN";

    bool kinsokuEnabled() const { return enableKinsoku; }
    void setKinsokuEnabled(bool enabled) { enableKinsoku = enabled; }
    bool keepAsciiWords() const { return wrapAsciiWords; }
    void setKeepAsciiWords(bool enabled) { wrapAsciiWords = enabled; }
    bool hideStatusBar() const { return !showStatusBar; }
    void setHideStatusBar(bool hide) { showStatusBar = !hide; }
    bool bootToReader() const { return startupPage == 1; }
    void setBootToReader(bool enabled) { startupPage = enabled ? 1 : 0; }
    uint8_t layoutPreset() const { return layout; }
    void setLayoutPreset(uint8_t preset) { layout = preset; }
    bool readerPortrait() const { return orientation == 1; }
    void setReaderPortrait(bool enabled) { orientation = enabled ? 1 : 0; }
    const char* localeCode() const { return locale; }
    void setLocale(const char* code) {
        std::snprintf(locale, sizeof(locale), "%s", code && code[0] ? code : "zh-CN");
    }

    void setLastBook(const char* path, bool fromSd) {
        std::snprintf(lastBookPath, sizeof(lastBookPath), "%s", path ? path : "");
        lastBookFromSd = fromSd ? 1 : 0;
    }

    bool matchesLastBook(const char* path, bool fromSd) const {
        return path && lastBookPath[0] && std::strcmp(lastBookPath, path) == 0 &&
               (lastBookFromSd != 0) == fromSd;
    }
};

enum class ConfigAccess : uint8_t { kPublic, kWriteOnly, kInternal };
enum class ConfigType : uint8_t { kText, kChoice, kBool, kU8, kU16, kI16, kU32 };

struct ConfigField {
    struct Choice {
        char name[16];
        uint8_t value;
    };

    char id[24];
    ConfigAccess access;
    ConfigType type;
    uint16_t offset;
    int16_t min;
    uint16_t max;  // String capacity, number upper bound, or choice count
    const Choice* choices = nullptr;

    static size_t count();
    static ConfigField at(size_t index);
    static size_t find(const char* id);

    bool isString() const { return type == ConfigType::kText || type == ConfigType::kChoice; }
    bool format(const ReaderConfig& cfg, char* out, size_t capacity) const;
    bool parse(ReaderConfig& cfg, const char* value) const;
};

class ConfigStore {
public:
    // Recover the previous copy or return defaults when neither copy is valid.
    static bool load(const hal::IIndexStore& store, ReaderConfig& out);
    static bool save(hal::IIndexStore& store, const ReaderConfig& cfg);
    static void resetDefaults(ReaderConfig& cfg, bool keepNetworkAndBook = true);
};

}  // namespace services

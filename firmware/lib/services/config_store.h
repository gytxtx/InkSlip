#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include "stream_if.h"

namespace services {

// Isolated persistent configuration (stored in LittleFS /config/reader.cfg,
// never touches original A7 EEPROM sectors at 0x3FA000 / 0x3FB000).
#pragma pack(push, 1)
struct ReaderConfig {
    static constexpr uint16_t kCurrentVersion = 3;

    char magic[4] = {'R', 'C', 'F', 'G'};
    uint16_t version = kCurrentVersion;
    uint16_t fullCleanEveryPages = 10;   // V1.4 balanced default
    uint16_t autoSleepMinutes = 10;      // V1.4 reading default
    int16_t batteryCalMv = 0;            // Software ADC calibration offset in mV (-200..+200)
    uint8_t rightHold2sAction = 0;       // 0=QuickSleep, 1=WebSync, 2=FullClean
    uint8_t rtcChipType = 0;             // 0=BL8025T, 1=RX8025T
    uint8_t rightKeyPin = 0;             // 0=Auto-detect, 3=GPIO3 (V2.41+), 5=GPIO5 (V2.3x)
    uint8_t fontPixelSize = 16;          // 14, 16, 18, 20, 24
    uint8_t flags = 0x03;                // bit0=kinsoku, bit1=keepAsciiWords, bit2=hideStatusBar,
                                         // bit3=bootToReader, bit4..5=layoutPreset(0=Std,1=Cmp,2=Cmf,3=Lrg),
                                         // bit6=language(0=zh-CN,1=en), bit7=readerPortrait
    uint32_t lastBookOffset = 0;
    char lastBookPath[96] = {0};
    char activeFontPath[48] = {0};       // Empty = built-in full/UI font; non-empty = external .rfnt path
    char wifiSsid[33] = {0};
    char wifiPass[33] = {0};
    uint8_t lastBookFromSd = 0;          // 0=LittleFS, 1=SD
    int16_t utcOffsetMinutes = 0;        // Display only. Keep the v1 prefix intact.
    char ntpServer[33] = {0};            // Optional custom NTP host (empty = default). Keep v2 prefix intact.
    uint32_t checksum = 0;

    static constexpr uint8_t kFlagKinsoku       = 0x01u;
    static constexpr uint8_t kFlagKeepAscii     = 0x02u;
    static constexpr uint8_t kFlagHideStatusBar = 0x04u;
    static constexpr uint8_t kFlagBootToReader  = 0x08u;
    static constexpr uint8_t kLayoutShift        = 4u;
    static constexpr uint8_t kLayoutMask         = 0x30u;
    static constexpr uint8_t kLangShift          = 6u;
    static constexpr uint8_t kLangMask           = 0x40u;
    static constexpr uint8_t kFlagPortraitReader = 0x80u;

    bool kinsokuEnabled() const { return (flags & kFlagKinsoku) != 0; }
    void setKinsokuEnabled(bool en) {
        flags = en ? static_cast<uint8_t>(flags | kFlagKinsoku)
                   : static_cast<uint8_t>(flags & ~kFlagKinsoku);
    }

    bool keepAsciiWords() const { return (flags & kFlagKeepAscii) != 0; }
    void setKeepAsciiWords(bool en) {
        flags = en ? static_cast<uint8_t>(flags | kFlagKeepAscii)
                   : static_cast<uint8_t>(flags & ~kFlagKeepAscii);
    }

    bool hideStatusBar() const { return (flags & kFlagHideStatusBar) != 0; }
    void setHideStatusBar(bool hide) {
        flags = hide ? static_cast<uint8_t>(flags | kFlagHideStatusBar)
                     : static_cast<uint8_t>(flags & ~kFlagHideStatusBar);
    }

    bool bootToReader() const { return (flags & kFlagBootToReader) != 0; }
    void setBootToReader(bool en) {
        flags = en ? static_cast<uint8_t>(flags | kFlagBootToReader)
                   : static_cast<uint8_t>(flags & ~kFlagBootToReader);
    }

    // 0=Standard(6L), 1=Compact(7L), 2=Comfort(5L), 3=Large(4L)
    uint8_t layoutPreset() const {
        return static_cast<uint8_t>((flags & kLayoutMask) >> kLayoutShift);
    }
    void setLayoutPreset(uint8_t preset) {
        flags = static_cast<uint8_t>((flags & ~kLayoutMask) | ((preset & 0x03u) << kLayoutShift));
    }

    // 0=zh-CN (default), 1=en
    uint8_t language() const {
        return static_cast<uint8_t>((flags & kLangMask) >> kLangShift);
    }
    void setLanguage(uint8_t lang) {
        flags = static_cast<uint8_t>((flags & ~kLangMask) | ((lang & 0x01u) << kLangShift));
    }

    // false=Landscape 296x128 (default), true=Portrait 128x296 (Reader page only)
    bool readerPortrait() const { return (flags & kFlagPortraitReader) != 0; }
    void setReaderPortrait(bool en) {
        flags = en ? static_cast<uint8_t>(flags | kFlagPortraitReader)
                   : static_cast<uint8_t>(flags & ~kFlagPortraitReader);
    }

    void setLastBook(const char* path, bool fromSd) {
        std::snprintf(lastBookPath, sizeof(lastBookPath), "%.*s",
                      static_cast<int>(sizeof(lastBookPath) - 1), path ? path : "");
        lastBookFromSd = fromSd ? 1u : 0u;
    }

    bool matchesLastBook(const char* path, bool fromSd) const {
        if (!path || lastBookPath[0] == '\0') return false;
        return (std::strcmp(lastBookPath, path) == 0) &&
               ((lastBookFromSd != 0u) == fromSd);
    }
};
#pragma pack(pop)

class ConfigStore {
public:
    static uint32_t computeChecksum(const ReaderConfig& cfg);
    static bool validate(const ReaderConfig& cfg);

    // Load from store; falls back cleanly to defaults if missing/corrupt/version mismatch.
    static bool load(const hal::IIndexStore& store, ReaderConfig& out);
    static bool save(hal::IIndexStore& store, ReaderConfig cfg);

    // Reset tunable settings back to V1.4 defaults (optionally preserving Wi-Fi & reading progress).
    static void resetDefaults(ReaderConfig& cfg, bool keepNetworkAndBook = true);
};

}  // namespace services

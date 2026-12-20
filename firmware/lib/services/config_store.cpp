#include "config_store.h"

#include <cstdlib>
#include "progmem.h"
#include "telemetry.h"

namespace services {
namespace {

using Access = ConfigAccess;
using Type = ConfigType;
using Choice = ConfigField::Choice;

const Choice kOrientations[] INKSLIP_PROGMEM = {{"landscape", 0}, {"portrait", 1}};
const Choice kLayouts[] INKSLIP_PROGMEM = {
    {"standard", 0}, {"compact", 1}, {"comfort", 2}, {"large", 3},
};
const Choice kHoldActions[] INKSLIP_PROGMEM = {
    {"sleep", 0}, {"web-transfer", 1}, {"full-refresh", 2},
};
const Choice kStartupPages[] INKSLIP_PROGMEM = {{"mode-select", 0}, {"reader", 1}};
const Choice kSleepModes[] INKSLIP_PROGMEM = {
    {"card", 0}, {"freeze", 1}, {"note", 2}, {"wallpaper", 3},
};
const Choice kRtcChips[] INKSLIP_PROGMEM = {{"bl8025t", 0}, {"rx8025t", 1}};
const Choice kRightPins[] INKSLIP_PROGMEM = {{"auto", 0}, {"gpio3", 3}, {"gpio5", 5}};
const Choice kBookStorage[] INKSLIP_PROGMEM = {{"littlefs", 0}, {"sd", 1}};

#define FIELD(id, member, type, min, max) \
    {id, Access::kPublic, Type::type, offsetof(ReaderConfig, member), min, max}
#define TEXT(id, member, access) \
    {id, Access::access, Type::kText, offsetof(ReaderConfig, member), 0, sizeof(ReaderConfig::member)}
#define CHOICE(id, member, options, access) \
    {id, Access::access, Type::kChoice, offsetof(ReaderConfig, member), 0, \
     sizeof(options) / sizeof(*options), options}

const ConfigField kFields[] INKSLIP_PROGMEM = {
    TEXT("locale", locale, kPublic),
    CHOICE("readerOrientation", orientation, kOrientations, kPublic),
    FIELD("fontSizePx", fontPixelSize, kU8, 12, 24),
    CHOICE("layoutPreset", layout, kLayouts, kPublic),
    FIELD("showStatusBar", showStatusBar, kBool, 0, 0),
    FIELD("kinsoku", enableKinsoku, kBool, 0, 0),
    FIELD("keepAsciiWords", wrapAsciiWords, kBool, 0, 0),
    FIELD("invertDisplay", invertDisplay, kBool, 0, 0),
    FIELD("fullCleanEveryPages", fullCleanEveryPages, kU16, 1, 50),
    FIELD("autoSleepMinutes", autoSleepMinutes, kU16, 0, 120),
    CHOICE("sleepMode", sleepMode, kSleepModes, kPublic),
    FIELD("lowPowerIdle", lowPowerIdle, kBool, 0, 0),
    CHOICE("rightHoldAction", rightHold2sAction, kHoldActions, kPublic),
    CHOICE("startupPage", startupPage, kStartupPages, kPublic),
    FIELD("utcOffsetMinutes", utcOffsetMinutes, kI16, -720, 840),
    CHOICE("rtcChip", rtcChipType, kRtcChips, kPublic),
    CHOICE("rightKeyPin", rightKeyPin, kRightPins, kPublic),
    FIELD("batteryCalibrationMv", batteryCalMv, kI16, -200, 200),
    TEXT("wifiSsid", wifiSsid, kPublic),
    TEXT("wifiPassword", wifiPass, kWriteOnly),
    TEXT("ntpServer", ntpServer, kPublic),
    TEXT("fontPath", activeFontPath, kInternal),
    TEXT("lastBookPath", lastBookPath, kInternal),
    CHOICE("lastBookStorage", lastBookFromSd, kBookStorage, kInternal),
    {"lastBookOffset", Access::kInternal, Type::kU32, offsetof(ReaderConfig, lastBookOffset), 0, 0},
};

#undef FIELD
#undef TEXT
#undef CHOICE

constexpr size_t kFieldCount = sizeof(kFields) / sizeof(*kFields);
static_assert(kFieldCount < 32, "Configuration presence mask requires fewer than 32 fields");
constexpr size_t kFileCapacity = 1280;  // Includes room for worst-case %HH escaping.
constexpr char kChecksumKey[] = "checksum=";
constexpr size_t kFooterSize = sizeof(kChecksumKey) - 1 + 8 + 1;

bool validText(const ConfigField& field, const char* value, size_t length) {
    if (length >= field.max) return false;
    if (field.offset == offsetof(ReaderConfig, locale)) {
        if (length == 0) return false;
        return std::strspn(value, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-") ==
               length;
    }
    if (field.offset == offsetof(ReaderConfig, ntpServer)) {
        for (size_t i = 0; i < length; ++i) {
            const auto ch = static_cast<unsigned char>(value[i]);
            if (ch <= 0x20u || ch >= 0x7fu) return false;
        }
    }
    return true;
}

bool validNumber(const ConfigField& field, int64_t value) {
    if (field.type == Type::kU32) return value >= 0 && value <= UINT32_MAX;
    if (value < field.min || value > field.max) return false;
    if (field.offset == offsetof(ReaderConfig, utcOffsetMinutes)) {
        return telemetry::validOffset(static_cast<int16_t>(value));
    }
    if (field.offset == offsetof(ReaderConfig, fontPixelSize)) {
        for (const auto size : kReaderFontSizes) {
            if (value == size) return true;
        }
        return false;
    }
    return true;
}

bool needsEscape(unsigned char ch) {
    return ch < 0x20u || ch == 0x7fu || ch == '%';
}

int hexValue(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    return -1;
}

bool unescape(char* value) {
    char* dst = value;
    for (const char* src = value; *src; ++src) {
        if (*src == '%') {
            if (!src[1] || !src[2]) return false;
            const int hi = hexValue(src[1]);
            const int lo = hexValue(src[2]);
            if (hi < 0 || lo < 0 || (hi == 0 && lo == 0)) return false;
            *dst++ = static_cast<char>(hi * 16 + lo);
            src += 2;
        } else {
            if (needsEscape(static_cast<unsigned char>(*src))) return false;
            *dst++ = *src;
        }
    }
    *dst = '\0';
    return true;
}

size_t writeVersion(char* out, size_t capacity) {
    return std::snprintf(out, capacity, "version=%u\n",
                         static_cast<unsigned>(ReaderConfig::kCurrentVersion));
}

bool decode(char* file, size_t length, ReaderConfig& out) {
    char version[20];
    const size_t versionSize = writeVersion(version, sizeof(version));
    if (length < versionSize + kFooterSize || length >= kFileCapacity ||
        std::memcmp(file, version, versionSize) != 0 ||
        std::memchr(file, '\0', length)) return false;

    char* const footer = file + length - kFooterSize;
    if (std::memcmp(footer, kChecksumKey, sizeof(kChecksumKey) - 1) != 0 ||
        footer[-1] != '\n' || file[length - 1] != '\n') return false;
    uint32_t checksum = 0;
    for (size_t i = sizeof(kChecksumKey) - 1; i < kFooterSize - 1; ++i) {
        const int digit = hexValue(footer[i]);
        if (digit < 0) return false;
        checksum = (checksum << 4) | static_cast<uint32_t>(digit);
    }
    if (hal::checksum32(file, footer - file) != checksum) return false;

    out = ReaderConfig{};
    uint32_t seen = 0;
    for (char* key = file + versionSize; key < footer;) {
        char* const end = static_cast<char*>(std::memchr(key, '\n', footer - key));
        if (!end) return false;
        *end = '\0';
        char* const equals = std::strchr(key, '=');
        if (!equals) return false;
        *equals = '\0';
        const size_t index = ConfigField::find(key);
        if (index == kFieldCount) return false;
        const uint32_t bit = uint32_t{1} << index;
        if ((seen & bit) || !unescape(equals + 1) ||
            !ConfigField::at(index).parse(out, equals + 1)) return false;
        seen |= bit;
        key = end + 1;
    }
    return seen == (uint32_t{1} << kFieldCount) - 1;
}

}  // namespace

size_t ConfigField::count() { return kFieldCount; }

ConfigField ConfigField::at(size_t index) {
    ConfigField field;
    INKSLIP_PGM_MEMCPY(&field, &kFields[index], sizeof(field));
    return field;
}

size_t ConfigField::find(const char* id) {
    for (size_t i = 0; i < kFieldCount; ++i) {
        const char* fieldId = reinterpret_cast<const char*>(INKSLIP_PGM_READ_PTR(&kFields[i].id));
        if (std::strcmp(fieldId, id) == 0) return i;
    }
    return kFieldCount;
}

bool ConfigField::format(const ReaderConfig& cfg, char* out, size_t capacity) const {
    const char* field = reinterpret_cast<const char*>(&cfg) + offset;
    const char* text = nullptr;
    char number[12];
    Choice choice;
    int64_t value = 0;
    switch (type) {
        case Type::kText:
            if (!std::memchr(field, '\0', max) || !validText(*this, field, std::strlen(field))) return false;
            text = field;
            break;
        case Type::kChoice:
            for (size_t i = 0; i < max; ++i) {
                INKSLIP_PGM_MEMCPY(&choice, &choices[i], sizeof(choice));
                if (choice.value == *reinterpret_cast<const uint8_t*>(field)) {
                    text = choice.name;
                    break;
                }
            }
            if (!text) return false;
            break;
        case Type::kBool:
            text = *reinterpret_cast<const bool*>(field) ? "true" : "false";
            break;
        case Type::kU8: value = *reinterpret_cast<const uint8_t*>(field); break;
        case Type::kU16: value = *reinterpret_cast<const uint16_t*>(field); break;
        case Type::kI16: value = *reinterpret_cast<const int16_t*>(field); break;
        case Type::kU32: value = *reinterpret_cast<const uint32_t*>(field); break;
    }

    if (!text) {
        if (!validNumber(*this, value)) return false;
        if (type == Type::kI16) std::snprintf(number, sizeof(number), "%d", static_cast<int>(value));
        else std::snprintf(number, sizeof(number), "%lu", static_cast<unsigned long>(value));
        text = number;
    }
    const size_t size = std::strlen(text) + 1;
    if (size > capacity) return false;
    std::memcpy(out, text, size);
    return true;
}

bool ConfigField::parse(ReaderConfig& cfg, const char* value) const {
    char* field = reinterpret_cast<char*>(&cfg) + offset;
    switch (type) {
        case Type::kText: {
            const size_t size = std::strlen(value);
            if (!validText(*this, value, size)) return false;
            std::memcpy(field, value, size + 1);
            return true;
        }
        case Type::kChoice:
            for (size_t i = 0; i < max; ++i) {
                Choice choice;
                INKSLIP_PGM_MEMCPY(&choice, &choices[i], sizeof(choice));
                if (std::strcmp(value, choice.name) == 0) {
                    *reinterpret_cast<uint8_t*>(field) = choice.value;
                    return true;
                }
            }
            return false;
        case Type::kBool:
            if (std::strcmp(value, "true") == 0) *reinterpret_cast<bool*>(field) = true;
            else if (std::strcmp(value, "false") == 0) *reinterpret_cast<bool*>(field) = false;
            else return false;
            return true;
        default:
            break;
    }

    const char* digits = *value == '-' ? value + 1 : value;
    const size_t length = std::strlen(digits);
    if (length == 0 || length > 10 || std::strspn(digits, "0123456789") != length) return false;
    const int64_t number = std::strtoll(value, nullptr, 10);
    if (!validNumber(*this, number)) return false;
    switch (type) {
        case Type::kU8: *reinterpret_cast<uint8_t*>(field) = static_cast<uint8_t>(number); break;
        case Type::kU16: *reinterpret_cast<uint16_t*>(field) = static_cast<uint16_t>(number); break;
        case Type::kI16: *reinterpret_cast<int16_t*>(field) = static_cast<int16_t>(number); break;
        case Type::kU32: *reinterpret_cast<uint32_t*>(field) = static_cast<uint32_t>(number); break;
        default: return false;
    }
    return true;
}

bool ConfigStore::load(const hal::IIndexStore& store, ReaderConfig& out) {
    char file[kFileCapacity];
    if (hal::loadWithBackup(
            store, reinterpret_cast<uint8_t*>(file), sizeof(file),
            [&](size_t n) { return decode(file, n, out); })) {
        return true;
    }
    out = ReaderConfig{};
    return false;
}

bool ConfigStore::save(hal::IIndexStore& store, const ReaderConfig& cfg) {
    char file[kFileCapacity];
    size_t pos = writeVersion(file, sizeof(file));
    for (size_t i = 0; i < kFieldCount; ++i) {
        const auto field = ConfigField::at(i);
        char value[sizeof(cfg.lastBookPath)];
        if (!field.format(cfg, value, sizeof(value))) return false;
        const size_t keySize = std::strlen(field.id);
        if (pos + keySize + 2 + kFooterSize >= sizeof(file)) return false;
        std::memcpy(file + pos, field.id, keySize);
        pos += keySize;
        file[pos++] = '=';
        for (const unsigned char* ch = reinterpret_cast<const unsigned char*>(value); *ch; ++ch) {
            const bool escape = needsEscape(*ch);
            if (pos + (escape ? 3 : 1) + 1 + kFooterSize >= sizeof(file)) return false;
            if (escape) {
                constexpr char kHex[] = "0123456789ABCDEF";
                file[pos++] = '%';
                file[pos++] = kHex[*ch >> 4];
                file[pos++] = kHex[*ch & 0xf];
            } else {
                file[pos++] = static_cast<char>(*ch);
            }
        }
        file[pos++] = '\n';
    }
    const auto checksum = hal::checksum32(file, pos);
    std::snprintf(file + pos, sizeof(file) - pos, "%s%08lX\n",
                  kChecksumKey, static_cast<unsigned long>(checksum));
    return store.replace(reinterpret_cast<const uint8_t*>(file), pos + kFooterSize);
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

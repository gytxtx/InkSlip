#pragma once

#include <cstddef>
#include <cstdint>

namespace services {

// Extracts the string value of a top-level key from a flat JSON object such as
// {"pin":"123456"}. Zero heap, single pass, bounded by the input.
// Returns false for malformed input, nested containers, a missing key, an
// unsupported escape sequence or a value that does not fit in out[cap].
// Non-string values for other keys are skipped; a non-string value for the
// requested key is rejected.
inline bool jsonFindString(const char* json, const char* key, char* out, size_t cap) {
    if (!json || !key || !out || cap == 0u) return false;
    out[0] = '\0';
    const char* p = json;
    auto skipWs = [&p]() {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    };
    // Decodes a JSON string at p (positioned on the opening quote) into dst (may be null
    // to skip). Returns false on malformed or oversized input.
    auto readString = [&p](char* dst, size_t dstCap) -> bool {
        if (*p != '"') return false;
        ++p;
        size_t n = 0u;
        while (*p != '"') {
            unsigned char c = static_cast<unsigned char>(*p);
            if (c == '\0' || c < 0x20u) return false;
            if (c == '\\') {
                ++p;
                const char e = *p;
                if (e == '"' || e == '\\' || e == '/') c = static_cast<unsigned char>(e);
                else return false;  // \n, \uXXXX etc. are not accepted here
            }
            if (dst) {
                if (n + 1u >= dstCap) return false;
                dst[n] = static_cast<char>(c);
            }
            ++n;
            ++p;
        }
        ++p;
        if (dst) dst[n] = '\0';
        return true;
    };

    skipWs();
    if (*p != '{') return false;
    ++p;
    skipWs();
    if (*p == '}') return false;  // empty object: key missing
    bool found = false;
    for (;;) {
        skipWs();
        char k[24];
        if (!readString(k, sizeof(k))) return false;
        skipWs();
        if (*p != ':') return false;
        ++p;
        skipWs();
        bool match = true;
        {
            size_t i = 0u;
            while (key[i] != '\0' && k[i] == key[i]) ++i;
            match = (key[i] == '\0' && k[i] == '\0');
        }
        if (*p == '"') {
            if (match) {
                if (!readString(out, cap)) return false;
                found = true;
            } else if (!readString(nullptr, 0u)) {
                return false;
            }
        } else {
            if (match) return false;  // wrong value type for requested key
            if (*p == '{' || *p == '[' || *p == '\0') return false;
            while (*p != ',' && *p != '}' && *p != '\0') ++p;
        }
        skipWs();
        if (*p == ',') {
            ++p;
            continue;
        }
        if (*p == '}') {
            ++p;
            break;
        }
        return false;
    }
    skipWs();
    return found && *p == '\0';
}

enum class JsonKind : uint8_t { kString, kNumber, kBool, kNull };

// Callback for jsonForEachMember. `value` is the decoded string for kString, otherwise the raw
// token ("12", "-3", "true", "false", "null"). Return false to abort iteration.
using JsonMemberFn = bool (*)(void* ctx, const char* key, JsonKind kind, const char* value);

// Iterates the members of a flat JSON object (no nested objects/arrays). Zero heap; the caller
// supplies the value buffer (values that do not fit make the document invalid). Keys longer than
// 23 bytes are invalid. Returns false on malformed input, nesting, unsupported escapes, an
// oversized value, trailing garbage or when the callback aborts. An empty object is valid.
inline bool jsonForEachMember(const char* json, char* valueBuf, size_t valueCap, JsonMemberFn fn,
                              void* ctx) {
    if (!json || !valueBuf || valueCap < 2u || !fn) return false;
    const char* p = json;
    auto skipWs = [&p]() {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    };
    auto readString = [&p](char* dst, size_t cap) -> bool {
        if (*p != '"') return false;
        ++p;
        size_t n = 0u;
        while (*p != '"') {
            unsigned char c = static_cast<unsigned char>(*p);
            if (c == '\0' || c < 0x20u) return false;
            if (c == '\\') {
                ++p;
                const char e = *p;
                if (e == '"' || e == '\\' || e == '/') c = static_cast<unsigned char>(e);
                else return false;
            }
            if (n + 1u >= cap) return false;
            dst[n++] = static_cast<char>(c);
            ++p;
        }
        ++p;
        dst[n] = '\0';
        return true;
    };

    skipWs();
    if (*p != '{') return false;
    ++p;
    skipWs();
    if (*p == '}') {
        ++p;
        skipWs();
        return *p == '\0';
    }
    for (;;) {
        skipWs();
        char key[24];
        if (!readString(key, sizeof(key))) return false;
        skipWs();
        if (*p != ':') return false;
        ++p;
        skipWs();

        JsonKind kind;
        if (*p == '"') {
            kind = JsonKind::kString;
            if (!readString(valueBuf, valueCap)) return false;
        } else {
            size_t n = 0u;
            while (*p != ',' && *p != '}' && *p != '\0' && *p != ' ' && *p != '\t' && *p != '\r' &&
                   *p != '\n') {
                if (n + 1u >= valueCap) return false;
                valueBuf[n++] = *p++;
            }
            valueBuf[n] = '\0';
            if (std::strcmp(valueBuf, "true") == 0 || std::strcmp(valueBuf, "false") == 0) {
                kind = JsonKind::kBool;
            } else if (std::strcmp(valueBuf, "null") == 0) {
                kind = JsonKind::kNull;
            } else {
                // JSON number: -?digits[.digits][e[+-]digits]; anything else (incl. { and [) is invalid.
                size_t i = 0u;
                if (valueBuf[i] == '-') ++i;
                const size_t digitsStart = i;
                while (valueBuf[i] >= '0' && valueBuf[i] <= '9') ++i;
                if (i == digitsStart) return false;
                while (valueBuf[i] != '\0') {
                    const char c = valueBuf[i];
                    if (!((c >= '0' && c <= '9') || c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-')) {
                        return false;
                    }
                    ++i;
                }
                kind = JsonKind::kNumber;
            }
        }
        if (!fn(ctx, key, kind, valueBuf)) return false;

        skipWs();
        if (*p == ',') {
            ++p;
            continue;
        }
        if (*p == '}') {
            ++p;
            break;
        }
        return false;
    }
    skipWs();
    return *p == '\0';
}

}  // namespace services

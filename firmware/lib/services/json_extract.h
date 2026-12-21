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

}  // namespace services

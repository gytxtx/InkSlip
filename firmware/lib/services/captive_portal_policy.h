#pragma once

#include <cstddef>

namespace services {

// TransferMode AP captive portal policy (pure C++17, zero heap).
//
// In AP mode the device runs a wildcard DNS responder so OS connectivity probes reach the
// local HTTP server. Navigation requests outside the JSON API are redirected to the Web
// Console, where the existing Pairing PIN gate performs authentication.

inline bool isApiContractPath(const char* path) {
    if (!path) return false;
    if (path[0] != '/' || path[1] != 'a' || path[2] != 'p' || path[3] != 'i') return false;
    return path[4] == '\0' || path[4] == '/';
}

// Treats an absent Host header and the AP's own IPv4 (optionally with a port) as local.
// Any other host name or IP was resolved by the captive DNS and belongs to a hijacked request.
inline bool isPortalHostLocal(const char* hostHeader, const char* apIp) {
    if (!hostHeader || hostHeader[0] == '\0') return true;
    if (!apIp || apIp[0] == '\0') return false;
    size_t hostLen = 0u;
    while (hostHeader[hostLen] != '\0' && hostHeader[hostLen] != ':') ++hostLen;
    size_t ipLen = 0u;
    while (apIp[ipLen] != '\0') ++ipLen;
    if (hostLen != ipLen) return false;
    for (size_t i = 0u; i < hostLen; ++i) {
        char c = hostHeader[i];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if (c != apIp[i]) return false;
    }
    return true;
}

// Known routes requested through a hijacked host (for example http://captive.apple.com/)
// redirect to the AP address; the API contract keeps its JSON responses.
inline bool shouldRedirectPortalRequest(bool apMode, bool getOrHead, const char* path,
                                        const char* hostHeader, const char* apIp) {
    if (!apMode || !getOrHead || isApiContractPath(path)) return false;
    return !isPortalHostLocal(hostHeader, apIp);
}

// Unknown navigation paths in AP mode (OS probe URLs such as /generate_204 or
// /hotspot-detect.html, plus browser assets) redirect to the Web Console. API paths stay 404.
inline bool shouldRedirectMissingPortalPath(bool apMode, bool getOrHead, const char* path) {
    return apMode && getOrHead && !isApiContractPath(path);
}

}  // namespace services

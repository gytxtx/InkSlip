#pragma once

#include <cstddef>
#include <cstring>

#include "api_contract_generated.h"
#include "auth_service.h"
#include "fhs_paths.h"

namespace services {

enum class AuthLevel : uint8_t { kNone, kToken };

enum class PolicyError : uint8_t {
    kOk,
    kMissingCsrf,
    kUnauthorized,
    kBadPath,
    kForbiddenPath,
    kCrossMount,
};

// Header values as extracted by the platform web-server adapter (nullptr when absent).
struct RequestView {
    const char* csrfHeader = nullptr;   // value of X-Reader
    const char* tokenHeader = nullptr;  // value of X-Reader-Token
};

inline PolicyError checkRequest(const RequestView& req, AuthLevel level, bool csrfRequired,
                                const AuthService& auth) {
    if (csrfRequired) {
        if (!req.csrfHeader || std::strcmp(req.csrfHeader, api::kHeaderCsrfValue) != 0) {
            return PolicyError::kMissingCsrf;
        }
    }
    if (level == AuthLevel::kToken && !auth.checkToken(req.tokenHeader)) {
        return PolicyError::kUnauthorized;
    }
    return PolicyError::kOk;
}

// Normalizes rawPath into normOut and verifies it lies inside a user VFS root.
inline PolicyError checkUserPath(const char* rawPath, char* normOut, size_t cap) {
    if (!rawPath || !normOut || !vfs::normalizePath(rawPath, normOut, cap)) return PolicyError::kBadPath;
    if (!vfs::isUserVisiblePath(normOut)) return PolicyError::kForbiddenPath;
    return PolicyError::kOk;
}

inline bool isUserRootItself(const char* normalizedPath) {
    return std::strcmp(normalizedPath, vfs::kBooksDir) == 0 ||
           std::strcmp(normalizedPath, vfs::kFontsDir) == 0 ||
           vfs::isSdPartitionRoot(normalizedPath);
}

// Validates both ends of a move. Rejects roots, cross-mount moves (LittleFS <-> SD
// or between different SD partitions) and moving a directory into itself.
inline PolicyError checkMove(const char* from, const char* to, char* fromOut, char* toOut, size_t cap) {
    PolicyError e = checkUserPath(from, fromOut, cap);
    if (e != PolicyError::kOk) return e;
    e = checkUserPath(to, toOut, cap);
    if (e != PolicyError::kOk) return e;
    if (isUserRootItself(fromOut) || isUserRootItself(toOut)) return PolicyError::kForbiddenPath;
    uint8_t fromNum = 0u, toNum = 0u;
    const bool fromSd = vfs::parseSdPartitionPath(fromOut, &fromNum);
    const bool toSd = vfs::parseSdPartitionPath(toOut, &toNum);
    if (fromSd != toSd || (fromSd && fromNum != toNum)) return PolicyError::kCrossMount;
    if (vfs::pathHasPrefix(toOut, fromOut)) return PolicyError::kBadPath;
    return PolicyError::kOk;
}

}  // namespace services

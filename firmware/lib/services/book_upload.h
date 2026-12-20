#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include "path_util.h"

namespace services {

// Each transaction owns just its staging path. Never truncate an existing file.
class BookUpload {
public:
    static bool hasExtIgnoreCase(const char* name, const char* ext) {
        return PathUtil::hasExtIgnoreCase(name, ext);
    }

    static bool isSafeFileName(const char* name) {
        return PathUtil::isSafeFileName(name, 60u);
    }

    static bool isSafeDirPath(const char* dir) {
        return PathUtil::isSafeAbsolutePath(dir, 64u, true);
    }

    static bool isProtectedDir(const char* dir) {
        return PathUtil::isProtectedPath(dir);
    }

    // Quick upload helper: accepts .txt (to /books on SD or / on Flash) and .rfnt (to /fonts).
    template<class FS>
    int prepare(FS& fs, const char* name, bool sd, uint32_t nonce) {
        if (!isSafeFileName(name)) return 400;
        const bool isTxt = hasExtIgnoreCase(name, ".txt");
        const bool isRfnt = hasExtIgnoreCase(name, ".rfnt");
        if (!isTxt && !isRfnt) return 400;
        const char* dir = isRfnt ? "/fonts" : (sd ? "/books" : "/");
        return prepareInDir(fs, dir, name, nonce);
    }

    // General file-manager upload helper: stages safely into any non-protected directory.
    template<class FS>
    int prepareInDir(FS& fs, const char* dir, const char* name, uint32_t nonce) {
        if (pending()) return 409;
        if (!isSafeDirPath(dir) || isProtectedDir(dir) || !isSafeFileName(name)) return 400;
        const bool isRoot = (dir[0] == '/' && dir[1] == '\0');
        const size_t targetLen = (isRoot ? 1u : std::strlen(dir) + 1u) + std::strlen(name);
        if (targetLen >= sizeof(target_)) return 400;

        if (isRoot) {
            std::snprintf(target_, sizeof(target_), "/%s", name);
            std::snprintf(temp_, sizeof(temp_), "/.%08x.part", static_cast<unsigned>(nonce));
        } else {
            const size_t tempLen = std::strlen(dir) + 15u;  // "/.xxxxxxxx.part"
            if (tempLen >= sizeof(temp_)) return 400;
            std::snprintf(target_, sizeof(target_), "%s/%s", dir, name);
            std::snprintf(temp_, sizeof(temp_), "%s/.%08x.part", dir, static_cast<unsigned>(nonce));
        }
        if (fs.exists(target_) || fs.exists(temp_)) {
            target_[0] = 0;
            temp_[0] = 0;
            return 409;
        }
        return 0;
    }

    bool pending() const { return temp_[0] != 0; }
    const char* temp() const { return temp_; }
    const char* target() const { return target_; }

    template<class FS>
    void cancel(FS& fs) {
        if (pending()) fs.remove(temp_);
        temp_[0] = 0;
        target_[0] = 0;
    }

    template<class FS>
    bool finish(FS& fs, size_t expected) {
        if (!pending()) return false;
        auto check = fs.open(temp_, "r");
        const bool valid = check && expected && check.size() == expected;
        check.close();
        const bool ok = valid && !fs.exists(target_) && fs.rename(temp_, target_);
        if (ok) {
            temp_[0] = 0;
            target_[0] = 0;
        } else {
            cancel(fs);
        }
        return ok;
    }

private:
    char target_[96]{};
    char temp_[96]{};
};

}  // namespace services

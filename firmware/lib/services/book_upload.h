#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace services {

// Each transaction owns just its staging path. Never truncate an existing file.
class BookUpload {
public:
    static bool hasExtIgnoreCase(const char* name, const char* ext) {
        if (!name || !ext) return false;
        const size_t nLen = std::strlen(name);
        const size_t eLen = std::strlen(ext);
        if (nLen <= eLen) return false;
        const char* tail = name + (nLen - eLen);
        for (size_t i = 0; i < eLen; ++i) {
            char a = tail[i];
            char b = ext[i];
            if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
            if (a != b) return false;
        }
        return true;
    }

    static bool isSafeFileName(const char* name) {
        if (!name || name[0] == '\0' || name[0] == '.' || std::strstr(name, "..") ||
            std::strpbrk(name, "/\\:*?\"<>|")) return false;
        const size_t len = std::strlen(name);
        if (len == 0 || len >= 60) return false;
        for (size_t i = 0; i < len; ++i) {
            if (static_cast<unsigned char>(name[i]) < 32) return false;
        }
        // Reject internal transient / soft-delete extensions as upload names
        if (hasExtIgnoreCase(name, ".part") || hasExtIgnoreCase(name, ".tmp") ||
            hasExtIgnoreCase(name, ".del")) return false;
        return true;
    }

    static bool isSafeDirPath(const char* dir) {
        if (!dir || dir[0] != '/') return false;
        const size_t len = std::strlen(dir);
        if (len >= 64) return false;
        if (len > 1 && dir[len - 1] == '/') return false;
        if (std::strstr(dir, "//") || std::strstr(dir, "/.") || std::strstr(dir, "..")) return false;
        for (size_t i = 0; i < len; ++i) {
            const unsigned char c = static_cast<unsigned char>(dir[i]);
            if (c < 32 || c == '\\' || c == ':' || c == '*' || c == '?' ||
                c == '"' || c == '<' || c == '>' || c == '|') return false;
        }
        return true;
    }

    static bool isProtectedDir(const char* dir) {
        if (!dir) return true;
        return (std::strcmp(dir, "/config") == 0 || std::strncmp(dir, "/config/", 8) == 0 ||
                std::strcmp(dir, "/idx") == 0 || std::strncmp(dir, "/idx/", 5) == 0 ||
                std::strcmp(dir, "/system") == 0 || std::strncmp(dir, "/system/", 8) == 0 ||
                std::strcmp(dir, "/SYSTEM") == 0 || std::strncmp(dir, "/SYSTEM/", 8) == 0);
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

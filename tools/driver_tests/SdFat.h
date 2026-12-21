#pragma once
#include "FS.h"
#include <cassert>

enum { O_WRONLY = 1, O_CREAT = 2, O_EXCL = 4 };
struct FatFile {
    static inline bool full, failSync, failClose;
    static inline int handles;
    String name;
    explicit operator bool() const { return !name.empty(); }
    bool open(const char* path, int flags) {
        assert(levels[5] && modes[5] == OUTPUT);
        assert(flags & O_EXCL);
        if (!files.emplace(path, "").second) return false;
        name = path;
        ++handles;
        return true;
    }
    size_t write(const uint8_t* data, size_t n) {
        if (full) return 0;
        files.at(name).append(reinterpret_cast<const char*>(data), n);
        return n;
    }
    bool sync() { return !failSync; }
    bool close() {
        assert(modes[5] == OUTPUT);
        --handles;
        name.clear();
        return !failClose;
    }
};

#pragma once
#include "FS.h"

struct SDFSConfig {
    SDFSConfig(int, unsigned) {}
    void setAutoFormat(bool) {}
};
inline struct FakeSd {
    bool failPublish = false;
    bool failRemove = false;
    bool failRollback = false;
    bool setConfig(SDFSConfig) { return true; }
    bool begin() { return true; }
    void end() {}
    File open(const char* path, const char*) { return {path}; }
    Dir openDir(const char*) { return {}; }
    bool info64(fs::FSInfo64&) { return false; }
    bool exists(const char* path) { return files.count(path); }
    bool mkdir(const char*) { return false; }
    bool rmdir(const char*) { return false; }
    bool remove(const char* path) { return !failRemove && files.erase(path); }
    bool rename(const char* from, const char* to) {
        if (!exists(from) || exists(to)) return false;
        if (failPublish && String(from).find(".part") != String::npos) return false;
        if (failRollback && String(from).find(".old") != String::npos) return false;
        files[to] = files.at(from);
        return remove(from);
    }
} SDFS;

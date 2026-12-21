#pragma once
#include "Arduino.h"
#include <map>

namespace fs { struct FSInfo64 { unsigned totalBytes, usedBytes; }; }
enum { SeekSet };
inline std::map<String, String> files;
struct File {
    String name;
    explicit operator bool() const { return files.count(name); }
    bool isDirectory() const { return false; }
    size_t size() const { return files.at(name).size(); }
    bool seek(unsigned, int) { return true; }
    int read(uint8_t*, size_t) { return -1; }
    void close() { name.clear(); }
};
struct Dir {
    bool next() { return false; }
    String fileName() { return {}; }
    bool isDirectory() { return false; }
    unsigned fileSize() { return 0; }
};

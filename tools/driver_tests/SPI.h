#pragma once
#include "Arduino.h"
#include <vector>

enum { MSBFIRST, SPI_MODE0 };
struct SPISettings { SPISettings(int, int, int) {} };
inline struct FakeSpi {
    bool present = true;
    uint8_t command = 0;
    uint8_t border = 0;
    std::vector<uint8_t> data;
    std::vector<uint8_t> ram;
    void beginTransaction(SPISettings) {}
    void endTransaction() {}
    uint8_t transfer(uint8_t b) {
        if (levels[15] == HIGH) return present ? 1 : 0xFF;
        if (levels[0] == LOW) {
            command = b;
            data.clear();
            if (b == 0x24) ram.clear();
        } else if (command == 0x24) {
            ram.push_back(b);
        } else {
            if (command == 0x3C) border = b;
            data.push_back(b);
        }
        return 0;
    }
} SPI;

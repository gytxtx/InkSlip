#pragma once
#include "Arduino.h"
#include <cassert>

inline struct FakeWire {
    uint8_t regs[16]{};
    int position = 0;
    bool corruptWrite = false;
    void beginTransmission(int address) {
        assert(address == 0x32);
        position = -1;
    }
    void write(uint8_t value) {
        if (position < 0) position = value;
        else {
            assert(position < 16);
            if (!corruptWrite || position != 1) regs[position] = value;
            ++position;
        }
    }
    int endTransmission(bool = true) { return 0; }
    int requestFrom(int, int count) { return count; }
    int read() { assert(position < 16); return regs[position++]; }
} Wire;

#pragma once
#include <cstdint>
#include <string>

using String = std::string;
enum { LOW, HIGH, INPUT, OUTPUT, INPUT_PULLUP };
inline int modes[17], levels[17];
inline bool held[17], busy;
inline uint32_t now;
inline void pinMode(int pin, int mode) { modes[pin] = mode; }
inline void digitalWrite(int pin, int level) { levels[pin] = level; }
inline int digitalRead(int pin) { return pin == 4 ? busy : !held[pin]; }
inline void delay(unsigned ms) { now += ms; }
inline unsigned micros() { return now * 1000; }

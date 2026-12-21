#pragma once

#include <cstddef>
#include "events.h"
#include "key_state_machine.h"

namespace input {

struct KeymapEntry {
    RawKeyId key;
    RawPressKind kind;
    core::Action action;
};

// Board-level evdev-style Keymap translating hardware RawKeyEvent -> semantic Action (ADR-0010).
class Keymap {
public:
    Keymap() = default;
    Keymap(const KeymapEntry* entries, size_t count) : entries_(entries), count_(count) {}

    core::Action translate(const RawKeyEvent& raw) const;

    // Built-in standard board keymaps:
    // 1. 2-key GDEM029A01 ESP8266 reader (Mid + Right)
    static Keymap dualKeyBoard();
    // 2. 4-key expanded board (Prev / Next / Confirm / Back)
    static Keymap fourKeyBoard();

private:
    const KeymapEntry* entries_ = nullptr;
    size_t count_ = 0;
};

}  // namespace input

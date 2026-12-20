#pragma once

#include <cstdint>
#include "bus_manager.h"
#include "input_state_machine.h"

namespace drivers {

// Board-level button polling and boot shortcut detection.
// Abstracts ESP8266 dual-pin (GPIO3/GPIO5) right-key auto-detection as well as
// standard single-pin or unconfigured boards so main.cpp stays GPIO-free.
class InputDriver {
public:
    struct BootShortcut {
        bool rightHeldPrimary = false;
        bool rightHeldAlt = false;
    };

    struct PollResult {
        input::InputEvent midEvent = input::InputEvent::kNone;
        input::InputEvent rightEvent = input::InputEvent::kNone;
        bool anyKeyDown = false;
        uint8_t newlyLockedRightPin = 0;  // Non-zero once when dual-pin auto-detect locks
    };

    explicit InputDriver(BusManager& bus);

    // Sample right-key boot shortcut right after BusManager::init(), before SD/ADC acquire.
    BootShortcut sampleBootShortcut() const;

    // Resolve boot shortcut against persisted rightKeyPin config.
    // Returns true if user requested forcing Mode Select on boot, and updates rightKeyPin if auto-detected.
    bool resolveBootShortcut(const BootShortcut& boot, uint8_t& inOutRightKeyPin);

    void setLockedRightPin(uint8_t pin);

    // Non-blocking poll tick; feeds the shared 3-tier InputStateMachine.
    PollResult poll(uint32_t nowMs);

private:
    BusManager& bus_;
    input::InputStateMachine machine_;
    input::RightKeyAutoDetector rightAuto_;
};

}  // namespace drivers

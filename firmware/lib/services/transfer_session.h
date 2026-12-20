#pragma once
#include <cstdint>

namespace services {

class TransferSession {
public:
    enum class State : uint8_t { Off, Connecting, Station, Hotspot };

    void start(bool hasCredentials, uint32_t now) {
        state_ = hasCredentials ? State::Connecting : State::Hotspot;
        activity(now);
    }
    // Only the transition into a serving state should start the listener.
    bool poll(bool connected, uint32_t now) {
        if (state_ != State::Connecting) return false;
        if (!connected && now - last_ < 8000u) return false;
        state_ = connected ? State::Station : State::Hotspot;
        activity(now);
        return true;
    }
    State state() const { return state_; }
    void activity(uint32_t now) { last_ = now; }
    bool expired(uint32_t now) const { return state_ != State::Off && now - last_ >= 600000u; }
    void stop() { state_ = State::Off; }

private:
    State state_ = State::Off;
    uint32_t last_ = 0;
};

}  // namespace services

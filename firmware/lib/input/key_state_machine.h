#pragma once

#include <cstdint>

namespace input {

enum class RawKeyId : uint8_t {
    kMid = 0,
    kRight = 1,
    kAux1 = 2,
    kAux2 = 3,
    kCount = 4,
};

enum class RawPressKind : uint8_t {
    kNone = 0,
    kShort = 1,   // Released < 600 ms
    kLong = 2,    // Released 600..1999 ms
    kHold2s = 3,  // Fired immediately once held >= 2000 ms
};

struct RawKeyEvent {
    RawKeyId key = RawKeyId::kMid;
    RawPressKind kind = RawPressKind::kNone;
    uint32_t timestampMs = 0;

    bool valid() const { return kind != RawPressKind::kNone; }
};

// Debounce + 3-tier duration key state machine (25ms debounce, 600ms long, 2000ms hold).
// Platform-free, zero heap, supports up to 4 hardware buttons.
class KeyStateMachine {
public:
    static constexpr uint32_t kDebounceMs = 25u;
    static constexpr uint32_t kLongPressMs = 600u;
    static constexpr uint32_t kHold2sMs = 2000u;
    static constexpr uint8_t kMaxKeys = static_cast<uint8_t>(RawKeyId::kCount);

    void reset();

    // Update one physical button's sampled raw pressed state at nowMs.
    // Returns a RawKeyEvent when a gesture completes or crosses Hold2s threshold.
    RawKeyEvent update(RawKeyId key, bool rawPressed, uint32_t nowMs);

    bool isAnyKeyDown() const;
    bool isKeyDown(RawKeyId key) const;

private:
    struct KeyTrack {
        bool stablePressed = false;
        bool lastRaw = false;
        bool hold2sFired = false;
        uint32_t rawChangedMs = 0;
        uint32_t pressedAtMs = 0;
    };

    KeyTrack keys_[kMaxKeys]{};
};

}  // namespace input

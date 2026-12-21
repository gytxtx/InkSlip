#pragma once

#include <cstdint>

namespace core {

// Semantic user actions translated from board-specific physical inputs (ADR-0010).
// All Screen and uikit components consume Action exclusively.
enum class Action : uint8_t {
    kNone = 0,
    kPrev = 1,
    kNext = 2,
    kConfirm = 3,
    kBack = 4,
    kHome = 5,
    kQuick = 6,
    kQuickHold = 7,
    kPagePrev = 8,
    kPageNext = 9,
    kTap = 10,
};

enum class EventType : uint8_t {
    kNone = 0,
    kAction = 1,
    kTick = 2,
    kDialogResult = 3,
    kNet = 4,
};

enum class NetEventKind : uint8_t {
    kNone = 0,
    kTransferStarted = 1,
    kTransferStopped = 2,
    kConfigChanged = 3,
    kFilesChanged = 4,
    kTimeSynced = 5,
    kWeatherUpdated = 6,
    kRemoteSleep = 7,
    kRemoteStorageClear = 8,
};

struct DialogResultData {
    uint16_t requestId;
    int16_t value;
    bool accepted;
    uint32_t targetScreenGen = 0u;
};

struct Event {
    EventType type = EventType::kNone;
    uint32_t timestampMs = 0;
    union {
        Action action;
        uint32_t deltaMs;
        DialogResultData dialog;
        NetEventKind net;
    } data{};

    static Event makeAction(Action act, uint32_t nowMs = 0) {
        Event ev{};
        ev.type = EventType::kAction;
        ev.timestampMs = nowMs;
        ev.data.action = act;
        return ev;
    }

    static Event makeTick(uint32_t deltaMs, uint32_t nowMs = 0) {
        Event ev{};
        ev.type = EventType::kTick;
        ev.timestampMs = nowMs;
        ev.data.deltaMs = deltaMs;
        return ev;
    }

    static Event makeDialogResult(uint16_t requestId, bool accepted, int16_t value = 0,
                                  uint32_t targetScreenGen = 0u) {
        Event ev{};
        ev.type = EventType::kDialogResult;
        ev.data.dialog = {requestId, value, accepted, targetScreenGen};
        return ev;
    }

    static Event makeNet(NetEventKind kind, uint32_t nowMs = 0) {
        Event ev{};
        ev.type = EventType::kNet;
        ev.timestampMs = nowMs;
        ev.data.net = kind;
        return ev;
    }
};

}  // namespace core

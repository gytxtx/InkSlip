#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "types.h"

namespace core {

enum class CommandType : uint8_t {
    kNone = 0,
    kPushApp = 1,
    kPopScreen = 2,
    kGoHome = 3,
    kOpenBook = 4,
    kShowToast = 5,
    kDismissOverlay = 6,
    kSaveConfig = 7,
    kResetConfig = 8,
    kClearCache = 9,
    kEnterTransfer = 10,
    kExitTransfer = 11,
    kSleep = 12,
    kStorageClear = 13,
    kFullRefresh = 14,
    kReboot = 15,
    kReplaceApp = 16,
    kSetUtc = 17,
    kSyncWeather = 18,
};

struct Command {
    static constexpr size_t kTextCap = 128;

    CommandType type;
    AppId appId;
    SleepReason sleepReason;
    uint16_t arg16;
    union {
        char text[kTextCap];
        uint32_t utcSeconds;
    };

    static Command simple(CommandType t) {
        Command cmd{};
        cmd.type = t;
        return cmd;
    }

    static Command pushApp(AppId id) {
        Command cmd{};
        cmd.type = CommandType::kPushApp;
        cmd.appId = id;
        return cmd;
    }

    static Command replaceApp(AppId id) {
        Command cmd{};
        cmd.type = CommandType::kReplaceApp;
        cmd.appId = id;
        return cmd;
    }

    static Command openBook(const char* vfsPath) {
        Command cmd{};
        cmd.type = CommandType::kOpenBook;
        if (vfsPath) std::snprintf(cmd.text, sizeof(cmd.text), "%.127s", vfsPath);
        return cmd;
    }

    static Command toast(const char* message, uint16_t durationMs = 2000u) {
        Command cmd{};
        cmd.type = CommandType::kShowToast;
        cmd.arg16 = durationMs;
        if (message) std::snprintf(cmd.text, sizeof(cmd.text), "%s", message);
        return cmd;
    }

    static Command sleep(SleepReason reason) {
        Command cmd{};
        cmd.type = CommandType::kSleep;
        cmd.sleepReason = reason;
        return cmd;
    }
};

// Priority classification for bounded CommandQueue overflow policy (ADR-0015).
// Critical state transitions may evict droppable UI hints rather than being silently lost.
constexpr bool isCriticalCommand(CommandType t) {
    switch (t) {
        case CommandType::kSetUtc:
        case CommandType::kSleep:
        case CommandType::kExitTransfer:
        case CommandType::kGoHome:
        case CommandType::kSaveConfig:
        case CommandType::kStorageClear:
        case CommandType::kReboot:
        case CommandType::kPopScreen:
            return true;
        default:
            return false;
    }
}

constexpr bool isDroppableCommand(CommandType t) {
    return t == CommandType::kNone ||
           t == CommandType::kShowToast ||
           t == CommandType::kFullRefresh;
}

// Fixed-capacity zero-heap ring buffer for Screen -> AppRuntime commands (ADR-0004, ADR-0015).
// All members default to zero when zero-initialized so static instances stay in .bss.
template <size_t Capacity = 8>
class CommandQueue {
public:
    static_assert(Capacity >= 2, "CommandQueue requires Capacity >= 2");

    bool push(const Command& cmd) {
        if (count_ >= Capacity) {
            ++overflowCount_;
            lastOverflowType_ = cmd.type;
            if (isCriticalCommand(cmd.type) && evictOldestDroppable()) {
                // Evicted a low-priority UI hint so the critical state change is never lost.
            } else {
                return false;
            }
        }
        items_[tail_] = cmd;
        tail_ = (tail_ + 1u) % Capacity;
        ++count_;
        if (count_ > peak_) peak_ = count_;
        return true;
    }

    bool pop(Command& out) {
        if (count_ == 0u) return false;
        out = items_[head_];
        head_ = (head_ + 1u) % Capacity;
        --count_;
        return true;
    }

    void clear() {
        head_ = 0u;
        tail_ = 0u;
        count_ = 0u;
    }

    bool empty() const { return count_ == 0u; }
    bool full() const { return count_ >= Capacity; }
    size_t peak() const { return peak_; }
    size_t size() const { return count_; }
    uint32_t overflowCount() const { return overflowCount_; }
    CommandType lastOverflowType() const { return lastOverflowType_; }
    void resetOverflowStats() {
        overflowCount_ = 0u;
        lastOverflowType_ = CommandType::kNone;
    }
    static constexpr size_t capacity() { return Capacity; }

private:
    bool evictOldestDroppable() {
        for (size_t i = 0; i < count_; ++i) {
            const size_t slot = (head_ + i) % Capacity;
            if (isDroppableCommand(items_[slot].type)) {
                // Shift subsequent elements left by 1 to preserve FIFO order of remaining items.
                for (size_t j = i; j + 1u < count_; ++j) {
                    items_[(head_ + j) % Capacity] = items_[(head_ + j + 1u) % Capacity];
                }
                tail_ = (head_ + count_ - 1u) % Capacity;
                --count_;
                return true;
            }
        }
        return false;
    }

    Command items_[Capacity];
    size_t head_;
    size_t tail_;
    size_t count_;
    size_t peak_ = 0;
    uint32_t overflowCount_;
    CommandType lastOverflowType_;
};

}  // namespace core

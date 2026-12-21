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
};

struct Command {
    static constexpr size_t kTextCap = 128;

    CommandType type;
    AppId appId;
    SleepReason sleepReason;
    uint16_t arg16;
    char text[kTextCap];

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

// Fixed-capacity zero-heap ring buffer for Screen -> AppRuntime commands (ADR-0004).
// All members default to zero when zero-initialized so static instances stay in .bss.
template <size_t Capacity = 8>
class CommandQueue {
public:
    static_assert(Capacity >= 2, "CommandQueue requires Capacity >= 2");

    bool push(const Command& cmd) {
        if (count_ >= Capacity) return false;
        items_[tail_] = cmd;
        tail_ = (tail_ + 1u) % Capacity;
        ++count_;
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
    size_t size() const { return count_; }
    static constexpr size_t capacity() { return Capacity; }

private:
    Command items_[Capacity];
    size_t head_;
    size_t tail_;
    size_t count_;
};

}  // namespace core

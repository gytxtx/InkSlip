#pragma once

#include <cstddef>
#include <cstdint>
#include "status.h"

namespace core {

struct TaskBudget {
    uint32_t maxUnits = 0u;      // Work units (e.g. bytes, pages, entries) per slice
    uint32_t maxElapsedMs = 0u;  // Soft wall-time hint per slice (0 = unit-bounded only)
};

struct TaskProgress {
    uint32_t done = 0u;
    uint32_t total = 0u;

    uint8_t percent() const {
        if (total == 0u) return done > 0u ? 100u : 0u;
        const uint64_t pct = (static_cast<uint64_t>(done) * 100u) / total;
        return pct > 100u ? 100u : static_cast<uint8_t>(pct);
    }
};

enum class TaskState : uint8_t {
    kIdle = 0,
    kRunning = 1,
    kCompleted = 2,
    kCancelled = 3,
    kFailed = 4,
};

// Single-threaded, zero-heap cooperative task seam (ADR-0016).
// Tasks perform bounded incremental work per tick without blocking buttons, network, or WDT.
class ICooperativeTask {
public:
    virtual ~ICooperativeTask() = default;
    virtual const char* name() const = 0;
    virtual Status step(const TaskBudget& budget, TaskProgress& outProgress) = 0;
    virtual bool isDone() const = 0;
    virtual void cancel() = 0;
};

// Fixed-capacity single-threaded cooperative task runner (.bss-safe, zero heap).
class TaskRunner {
public:
    static constexpr size_t kMaxSlots = 2;

    bool schedule(ICooperativeTask* task, uint32_t ownerScreenGen = 0u) {
        if (!task) return false;
        for (size_t i = 0; i < kMaxSlots; ++i) {
            if (slots_[i].task == task) {
                slots_[i].ownerScreenGen = ownerScreenGen;
                slots_[i].state = TaskState::kRunning;
                return true;
            }
        }
        for (size_t i = 0; i < kMaxSlots; ++i) {
            if (slots_[i].task == nullptr) {
                slots_[i].task = task;
                slots_[i].ownerScreenGen = ownerScreenGen;
                slots_[i].state = TaskState::kRunning;
                slots_[i].lastProgress = {};
                return true;
            }
        }
        return false;
    }

    void cancelTask(ICooperativeTask* task) {
        if (!task) return;
        for (size_t i = 0; i < kMaxSlots; ++i) {
            if (slots_[i].task == task) {
                slots_[i].task->cancel();
                slots_[i] = {};
            }
        }
    }

    void cancelForScreenGen(uint32_t screenGen) {
        if (screenGen == 0u) return;
        for (size_t i = 0; i < kMaxSlots; ++i) {
            if (slots_[i].task && slots_[i].ownerScreenGen == screenGen) {
                slots_[i].task->cancel();
                slots_[i] = {};
            }
        }
    }

    void cancelAll() {
        for (size_t i = 0; i < kMaxSlots; ++i) {
            if (slots_[i].task) {
                slots_[i].task->cancel();
                slots_[i] = {};
            }
        }
    }

    bool hasPendingWork() const {
        for (size_t i = 0; i < kMaxSlots; ++i) {
            if (slots_[i].task && !slots_[i].task->isDone()) return true;
        }
        return false;
    }

    size_t activeCount() const {
        size_t n = 0;
        for (size_t i = 0; i < kMaxSlots; ++i) {
            if (slots_[i].task) ++n;
        }
        return n;
    }

    // Execute one bounded slice on the next ready task (round-robin).
    Status stepOnce(const TaskBudget& budget, TaskProgress* outProgress = nullptr) {
        for (size_t probe = 0; probe < kMaxSlots; ++probe) {
            const size_t idx = (nextIdx_ + probe) % kMaxSlots;
            Slot& slot = slots_[idx];
            if (!slot.task) continue;
            nextIdx_ = (idx + 1u) % kMaxSlots;

            if (slot.task->isDone()) {
                slot = {};
                return Status::Ok();
            }

            TaskProgress prog{};
            const Status st = slot.task->step(budget, prog);
            slot.lastProgress = prog;
            if (outProgress) *outProgress = prog;

            if (!st.ok()) {
                slot.task->cancel();
                slot = {};
                return st;
            }
            if (slot.task->isDone()) {
                slot = {};
            }
            return Status::Ok();
        }
        return Status::Ok();
    }

private:
    struct Slot {
        ICooperativeTask* task = nullptr;
        uint32_t ownerScreenGen = 0u;
        TaskState state = TaskState::kIdle;
        TaskProgress lastProgress{};
    };

    Slot slots_[kMaxSlots]{};
    size_t nextIdx_ = 0u;
};

}  // namespace core

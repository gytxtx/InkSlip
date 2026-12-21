#pragma once

#include <cstddef>
#include <cstdint>
#include <new>
#include <type_traits>
#include <utility>
#include "dialogs.h"

namespace uikit {

namespace detail {
constexpr size_t maxSize(size_t a, size_t b) { return a > b ? a : b; }
template <typename... Ts>
struct MaxSizeOf;
template <typename T>
struct MaxSizeOf<T> {
    static constexpr size_t value = sizeof(T);
};
template <typename T, typename... Rest>
struct MaxSizeOf<T, Rest...> {
    static constexpr size_t value = maxSize(sizeof(T), MaxSizeOf<Rest...>::value);
};
}  // namespace detail

// Single static zero-heap placement slot holding whichever standard Dialog is active (ADR-0008).
// Constant RAM cost equals the largest single dialog (~240 B), independent of Screen count.
class OverlaySlot {
public:
    static constexpr size_t kStorageBytes =
        detail::MaxSizeOf<ConfirmDialog, ActionSheet, OptionPicker, StepperDialog, MessageBox>::value;

    ~OverlaySlot() { dismiss(); }

    template <typename DialogT, typename... Args>
    DialogT* emplace(Args&&... args) {
        static_assert(std::is_base_of<compositor::IOverlay, DialogT>::value,
                      "OverlaySlot only accepts compositor::IOverlay types");
        static_assert(sizeof(DialogT) <= kStorageBytes, "Dialog exceeds OverlaySlot capacity");
        static_assert(alignof(DialogT) <= alignof(std::max_align_t), "Dialog alignment unsupported");
        dismiss();
        DialogT* ptr = new (storage_) DialogT(std::forward<Args>(args)...);
        active_ = ptr;
        return ptr;
    }

    void dismiss() {
        if (active_) {
            active_->~IOverlay();
            active_ = nullptr;
        }
    }

    bool hasActive() const { return active_ != nullptr; }
    compositor::IOverlay* get() const { return active_; }

private:
    alignas(std::max_align_t) uint8_t storage_[kStorageBytes]{};
    compositor::IOverlay* active_ = nullptr;
};

}  // namespace uikit

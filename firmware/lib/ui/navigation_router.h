#pragma once

#include <cstdint>

namespace ui {

enum class PageId : uint8_t {
    kModeSelect = 0,
    kReader,
    kLibrary,
    kToc,
    kReaderMenu,
    kReaderLayout,
    kClock,
    kWeather,
    kTransfer,
    kSettings,
    kJump,
    kBookInfo,
};

struct PageFrame {
    PageId page = PageId::kModeSelect;
    uint16_t focusIndex = 0;
    uint16_t scrollOffset = 0;
};

// Fixed-capacity navigation stack (zero heap allocation, preserves focus on back).
class NavigationRouter {
public:
    static constexpr uint8_t kMaxDepth = 6;

    explicit NavigationRouter(PageId root = PageId::kModeSelect);

    bool push(PageId next, uint16_t initialFocus = 0);
    // Push normally, or replace the top frame if the fixed stack is full so callers
    // never silently stay on an unrelated page.
    void pushOrReplace(PageId next, uint16_t initialFocus = 0) {
        if (!push(next, initialFocus)) {
            stack_[depth_ - 1] = {next, initialFocus, 0};
        }
    }
    // Switching books replaces the previous reading flow, never stacks another copy.
    void showReader() {
        if (stack_[0].page == PageId::kModeSelect) {
            depth_ = 1;
            push(PageId::kReader);
        } else {
            resetTo(PageId::kReader);
        }
    }
    bool pop();
    void resetTo(PageId root, uint16_t initialFocus = 0);

    PageFrame& current();
    const PageFrame& current() const;
    uint8_t depth() const { return depth_; }
    bool canPop() const { return depth_ > 1; }

private:
    PageFrame stack_[kMaxDepth]{};
    uint8_t depth_ = 1;
};

}  // namespace ui

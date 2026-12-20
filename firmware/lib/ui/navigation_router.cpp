#include "navigation_router.h"

namespace ui {

NavigationRouter::NavigationRouter(PageId root) {
    resetTo(root, 0);
}

bool NavigationRouter::push(PageId next, uint16_t initialFocus) {
    if (depth_ >= kMaxDepth) {
        return false;
    }
    stack_[depth_] = {next, initialFocus, 0};
    ++depth_;
    return true;
}

bool NavigationRouter::pop() {
    if (depth_ <= 1) {
        return false;
    }
    --depth_;
    return true;
}

void NavigationRouter::resetTo(PageId root, uint16_t initialFocus) {
    depth_ = 1;
    stack_[0] = {root, initialFocus, 0};
}

PageFrame& NavigationRouter::current() {
    return stack_[depth_ - 1];
}

const PageFrame& NavigationRouter::current() const {
    return stack_[depth_ - 1];
}

}  // namespace ui

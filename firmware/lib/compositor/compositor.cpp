#include "compositor.h"

namespace compositor {

void Compositor::setViewport(core::Rect viewport) {
    if (viewport_ != viewport) {
        viewport_ = viewport;
        invalidateFull(false);
    }
}

void Compositor::setScreen(ILayer* screen, bool fullRefresh) {
    screen_ = screen;
    invalidateFull(fullRefresh);
}

void Compositor::setSystemBarEnabled(bool enabled) {
    if (systemBar_.visible() == enabled) return;
    systemBar_.setEnabled(enabled);
    invalidate(systemBar_.bounds(viewport_));
}

void Compositor::updateSystemBar(const SystemBarState& state) {
    if (systemBar_.setState(state) && systemBar_.visible()) {
        invalidate(systemBar_.bounds(viewport_));
    }
}

void Compositor::setOverlay(IOverlay* overlay) {
    if (overlay_ == overlay) return;
    if (!lastOverlayBounds_.empty()) {
        invalidate(lastOverlayBounds_);
        lastOverlayBounds_ = {};
    }
    overlay_ = overlay;
    if (overlay_ && overlay_->visible()) {
        lastOverlayBounds_ = overlay_->bounds(viewport_);
        invalidate(lastOverlayBounds_);
    }
}

void Compositor::showToast(const char* message, uint32_t nowMs, uint16_t durationMs) {
    if (!lastToastBounds_.empty()) {
        invalidate(lastToastBounds_);
    }
    toast_.show(message, nowMs, durationMs);
    lastToastBounds_ = toast_.visible() ? toast_.bounds(viewport_) : core::Rect{};
    if (!lastToastBounds_.empty()) {
        invalidate(lastToastBounds_);
    }
}

void Compositor::dismissToast() {
    if (!toast_.visible()) return;
    toast_.clear();
    if (!lastToastBounds_.empty()) {
        invalidate(lastToastBounds_);
        lastToastBounds_ = {};
    }
}

void Compositor::tick(uint32_t nowMs) {
    if (toast_.tick(nowMs)) {
        if (!lastToastBounds_.empty()) {
            invalidate(lastToastBounds_);
            lastToastBounds_ = {};
        }
    }
}

void Compositor::invalidate(core::Rect rect) {
    const core::Rect clamped = rect.intersect(viewport_);
    if (!clamped.empty()) {
        dirty_ = dirty_.unite(clamped);
    }
}

void Compositor::invalidateFull(bool forceFullClean) {
    dirty_ = viewport_;
    if (forceFullClean) forceFullClean_ = true;
}

core::Rect Compositor::contentRect() const {
    const int16_t barH = SystemBar::heightFor(viewport_);
    if (!systemBar_.visible() || viewport_.h <= barH) {
        return viewport_;
    }
    return {viewport_.x, static_cast<int16_t>(viewport_.y + barH),
            viewport_.w, static_cast<int16_t>(viewport_.h - barH)};
}

core::RefreshMode Compositor::commit(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                                     core::IPanel& panel, bool portrait) {
    if (viewport_.empty()) {
        viewport_ = canvas.bounds();
    }

    // Respect framebuffer ownership while hardware panel is still busy transferring/refreshing.
    // Poll even when no new damage is pending so async dual-RAM sync completes promptly.
    if (panel.isBusy()) {
        if (!panel.pollComplete()) {
            return core::RefreshMode::kNone;
        }
        if (panel.consumeCompleteError()) {
            if (pendingAsync_) {
                dirty_ = dirty_.unite(submittedDirty_);
                forceFullClean_ = forceFullClean_ || submittedForceFull_;
                scheduler_.setPartialCount(submittedPartialCount_);
                pendingAsync_ = false;
            }
            ++flushFailureCount_;
            lastFlushStatus_ = core::Status::Fail(core::ErrorCode::kTimeout);
            return core::RefreshMode::kNone;
        }
        pendingAsync_ = false;
    }

    if (dirty_.empty() && !forceFullClean_) {
        return core::RefreshMode::kNone;
    }

    const core::Rect prevDirty = dirty_;
    const bool prevForceFull = forceFullClean_;
    const uint16_t prevPartialCount = scheduler_.partialCount();

    core::Rect damage = dirty_;
    const core::RefreshMode mode = scheduler_.plan(damage, viewport_, forceFullClean_);
    dirty_ = {};
    forceFullClean_ = false;
    if (mode == core::RefreshMode::kNone || damage.empty()) {
        return core::RefreshMode::kNone;
    }

    // Track current overlay & toast rects so subsequent dismissal repairs the exact area.
    if (overlay_ && overlay_->visible()) {
        lastOverlayBounds_ = overlay_->bounds(viewport_);
    }
    if (toast_.visible()) {
        lastToastBounds_ = toast_.bounds(viewport_);
    }

    canvas.setClip(damage);
    canvas.fillRect(damage, false);

    // Bottom-up Z-Order composition: L0 Screen -> L1 SystemBar -> L2 Overlay -> L3 Toast.
    if (screen_ && screen_->visible() && screen_->bounds(viewport_).intersects(damage)) {
        screen_->render(canvas, font, viewport_, damage);
    }
    if (systemBar_.visible() && systemBar_.bounds(viewport_).intersects(damage)) {
        systemBar_.render(canvas, font, viewport_, damage);
    }
    if (overlay_ && overlay_->visible() && overlay_->bounds(viewport_).intersects(damage)) {
        overlay_->render(canvas, font, viewport_, damage);
    }
    if (toast_.visible() && toast_.bounds(viewport_).intersects(damage)) {
        toast_.render(canvas, font, viewport_, damage);
    }

    canvas.resetClip();
    if (!panel.flush(canvas.data(), canvas.physWidth(), canvas.physHeight(), portrait, mode, damage)) {
        // Preserve pending damage and scheduler state when panel submission/timeout fails (ADR-0015).
        dirty_ = dirty_.unite(prevDirty);
        forceFullClean_ = forceFullClean_ || prevForceFull;
        scheduler_.setPartialCount(prevPartialCount);
        pendingAsync_ = false;
        ++flushFailureCount_;
        lastFlushStatus_ = core::Status::Fail(core::ErrorCode::kTimeout);
        return core::RefreshMode::kNone;
    }
    if (panel.isBusy()) {
        pendingAsync_ = true;
        submittedDirty_ = prevDirty;
        submittedForceFull_ = prevForceFull;
        submittedPartialCount_ = prevPartialCount;
    } else {
        pendingAsync_ = false;
    }
    lastFlushStatus_ = core::Status::Ok();
    if (mode == core::RefreshMode::kFullClean) {
        ++fullRefreshCount_;
    } else {
        ++partialRefreshCount_;
    }
    return mode;
}

}  // namespace compositor

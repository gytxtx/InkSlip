#pragma once

#include "interfaces.h"
#include "layer.h"
#include "refresh_scheduler.h"
#include "status.h"
#include "system_bar.h"
#include "toast.h"

namespace compositor {

// Zero-extra-framebuffer 4-layer Z-Order Compositor (ADR-0008):
//   L0: Active Screen
//   L1: SystemBar (optional per-Screen)
//   L2: Active modal Overlay (Dialog / ActionSheet / Picker)
//   L3: Non-blocking Toast
class Compositor {
public:
    void setViewport(core::Rect viewport);
    core::Rect viewport() const { return viewport_; }

    // Layer bindings
    void setScreen(ILayer* screen, bool fullRefresh = true);
    void setSystemBarEnabled(bool enabled);
    void updateSystemBar(const SystemBarState& state);
    void setOverlay(IOverlay* overlay);
    IOverlay* activeOverlay() const { return overlay_; }

    void showToast(const char* message, uint32_t nowMs, uint16_t durationMs = 2000u);
    void dismissToast();
    void tick(uint32_t nowMs);

    // Damage tracking
    void invalidate(core::Rect rect);
    void invalidateFull(bool forceFullClean = false);
    bool hasDamage() const { return !dirty_.empty() || forceFullClean_; }
    core::Rect pendingDamage() const { return dirty_; }

    RefreshScheduler& scheduler() { return scheduler_; }
    const RefreshScheduler& scheduler() const { return scheduler_; }

    // Content rect below SystemBar when enabled, or full viewport when hidden.
    core::Rect contentRect() const;

    // Atomically render only layers intersecting the aligned damage rect and flush panel once.
    // On flush failure, restores pending damage and returns RefreshMode::kNone (ADR-0015).
    core::RefreshMode commit(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                             core::IPanel& panel, bool portrait = false);

    core::Status lastFlushStatus() const { return lastFlushStatus_; }
    uint32_t partialRefreshCount() const { return partialRefreshCount_; }
    uint32_t fullRefreshCount() const { return fullRefreshCount_; }
    uint32_t flushFailureCount() const { return flushFailureCount_; }

private:
    core::Rect viewport_{};
    ILayer* screen_ = nullptr;
    SystemBar systemBar_{};
    IOverlay* overlay_ = nullptr;
    core::Rect lastOverlayBounds_{};
    Toast toast_{};
    core::Rect lastToastBounds_{};

    core::Rect dirty_{};
    bool forceFullClean_ = false;
    bool pendingAsync_ = false;
    core::Rect submittedDirty_{};
    bool submittedForceFull_ = false;
    uint16_t submittedPartialCount_ = 0u;
    RefreshScheduler scheduler_{};
    core::Status lastFlushStatus_{};
    uint32_t partialRefreshCount_ = 0u;
    uint32_t fullRefreshCount_ = 0u;
    uint32_t flushFailureCount_ = 0u;
};

}  // namespace compositor

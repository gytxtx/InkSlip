#pragma once

#include "canvas.h"
#include "events.h"
#include "font_renderer.h"
#include "types.h"

namespace compositor {

// Renderable layer participating in the 4-layer Z-Order Compositor (ADR-0008).
class ILayer {
public:
    virtual ~ILayer() = default;
    virtual core::Rect bounds(core::Rect viewport) const = 0;
    virtual bool visible() const { return true; }
    virtual void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                        core::Rect viewport, core::Rect damage) = 0;
};

// Modal L2 Overlay (Dialog / ActionSheet / Picker) hosted in uikit::OverlaySlot.
class IOverlay : public ILayer {
public:
    ~IOverlay() override = default;
    // Handle a semantic Action. Returns true if the overlay's visual state changed (needs redraw).
    // When outDismissed is set to true, outResult carries the dialog outcome to deliver to the Screen.
    virtual bool onAction(core::Action action, core::DialogResultData& outResult, bool& outDismissed) = 0;
};

}  // namespace compositor

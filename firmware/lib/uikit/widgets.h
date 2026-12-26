#pragma once

#include <cstddef>
#include <cstdint>
#include "canvas.h"
#include "font_renderer.h"
#include "system_bar.h"
#include "types.h"

namespace uikit {

// Focus change result from ListView::moveFocus, carrying exact row-level damage rect (ADR-0008).
struct FocusDelta {
    core::Rect damage{};
    bool changed = false;
    bool scrolled = false;
};

struct ListItemView {
    const char* primary = nullptr;
    const char* secondary = nullptr;
    const uint8_t* icon16Pgm = nullptr;  // Optional 16x16 PROGMEM Lucide icon
    bool badge = false;                  // Draw secondary inside 0px inverted badge
    bool chevron = false;                // Draw 16x16 right chevron indicator
    bool preserveExtension = false;      // Keep file extension visible when ellipsizing primary
};

// Scrollable viewport-agnostic list widget with focus-row local dirty rects and auto scrollbar.
class ListView {
public:
    static int16_t defaultRowHeightFor(core::Rect viewport) {
        return viewport.h >= 200 ? 24 : 21;
    }

    void configure(core::Rect area, uint16_t itemCount, int16_t rowHeight = 20);

    uint16_t count() const { return count_; }
    uint16_t selected() const { return selected_; }
    uint16_t scrollTop() const { return scrollTop_; }
    uint16_t visibleRows() const { return visibleRows_; }
    core::Rect area() const { return area_; }

    core::Rect rowRect(uint16_t itemIndex) const;
    FocusDelta setSelected(uint16_t index);
    FocusDelta moveFocus(int16_t delta, bool wrap = true);

    template <typename FetchFn>
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect damage,
                FetchFn&& fetchItem) const {
        if (area_.empty() || !area_.intersects(damage)) return;
        const int16_t contentW = rowWidth();

        for (uint16_t row = 0; row < visibleRows_; ++row) {
            const uint16_t idx = static_cast<uint16_t>(scrollTop_ + row);
            if (idx >= count_) break;
            const core::Rect rr{area_.x, static_cast<int16_t>(area_.y + row * rowHeight_),
                                contentW, rowHeight_};
            if (!rr.intersects(damage)) continue;
            const ListItemView item = fetchItem(idx);
            const bool focused = (idx == selected_);
            const bool drawDivider = !focused && (idx + 1u < count_) && (row + 1u < visibleRows_);
            drawRow(canvas, font, rr, item, focused, drawDivider);
        }

        if (showScrollbar()) {
            const int16_t trackH = area_.h > 4 ? static_cast<int16_t>(area_.h - 4) : area_.h;
            // Track right edge sits flush on the shared right margin line (3px thumb: x .. x+3).
            drawScrollbar(canvas, {static_cast<int16_t>(area_.right() - marginX() - 3),
                                   static_cast<int16_t>(area_.y + 2), 3, trackH});
        }
    }

private:
    bool showScrollbar() const { return count_ > visibleRows_; }
    int16_t rowWidth() const;
    int16_t marginX() const;
    void drawRow(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect rr,
                 const ListItemView& item, bool focused, bool drawDivider) const;
    void drawScrollbar(gfx::Canvas& canvas, core::Rect track) const;

    core::Rect area_{};
    uint16_t count_ = 0;
    uint16_t selected_ = 0;
    uint16_t scrollTop_ = 0;
    uint16_t visibleRows_ = 1;
    int16_t rowHeight_ = 20;
};

struct TileItem {
    const char* label = nullptr;
    const uint8_t* icon24Pgm = nullptr;  // 24x24 PROGMEM Lucide icon
};

// Viewport-responsive icon grid (computes cols/rows dynamically from viewport Rect).
class TileGrid {
public:
    void configure(core::Rect area, uint16_t itemCount, int16_t minTileW = 54, int16_t minTileH = 44);

    uint16_t cols() const { return cols_; }
    uint16_t rows() const { return rows_; }
    uint16_t selected() const { return selected_; }
    core::Rect tileRect(uint16_t index) const;
    FocusDelta moveFocus(int16_t delta);

    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                const TileItem* items, uint16_t count, core::Rect damage) const;

private:
    core::Rect area_{};
    uint16_t count_ = 0;
    uint16_t selected_ = 0;
    uint16_t cols_ = 1;
    uint16_t rows_ = 1;
    int16_t tileW_ = 54;
    int16_t tileH_ = 44;
    int16_t gap_ = 4;
};

// 0px square-corner tile with centered 1-bit PROGMEM icon (24px or 20px) and label.
void drawModeTile(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect rect,
                  const uint8_t* iconPgm, uint8_t iconSize, const char* label, bool selected);

// Shared temperature unit strings (U+00B0 DEGREE SIGN + ASCII letter), 12px advance in mono font.
inline constexpr char kUnitCelsius[] = "\xC2\xB0" "C";

// Crisp 12px temperature unit ("°C"); later unit variants (e.g. °F) share the same path.
uint16_t drawDegreeC(gfx::Canvas& canvas, const gfx::FontRenderer& font, int16_t x, int16_t y,
                     bool black = true);

// 0px square-corner crisp 1-bit progress bar.
void drawProgressBar(gfx::Canvas& canvas, core::Rect rect, uint32_t current, uint32_t total,
                     bool black = true);

// Crisp QR card with auto-scaled integer modules and optional caption inside any Rect.
void drawQrCard(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect area,
                const char* payload, const char* caption = nullptr,
                bool invertForDarkMode = false);

// Shared vertical dotted-track + 3px crisp thumb scrollbar used by ListView and modal lists.
void drawScrollbar(gfx::Canvas& canvas, core::Rect track, uint16_t total, uint16_t visible,
                   uint16_t scrollTop, int16_t minThumbH = 10);

// Shared top header bar (SystemBar height, marginX-aligned title, optional right text or battery,
// and inset 1px divider). Used by Reader subviews and Standby screens.
void drawHeaderBar(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect viewport,
                   const char* title, const char* rightText = nullptr,
                   const compositor::BatteryIndicator* battery = nullptr);

// Centered empty/status state block (optional 24x24 Lucide icon + title + optional subtitle)
// clamped to SystemBar::marginXFor(area).
void drawEmptyState(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect area,
                    const uint8_t* icon24Pgm, const char* title, const char* subtitle = nullptr);

// Wrapped multi-line UTF-8 text block inside any Rect. Returns number of drawn lines.
uint16_t drawTextBlock(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect area,
                       const char* utf8, bool black = true, uint16_t maxLines = 16u);

}  // namespace uikit

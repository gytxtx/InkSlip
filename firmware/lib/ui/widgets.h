#pragma once

#include <cstdint>
#include "canvas.h"
#include "font_renderer.h"
#include "qr_code.h"

namespace ui {

// Layout tokens aligned with design/v1.4/README.md (296 x 128 monochrome, crisp square corners).
namespace layout {
constexpr int16_t kMarginX        = 6;
constexpr int16_t kMarginY        = 4;
constexpr int16_t kHeaderHeight   = 20;
constexpr int16_t kReaderMarginX  = 12;  // Plan C reading margin
constexpr int16_t kReaderLineStep = 18;  // Plan C baseline step (6 lines)
constexpr int16_t kStatusBarY     = 112; // Bottom status bar top
}  // namespace layout

// Header bar: left-aligned title (no 4-grid icon), optional right text, 1px divider line.
void drawHeaderBar(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                   const char* title, const char* rightText = nullptr);

// Square-corner battery icon (18x10 px) with fill percentage 0..100.
void drawBatteryIcon(gfx::Canvas& canvas, int16_t x, int16_t y, uint8_t percent,
                     bool black = true);

// Square-corner horizontal progress bar (0..100).
void drawProgressBar(gfx::Canvas& canvas, int16_t x, int16_t y, int16_t w, int16_t h,
                     uint8_t percent, bool black = true);

// Single list row with full-row rectangular inversion when selected.
void drawListRow(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                 int16_t y, int16_t h, const char* leftText,
                 const char* rightText, bool selected,
                 const gfx::FontRenderer* rightFont = nullptr);

// Square 1-bit icon (24px on home, 20px in reader menu) and centered label.
void drawModeTile(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                  int16_t x, int16_t y, int16_t w, int16_t h,
                  const uint8_t* icon, uint8_t iconSize, const char* label, bool selected);

// Reader Plan C bottom status bar: chapter, progress bar + %, time, battery.
void drawReaderStatusBar(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                         const char* chapter, uint8_t progressPct,
                         const char* timeText, uint8_t batteryPct);

// Square-corner confirmation dialog (defaults to Cancel selected for safety).
void drawConfirmDialog(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                       const char* title, const char* message,
                       const char* cancelLabel, const char* okLabel,
                       bool okSelected);

// Large bold 7-segment HH:MM clock renderer centered inside (boxX, boxY, boxW, boxH).
void drawBigClockTime(gfx::Canvas& canvas, int16_t boxX, int16_t boxY,
                      int16_t boxW, int16_t boxH, const char* timeText);

// Full-screen sleep / low-battery status card drawn before deepSleep().
void drawSleepScreen(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                     const char* title, const char* message,
                     const char* wakeHint, const char* timeText,
                     uint8_t batteryPct);

// Centered integer-scaled QR code with guaranteed white quiet zone inside box.
void drawQrCode(gfx::Canvas& canvas, int16_t boxX, int16_t boxY,
                int16_t boxW, int16_t boxH, const gfx::QrCode& qr);

}  // namespace ui

#pragma once

#include <cstdint>
#include "canvas.h"
#include "font_renderer.h"
#include "qr_code.h"
#include "sleep_note.h"

namespace ui {

// Layout tokens (296 x 128 landscape & 128 x 296 portrait monochrome, crisp 0px square corners).
namespace layout {
constexpr int16_t kMarginX        = 6;
constexpr int16_t kMarginY        = 4;
constexpr int16_t kHeaderHeight   = 20;
constexpr int16_t kReaderMarginX  = 12;
constexpr int16_t kReaderLineStep = 18;
constexpr int16_t kStatusBarY     = 112;
}  // namespace layout

struct ListRowOptions {
    const uint8_t* leftIcon = nullptr;  // 16x16 PROGMEM Lucide icon
    const gfx::FontRenderer* rightFont = nullptr;
    bool badge = false;
    bool chevron = false;
    bool hasScrollbar = false;
    int16_t marginX = layout::kMarginX;
};

struct ActionSheetItem {
    const uint8_t* icon = nullptr;  // 16x16 PROGMEM Lucide icon
    const char* label = nullptr;
    const char* rightHint = nullptr;
};

struct SleepScreenContent {
    const char* headerStatus = nullptr;
    const char* timeText = nullptr;
    uint8_t batteryPct = 0;
    const uint8_t* icon24 = nullptr;  // 24x24 PROGMEM Lucide icon
    const char* primaryTitle = nullptr;
    const char* secondaryLine = nullptr;
    bool showProgress = false;
    uint8_t progressPct = 0;
    const char* sessionText = nullptr;
    const char* wakeHint = nullptr;
};

// Orientation-aware header bar: left title, optional right text, optional battery icon+%, 1px divider.
void drawHeaderBar(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                   const char* title, const char* rightText = nullptr,
                   int16_t batteryPct = -1);

// Square-corner battery icon (18x9 px) with fill percentage 0..100.
void drawBatteryIcon(gfx::Canvas& canvas, int16_t x, int16_t y, uint8_t percent,
                     bool black = true);

// Square-corner horizontal progress bar (0..100).
void drawProgressBar(gfx::Canvas& canvas, int16_t x, int16_t y, int16_t w, int16_t h,
                     uint8_t percent, bool black = true);

// Dotted vertical right-edge scrollbar with proportional thumb (only draws when total > pageRows).
void drawScrollbar(gfx::Canvas& canvas, int16_t topY, int16_t trackH,
                   uint16_t total, uint16_t pageRows, uint16_t curPage);

// Single list row with 0px full-row rectangular inversion when selected (orientation-aware).
void drawListRow(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                 int16_t y, int16_t h, const char* leftText,
                 const char* rightText, bool selected,
                 const ListRowOptions& opts);

// Backwards-compatible overload used by existing unit tests and simple list rows.
void drawListRow(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                 int16_t y, int16_t h, const char* leftText,
                 const char* rightText, bool selected,
                 const gfx::FontRenderer* rightFont = nullptr);

// Square 1-bit PROGMEM icon (24px on home, 20px in reader menu) and centered label.
void drawModeTile(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                  int16_t x, int16_t y, int16_t w, int16_t h,
                  const uint8_t* icon, uint8_t iconSize, const char* label, bool selected);

// Reader bottom status bar (landscape & portrait): bookmark/auto-turn micro-icons, chapter, bar+%, time, battery.
void drawReaderStatusBar(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                         const char* chapter, uint8_t progressPct,
                         const char* timeText, uint8_t batteryPct,
                         bool bookmarked = false, bool autoTurnActive = false);

// 0px square-corner confirmation dialog with 3px white moat and optional 16px Lucide title icon.
void drawConfirmDialog(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                       const char* title, const char* message,
                       const char* cancelLabel, const char* okLabel,
                       bool okSelected, const uint8_t* titleIcon = nullptr);

// 0px centered overlay notice modal (preserves underlying screen context).
void drawNoticeDialog(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                      const char* title, const char* message,
                      const char* hint, const uint8_t* titleIcon = nullptr);

// 0px centered file-action popup sheet with title bar and selectable icon-led rows.
void drawActionSheet(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                     const char* title, const uint8_t* titleIcon,
                     const ActionSheetItem* items, uint8_t itemCount,
                     uint8_t focusIndex);

// Modern bold sans HH:MM clock renderer centered inside (boxX, boxY, boxW, boxH).
void drawBigClockTime(gfx::Canvas& canvas, int16_t boxX, int16_t boxY,
                      int16_t boxW, int16_t boxH, const char* timeText);

// Redesigned divider-based desktop-bookmark sleep / low-battery screen.
void drawSleepCard(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                   const SleepScreenContent& content);

// Offline bistable InkSlip memo card (title + UTF-8 wrapped body + optional QR code).
void drawSleepNoteScreen(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                         const services::SleepNote& note, const char* dateText,
                         uint8_t batteryPct, const char* defaultTitle,
                         const char* emptyHint, bool invertQr = false);

// Legacy signature wrapper for callers/tests.
void drawSleepScreen(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                     const char* title, const char* message,
                     const char* wakeHint, const char* timeText,
                     uint8_t batteryPct);

// Centered integer-scaled QR code with guaranteed white quiet zone inside box.
void drawQrCode(gfx::Canvas& canvas, int16_t boxX, int16_t boxY,
                int16_t boxW, int16_t boxH, const gfx::QrCode& qr);

// Weather condition code / text -> Lucide PROGMEM icon helpers.
const uint8_t* weatherIcon24(const char* condition);
const uint8_t* weatherIcon16(const char* condition);
const uint8_t* weatherIcon24ByCode(uint8_t condCode, const char* fallbackCondition = nullptr);
const uint8_t* weatherIcon16ByCode(uint8_t condCode, const char* fallbackCondition = nullptr);

}  // namespace ui

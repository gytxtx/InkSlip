#include "dialogs.h"
#include "display_numerals.h"
#include "widgets.h"

#include <cstdio>

namespace uikit {

namespace {

constexpr int16_t kModalMoat = 3;
constexpr int16_t kHeaderDivY = 22;
constexpr int16_t kDialogPadX = 8;
constexpr int16_t kRowFrameInset = 4;

// Returns the outer bounds INCLUDING the 3px white moat so Compositor damage & dismissal
// stay byte-for-byte identical between partial and full redraws (ADR-0008, ADR-0022).
core::Rect centeredDialogBox(core::Rect viewport, int16_t prefW, int16_t prefH) {
    const int16_t scaledPrefW = viewport.w >= 360 ? static_cast<int16_t>(prefW + 64) : prefW;
    const int16_t outerPrefW = static_cast<int16_t>(scaledPrefW + kModalMoat * 2);
    const int16_t outerPrefH = static_cast<int16_t>(prefH + kModalMoat * 2);
    const int16_t maxW = static_cast<int16_t>(viewport.w - 8);
    const int16_t maxH = static_cast<int16_t>(viewport.h - 6);
    const int16_t w = outerPrefW < maxW ? outerPrefW : (maxW > 64 ? maxW : viewport.w);
    const int16_t h = outerPrefH < maxH ? outerPrefH : (maxH > 48 ? maxH : viewport.h);
    return {
        static_cast<int16_t>(viewport.x + (viewport.w - w) / 2),
        static_cast<int16_t>(viewport.y + (viewport.h - h) / 2),
        w,
        h,
    };
}

// Draws 3px white moat + 2px crisp 0px black frame + white title bar (optional 16x16 icon + right counter) + 1px divider.
// Returns the inner frame rect (box.inset(kModalMoat)).
core::Rect drawDialogFrame(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect outerBox,
                           const char* title, const uint8_t* titleIcon16Pgm = nullptr,
                           const char* rightTag = nullptr, bool preserveTitleExt = false) {
    canvas.fillRect(outerBox, false);
    const core::Rect frame = outerBox.inset(kModalMoat);
    if (frame.w < 12 || frame.h < 12) return frame;

    canvas.drawRect(frame, true);
    canvas.drawRect(frame.inset(1), true);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);

    int16_t rightLimit = static_cast<int16_t>(frame.right() - kDialogPadX);
    if (rightTag && rightTag[0]) {
        const uint16_t rw = font.measureText(rightTag);
        const int16_t rx = static_cast<int16_t>(rightLimit - static_cast<int16_t>(rw));
        if (rx > frame.x + 36) {
            font.drawText(canvas, rx, static_cast<int16_t>(frame.y + 6), rightTag, true);
            rightLimit = static_cast<int16_t>(rx - 6);
        }
    }

    int16_t tx = static_cast<int16_t>(frame.x + kDialogPadX);
    if (titleIcon16Pgm) {
        canvas.drawBitmap1BppProgmem(tx, static_cast<int16_t>(frame.y + 4), titleIcon16Pgm, 16, 16, true);
        tx = static_cast<int16_t>(tx + 20);
    }
    if (title && title[0]) {
        const int16_t maxW = static_cast<int16_t>(rightLimit - tx);
        if (maxW > 8) {
            if (preserveTitleExt) {
                font.drawTextEllipsisKeepExt(canvas, tx, static_cast<int16_t>(frame.y + 6),
                                             static_cast<uint16_t>(maxW), title, true);
            } else {
                font.drawTextEllipsis(canvas, tx, static_cast<int16_t>(frame.y + 6),
                                      static_cast<uint16_t>(maxW), title, true);
            }
        }
    }
    if (frame.w > 12) {
        canvas.drawHLine(frame.x, static_cast<int16_t>(frame.y + kHeaderDivY), frame.w, true);
    }
    font.setTargetPixelSize(prevPx);
    return frame;
}

struct ModalListLayout {
    core::Rect frame{};
    core::Rect scrollTrack{};
    int16_t bodyY = 0;
    int16_t rowX = 0;
    int16_t rowW = 0;
    int16_t contentLeft = 0;
    int16_t contentRight = 0;
    uint8_t maxVis = 1;
    bool showScroll = false;
};

// Shared scrollable modal chrome used by ActionSheet and OptionPicker.
// Aligns row content and scrollbar right edge with the dialog header's kDialogPadX vertical grid.
ModalListLayout prepareModalList(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                                 core::Rect outer, const char* title, const uint8_t* titleIcon,
                                 int16_t rowH, uint8_t count, uint8_t selected, uint8_t& scrollTop,
                                 bool preserveTitleExt = false) {
    ModalListLayout ml{};
    const core::Rect innerPreview = outer.inset(kModalMoat);
    ml.bodyY = static_cast<int16_t>(innerPreview.y + kHeaderDivY + 4);
    const int16_t availH = static_cast<int16_t>(innerPreview.bottom() - 4 - ml.bodyY);
    ml.maxVis = static_cast<uint8_t>(availH / rowH > 0 ? availH / rowH : 1);
    ml.showScroll = count > ml.maxVis;

    char countTag[12]{};
    if (ml.showScroll) {
        std::snprintf(countTag, sizeof(countTag), "%u/%u",
                      static_cast<unsigned>(selected + 1u), static_cast<unsigned>(count));
    }
    ml.frame = drawDialogFrame(canvas, font, outer, title, titleIcon,
                               ml.showScroll ? countTag : nullptr, preserveTitleExt);

    if (selected < scrollTop) scrollTop = selected;
    if (selected >= scrollTop + ml.maxVis) scrollTop = static_cast<uint8_t>(selected - ml.maxVis + 1u);

    ml.rowX = static_cast<int16_t>(ml.frame.x + kRowFrameInset);
    ml.contentLeft = static_cast<int16_t>(ml.frame.x + kDialogPadX);
    if (ml.showScroll) {
        // 3px scrollbar thumb sits flush on frame.right() - kDialogPadX, matching header rightTag.
        const int16_t trackX = static_cast<int16_t>(ml.frame.right() - kDialogPadX - 3);
        ml.scrollTrack = {trackX, ml.bodyY, 3, static_cast<int16_t>(ml.maxVis * rowH)};
        const int16_t rowRight = static_cast<int16_t>(trackX - 3);
        ml.rowW = static_cast<int16_t>(rowRight > ml.rowX ? rowRight - ml.rowX : 1);
        ml.contentRight = static_cast<int16_t>(rowRight - 2);
    } else {
        const int16_t rowRight = static_cast<int16_t>(ml.frame.right() - kRowFrameInset);
        ml.rowW = static_cast<int16_t>(rowRight > ml.rowX ? rowRight - ml.rowX : 1);
        ml.contentRight = static_cast<int16_t>(ml.frame.right() - kDialogPadX);
    }
    return ml;
}

void drawButton(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect r,
                const char* label, bool focused) {
    canvas.fillRect(r, focused);
    canvas.drawRect(r, true);
    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    font.drawTextCentered(canvas, static_cast<int16_t>(r.x + 2),
                          static_cast<int16_t>(r.y + (r.h - 12) / 2),
                          static_cast<uint16_t>(r.w > 4 ? r.w - 4 : r.w),
                          label, !focused);
    font.setTargetPixelSize(prevPx);
}

}  // namespace

// --- 1. ConfirmDialog ---
ConfirmDialog::ConfirmDialog(uint16_t requestId, const char* title, const char* message,
                             const char* cancelLabel, const char* okLabel, bool defaultConfirm,
                             const uint8_t* titleIcon16Pgm)
    : requestId_(requestId), focusConfirm_(defaultConfirm), titleIcon_(titleIcon16Pgm) {
    std::snprintf(title_, sizeof(title_), "%s", title ? title : "");
    std::snprintf(message_, sizeof(message_), "%s", message ? message : "");
    std::snprintf(cancelLabel_, sizeof(cancelLabel_), "%s", cancelLabel ? cancelLabel : "Cancel");
    std::snprintf(okLabel_, sizeof(okLabel_), "%s", okLabel ? okLabel : "OK");
}

core::Rect ConfirmDialog::bounds(core::Rect viewport) const {
    return centeredDialogBox(viewport, 224, viewport.h >= 200 ? 112 : 92);
}

void ConfirmDialog::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                           core::Rect viewport, core::Rect /*damage*/) {
    const core::Rect frame = drawDialogFrame(canvas, font, bounds(viewport), title_, titleIcon_);
    const bool large = viewport.h >= 200;
    const int16_t btnH = large ? 22 : 18;
    const int16_t btnBottomPad = large ? 8 : 6;
    const int16_t btnY = static_cast<int16_t>(frame.bottom() - btnBottomPad - btnH);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    const core::Rect body{static_cast<int16_t>(frame.x + 8),
                          static_cast<int16_t>(frame.y + kHeaderDivY + (large ? 8 : 5)),
                          static_cast<int16_t>(frame.w - 16),
                          static_cast<int16_t>(btnY - (frame.y + kHeaderDivY + (large ? 12 : 8)))};
    drawTextBlock(canvas, font, body, message_, true, large ? 4 : 3);
    font.setTargetPixelSize(prevPx);

    const int16_t btnW = static_cast<int16_t>((frame.w - kDialogPadX * 3) / 2);
    drawButton(canvas, font, {static_cast<int16_t>(frame.x + kDialogPadX), btnY, btnW, btnH},
               cancelLabel_, !focusConfirm_);
    drawButton(canvas, font,
               {static_cast<int16_t>(frame.right() - kDialogPadX - btnW), btnY, btnW, btnH},
               okLabel_, focusConfirm_);
}

bool ConfirmDialog::onAction(core::Action action, core::DialogResultData& outResult, bool& outDismissed) {
    outDismissed = false;
    switch (action) {
        case core::Action::kPrev:
        case core::Action::kNext:
            focusConfirm_ = !focusConfirm_;
            return true;
        case core::Action::kConfirm:
            outDismissed = true;
            outResult = {requestId_, focusConfirm_ ? int16_t(1) : int16_t(0), focusConfirm_};
            return true;
        case core::Action::kBack:
        case core::Action::kHome:
            outDismissed = true;
            outResult = {requestId_, 0, false};
            return true;
        default:
            return false;
    }
}

// --- 2. ActionSheet ---
ActionSheet::ActionSheet(uint16_t requestId, const char* title,
                         const char* const* items, uint8_t count, uint8_t initialIndex,
                         const uint8_t* titleIcon16Pgm,
                         const uint8_t* const* itemIcons16Pgm,
                         const char* const* itemHints,
                         bool preserveTitleExtension)
    : requestId_(requestId),
      count_(count > kMaxItems ? kMaxItems : count),
      selected_(count_ > 0u && initialIndex < count_ ? initialIndex : 0u),
      preserveTitleExt_(preserveTitleExtension),
      titleIcon_(titleIcon16Pgm) {
    std::snprintf(title_, sizeof(title_), "%s", title ? title : "");
    for (uint8_t i = 0; i < count_; ++i) {
        std::snprintf(items_[i], sizeof(items_[i]), "%s", items && items[i] ? items[i] : "");
        itemIcons_[i] = itemIcons16Pgm ? itemIcons16Pgm[i] : nullptr;
        std::snprintf(hints_[i], sizeof(hints_[i]), "%s",
                      itemHints && itemHints[i] ? itemHints[i] : "");
    }
}

core::Rect ActionSheet::bounds(core::Rect viewport) const {
    const int16_t rowH = viewport.h >= 200 ? 22 : 20;
    const int16_t maxRows = viewport.h >= 200 ? 6 : 4;
    const int16_t rows = count_ > maxRows ? maxRows : count_;
    const int16_t h = static_cast<int16_t>(kHeaderDivY + 10 + rows * rowH);
    return centeredDialogBox(viewport, 212, h);
}

void ActionSheet::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                         core::Rect viewport, core::Rect /*damage*/) {
    const int16_t rowH = viewport.h >= 200 ? 22 : 20;
    const ModalListLayout ml = prepareModalList(canvas, font, bounds(viewport), title_, titleIcon_,
                                                rowH, count_, selected_, scrollTop_, preserveTitleExt_);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    for (uint8_t row = 0; row < ml.maxVis && (scrollTop_ + row) < count_; ++row) {
        const uint8_t idx = static_cast<uint8_t>(scrollTop_ + row);
        const core::Rect rr{ml.rowX, static_cast<int16_t>(ml.bodyY + row * rowH), ml.rowW, rowH};
        const bool focused = (idx == selected_);
        const bool ink = !focused;
        canvas.fillRect(rr, focused);

        int16_t tx = ml.contentLeft;
        if (itemIcons_[idx]) {
            canvas.drawBitmap1BppProgmem(tx, static_cast<int16_t>(rr.y + (rr.h - 16) / 2),
                                         itemIcons_[idx], 16, 16, ink);
            tx = static_cast<int16_t>(tx + 20);
        }
        int16_t rightLimit = ml.contentRight;
        const int16_t textY = static_cast<int16_t>(rr.y + (rr.h - 12) / 2);
        if (hints_[idx][0]) {
            const uint16_t hw = font.measureText(hints_[idx]);
            const int16_t hx = static_cast<int16_t>(rightLimit - static_cast<int16_t>(hw));
            if (hx > tx + 16) {
                font.drawText(canvas, hx, textY, hints_[idx], ink);
                rightLimit = static_cast<int16_t>(hx - 6);
            }
        }
        if (rightLimit > tx) {
            font.drawTextEllipsis(canvas, tx, textY, static_cast<uint16_t>(rightLimit - tx),
                                  items_[idx], ink);
        }
    }
    if (ml.showScroll) {
        uikit::drawScrollbar(canvas, ml.scrollTrack, count_, ml.maxVis, scrollTop_, 8);
    }
    font.setTargetPixelSize(prevPx);
}

bool ActionSheet::onAction(core::Action action, core::DialogResultData& outResult, bool& outDismissed) {
    outDismissed = false;
    if (count_ == 0u) {
        outDismissed = true;
        outResult = {requestId_, -1, false};
        return true;
    }
    switch (action) {
        case core::Action::kPrev:
            selected_ = static_cast<uint8_t>((selected_ + count_ - 1u) % count_);
            return true;
        case core::Action::kNext:
            selected_ = static_cast<uint8_t>((selected_ + 1u) % count_);
            return true;
        case core::Action::kConfirm:
            outDismissed = true;
            outResult = {requestId_, static_cast<int16_t>(selected_), true};
            return true;
        case core::Action::kBack:
        case core::Action::kHome:
            outDismissed = true;
            outResult = {requestId_, -1, false};
            return true;
        default:
            return false;
    }
}

// --- 3. OptionPicker ---
OptionPicker::OptionPicker(uint16_t requestId, const char* title,
                           const char* const* options, uint8_t count, uint8_t activeIndex)
    : requestId_(requestId),
      count_(count > kMaxOptions ? kMaxOptions : count),
      active_(count_ > 0u && activeIndex < count_ ? activeIndex : 0u),
      selected_(active_) {
    std::snprintf(title_, sizeof(title_), "%s", title ? title : "");
    for (uint8_t i = 0; i < count_; ++i) {
        std::snprintf(options_[i], sizeof(options_[i]), "%s", options && options[i] ? options[i] : "");
    }
}

core::Rect OptionPicker::bounds(core::Rect viewport) const {
    const int16_t rowH = viewport.h >= 200 ? 20 : 18;
    const int16_t maxRows = viewport.h >= 200 ? 8 : 4;
    const int16_t rows = count_ > maxRows ? maxRows : count_;
    const int16_t h = static_cast<int16_t>(kHeaderDivY + 10 + rows * rowH);
    return centeredDialogBox(viewport, 212, h);
}

void OptionPicker::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                          core::Rect viewport, core::Rect /*damage*/) {
    const int16_t rowH = viewport.h >= 200 ? 20 : 18;
    const ModalListLayout ml = prepareModalList(canvas, font, bounds(viewport), title_, nullptr,
                                                rowH, count_, selected_, scrollTop_);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    for (uint8_t row = 0; row < ml.maxVis && (scrollTop_ + row) < count_; ++row) {
        const uint8_t idx = static_cast<uint8_t>(scrollTop_ + row);
        const core::Rect rr{ml.rowX, static_cast<int16_t>(ml.bodyY + row * rowH), ml.rowW, rowH};
        const bool focused = (idx == selected_);
        const bool ink = !focused;
        canvas.fillRect(rr, focused);

        // Crisp 0px geometric 8x8 radio indicator aligned with the dialog title margin.
        const int16_t radioX = ml.contentLeft;
        const int16_t radioY = static_cast<int16_t>(rr.y + (rr.h - 8) / 2);
        canvas.drawRect(radioX, radioY, 8, 8, ink);
        if (idx == active_) {
            canvas.fillRect(static_cast<int16_t>(radioX + 2),
                            static_cast<int16_t>(radioY + 2), 4, 4, ink);
        }

        const int16_t tx = static_cast<int16_t>(radioX + 13);
        const int16_t maxW = static_cast<int16_t>(ml.contentRight - tx);
        if (maxW > 8) {
            font.drawTextEllipsis(canvas, tx, static_cast<int16_t>(rr.y + (rr.h - 12) / 2),
                                  static_cast<uint16_t>(maxW), options_[idx], ink);
        }
    }
    if (ml.showScroll) {
        uikit::drawScrollbar(canvas, ml.scrollTrack, count_, ml.maxVis, scrollTop_, 8);
    }
    font.setTargetPixelSize(prevPx);
}

bool OptionPicker::onAction(core::Action action, core::DialogResultData& outResult, bool& outDismissed) {
    outDismissed = false;
    if (count_ == 0u) {
        outDismissed = true;
        outResult = {requestId_, -1, false};
        return true;
    }
    switch (action) {
        case core::Action::kPrev:
            selected_ = static_cast<uint8_t>((selected_ + count_ - 1u) % count_);
            return true;
        case core::Action::kNext:
            selected_ = static_cast<uint8_t>((selected_ + 1u) % count_);
            return true;
        case core::Action::kConfirm:
            outDismissed = true;
            outResult = {requestId_, static_cast<int16_t>(selected_), true};
            return true;
        case core::Action::kBack:
        case core::Action::kHome:
            outDismissed = true;
            outResult = {requestId_, static_cast<int16_t>(active_), false};
            return true;
        default:
            return false;
    }
}

// --- 4. StepperDialog ---
namespace {
void formatStepperValue(char* out, size_t cap, int16_t v, StepperFormat fmt, bool utcPrefix) {
    if (fmt == StepperFormat::kUtcOffset) {
        const unsigned mag = v < 0 ? static_cast<unsigned>(-v) : static_cast<unsigned>(v);
        const char sign = v < 0 ? '-' : '+';
        if (utcPrefix) {
            std::snprintf(out, cap, "UTC%c%02u:%02u", sign, mag / 60u, mag % 60u);
        } else {
            std::snprintf(out, cap, "%c%02u:%02u", sign, mag / 60u, mag % 60u);
        }
    } else if (fmt == StepperFormat::kSigned && v > 0) {
        std::snprintf(out, cap, "+%d", static_cast<int>(v));
    } else {
        std::snprintf(out, cap, "%d", static_cast<int>(v));
    }
}
}  // namespace

StepperDialog::StepperDialog(uint16_t requestId, const char* title,
                             int16_t initialValue, int16_t minVal, int16_t maxVal,
                             int16_t step, const char* unit, StepperFormat format)
    : requestId_(requestId),
      value_(initialValue),
      min_(minVal),
      max_(maxVal >= minVal ? maxVal : minVal),
      step_(step > 0 ? step : 1),
      baseStep_(step > 0 ? step : 1),
      format_(format) {
    if (value_ < min_) value_ = min_;
    if (value_ > max_) value_ = max_;
    std::snprintf(title_, sizeof(title_), "%s", title ? title : "");
    std::snprintf(unit_, sizeof(unit_), "%s", unit ? unit : "");
}

core::Rect StepperDialog::bounds(core::Rect viewport) const {
    return centeredDialogBox(viewport, 212, viewport.h >= 200 ? 104 : 90);
}

void StepperDialog::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                           core::Rect viewport, core::Rect /*damage*/) {
    char stepLabel[8]{};
    if (format_ == StepperFormat::kPageNumber || step_ != baseStep_) {
        std::snprintf(stepLabel, sizeof(stepLabel), "x%d", static_cast<int>(step_));
    }
    const core::Rect frame = drawDialogFrame(canvas, font, bounds(viewport), title_, nullptr, stepLabel);
    const bool large = viewport.h >= 200;

    char numBuf[16];
    formatStepperValue(numBuf, sizeof(numBuf), value_, format_, true);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);

    const uint16_t numW = gfx::measureDisplayNumerals(numBuf, gfx::DisplayNumeralSize::kMedium);
    const uint8_t numH = gfx::displayNumeralsHeight(gfx::DisplayNumeralSize::kMedium);
    const uint16_t unitW = unit_[0] ? font.measureText(unit_) : 0u;
    const uint16_t totalW = static_cast<uint16_t>(numW + (unitW > 0u ? (4u + unitW) : 0u));

    const int16_t barY = static_cast<int16_t>(frame.bottom() - (large ? 22 : 18));
    const int16_t valZoneTop = static_cast<int16_t>(frame.y + kHeaderDivY + 2);
    const int16_t valZoneH = static_cast<int16_t>(barY - valZoneTop - 4);
    const int16_t valY = static_cast<int16_t>(valZoneTop + (valZoneH - static_cast<int16_t>(numH)) / 2);
    const int16_t valX = static_cast<int16_t>(frame.x + (frame.w - static_cast<int16_t>(totalW)) / 2);

    gfx::drawDisplayNumerals(canvas, valX, valY, numBuf, gfx::DisplayNumeralSize::kMedium, true);
    if (unitW > 0u) {
        font.drawText(canvas, static_cast<int16_t>(valX + static_cast<int16_t>(numW) + 4),
                      static_cast<int16_t>(valY + static_cast<int16_t>(numH) - 12), unit_, true);
    }

    // Crisp left/right step indicators, hidden at min/max bounds for immediate feedback.
    const int16_t arrowY = static_cast<int16_t>(valY + (static_cast<int16_t>(numH) - 12) / 2);
    if (value_ > min_) {
        font.drawText(canvas, static_cast<int16_t>(frame.x + 12), arrowY, "<", true);
    }
    if (value_ < max_) {
        const uint16_t gw = font.measureText(">");
        font.drawText(canvas, static_cast<int16_t>(frame.right() - 12 - static_cast<int16_t>(gw)),
                      arrowY, ">", true);
    }

    // Min/max labels flanking the progress bar, aligned with the header's 8px inner margin.
    char minStr[12];
    char maxStr[12];
    formatStepperValue(minStr, sizeof(minStr), min_, format_, false);
    formatStepperValue(maxStr, sizeof(maxStr), max_, format_, false);
    const uint16_t minW = font.measureText(minStr);
    const uint16_t maxW = font.measureText(maxStr);
    const int16_t labelY = static_cast<int16_t>(barY - 2);
    font.drawText(canvas, static_cast<int16_t>(frame.x + 8), labelY, minStr, true);
    font.drawText(canvas, static_cast<int16_t>(frame.right() - 8 - static_cast<int16_t>(maxW)),
                  labelY, maxStr, true);

    const int16_t barX = static_cast<int16_t>(frame.x + 12 + static_cast<int16_t>(minW));
    const int16_t barEnd = static_cast<int16_t>(frame.right() - 12 - static_cast<int16_t>(maxW));
    if (barEnd > barX + 16) {
        const core::Rect bar{barX, barY, static_cast<int16_t>(barEnd - barX), 8};
        const uint32_t span = static_cast<uint32_t>(static_cast<int32_t>(max_) - static_cast<int32_t>(min_));
        const uint32_t cur = static_cast<uint32_t>(static_cast<int32_t>(value_) - static_cast<int32_t>(min_));
        drawProgressBar(canvas, bar, cur, span > 0u ? span : 1u, true);
    }
    font.setTargetPixelSize(prevPx);
}

bool StepperDialog::onAction(core::Action action, core::DialogResultData& outResult, bool& outDismissed) {
    outDismissed = false;
    switch (action) {
        case core::Action::kQuickHold: {
            if (format_ == StepperFormat::kPageNumber) {
                step_ = step_ >= 1000 || step_ * 10 > max_ ? 1 : static_cast<int16_t>(step_ * 10);
                return true;
            }
            const int32_t span = static_cast<int32_t>(max_) - static_cast<int32_t>(min_);
            if (span / baseStep_ < 20) return false;
            const int32_t fast = static_cast<int32_t>(baseStep_) * 10;
            step_ = (step_ == baseStep_ && fast <= span) ? static_cast<int16_t>(fast) : baseStep_;
            return true;
        }
        case core::Action::kPrev: {
            if (min_ == max_) return false;
            if (value_ == min_) {
                if (format_ == StepperFormat::kPageNumber) return false;
                value_ = max_;
                return true;
            }
            const int32_t next = static_cast<int32_t>(value_) - step_;
            value_ = next < min_ ? min_ : static_cast<int16_t>(next);
            return true;
        }
        case core::Action::kNext: {
            if (min_ == max_) return false;
            if (value_ == max_) {
                if (format_ == StepperFormat::kPageNumber) return false;
                value_ = min_;
                return true;
            }
            const int32_t next = static_cast<int32_t>(value_) + step_;
            value_ = next > max_ ? max_ : static_cast<int16_t>(next);
            return true;
        }
        case core::Action::kConfirm:
            outDismissed = true;
            outResult = {requestId_, value_, true};
            return true;
        case core::Action::kBack:
        case core::Action::kHome:
            outDismissed = true;
            outResult = {requestId_, value_, false};
            return true;
        default:
            return false;
    }
}

// --- 5. MessageBox ---
MessageBox::MessageBox(uint16_t requestId, const char* title, const char* body,
                       const char* okLabel, const uint8_t* titleIcon16Pgm)
    : requestId_(requestId), titleIcon_(titleIcon16Pgm) {
    std::snprintf(title_, sizeof(title_), "%s", title ? title : "");
    std::snprintf(body_, sizeof(body_), "%s", body ? body : "");
    std::snprintf(okLabel_, sizeof(okLabel_), "%s", okLabel ? okLabel : "OK");
}

core::Rect MessageBox::bounds(core::Rect viewport) const {
    return centeredDialogBox(viewport, 228, viewport.h >= 200 ? 116 : 94);
}

void MessageBox::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                        core::Rect viewport, core::Rect /*damage*/) {
    const core::Rect frame = drawDialogFrame(canvas, font, bounds(viewport), title_, titleIcon_);
    const bool large = viewport.h >= 200;
    const int16_t btnH = large ? 22 : 18;
    const int16_t btnBottomPad = large ? 8 : 6;
    const int16_t btnY = static_cast<int16_t>(frame.bottom() - btnBottomPad - btnH);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    const core::Rect body{static_cast<int16_t>(frame.x + 8),
                          static_cast<int16_t>(frame.y + kHeaderDivY + (large ? 8 : 5)),
                          static_cast<int16_t>(frame.w - 16),
                          static_cast<int16_t>(btnY - (frame.y + kHeaderDivY + (large ? 12 : 8)))};
    drawTextBlock(canvas, font, body, body_, true, large ? 5 : 4);
    font.setTargetPixelSize(prevPx);

    const int16_t btnW = large ? 88 : 76;
    drawButton(canvas, font,
               {static_cast<int16_t>(frame.x + (frame.w - btnW) / 2), btnY, btnW, btnH},
               okLabel_, true);
}

bool MessageBox::onAction(core::Action action, core::DialogResultData& outResult, bool& outDismissed) {
    outDismissed = false;
    if (action == core::Action::kConfirm || action == core::Action::kBack ||
        action == core::Action::kHome) {
        outDismissed = true;
        outResult = {requestId_, 1, action == core::Action::kConfirm};
        return true;
    }
    return false;
}

}  // namespace uikit

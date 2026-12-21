#include "dialogs.h"
#include "widgets.h"

#include <cstdio>

namespace uikit {

namespace {

constexpr int16_t kModalMoat = 3;
constexpr int16_t kHeaderDivY = 22;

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

// Draws 3px white moat + 2px crisp 0px black frame + white title bar (optional 16x16 icon) + 1px divider.
// Returns the inner frame rect (box.inset(kModalMoat)).
core::Rect drawDialogFrame(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect outerBox,
                           const char* title, const uint8_t* titleIcon16Pgm = nullptr) {
    canvas.fillRect(outerBox, false);
    const core::Rect frame = outerBox.inset(kModalMoat);
    if (frame.w < 12 || frame.h < 12) return frame;

    canvas.drawRect(frame, true);
    canvas.drawRect(frame.inset(1), true);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);

    int16_t tx = static_cast<int16_t>(frame.x + 8);
    if (titleIcon16Pgm) {
        canvas.drawBitmap1BppProgmem(tx, static_cast<int16_t>(frame.y + 4), titleIcon16Pgm, 16, 16, true);
        tx = static_cast<int16_t>(tx + 20);
    }
    if (title && title[0]) {
        const int16_t maxW = static_cast<int16_t>(frame.right() - 8 - tx);
        if (maxW > 8) {
            font.drawTextEllipsis(canvas, tx, static_cast<int16_t>(frame.y + 6),
                                  static_cast<uint16_t>(maxW), title, true);
        }
    }
    if (frame.w > 12) {
        canvas.drawHLine(static_cast<int16_t>(frame.x + 6),
                         static_cast<int16_t>(frame.y + kHeaderDivY),
                         static_cast<int16_t>(frame.w - 12), true);
    }
    font.setTargetPixelSize(prevPx);
    return frame;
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
    return centeredDialogBox(viewport, 224, 92);
}

void ConfirmDialog::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                           core::Rect viewport, core::Rect /*damage*/) {
    const core::Rect frame = drawDialogFrame(canvas, font, bounds(viewport), title_, titleIcon_);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    const core::Rect body{static_cast<int16_t>(frame.x + 8),
                          static_cast<int16_t>(frame.y + kHeaderDivY + 5),
                          static_cast<int16_t>(frame.w - 16),
                          static_cast<int16_t>(frame.h - kHeaderDivY - 32)};
    drawTextBlock(canvas, font, body, message_, true, 3);
    font.setTargetPixelSize(prevPx);

    const int16_t btnW = static_cast<int16_t>((frame.w - 24) / 2);
    const int16_t btnY = static_cast<int16_t>(frame.bottom() - 24);
    drawButton(canvas, font, {static_cast<int16_t>(frame.x + 8), btnY, btnW, 18},
               cancelLabel_, !focusConfirm_);
    drawButton(canvas, font, {static_cast<int16_t>(frame.x + 16 + btnW), btnY, btnW, 18},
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
                         const char* const* itemHints)
    : requestId_(requestId),
      count_(count > kMaxItems ? kMaxItems : count),
      selected_(count_ > 0u && initialIndex < count_ ? initialIndex : 0u),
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
    const int16_t h = static_cast<int16_t>(kHeaderDivY + 10 + count_ * 20);
    return centeredDialogBox(viewport, 212, h);
}

void ActionSheet::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                         core::Rect viewport, core::Rect /*damage*/) {
    const core::Rect frame = drawDialogFrame(canvas, font, bounds(viewport), title_, titleIcon_);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    const int16_t rowH = 20;
    const int16_t bodyY = static_cast<int16_t>(frame.y + kHeaderDivY + 4);
    const int16_t availH = static_cast<int16_t>(frame.bottom() - 4 - bodyY);
    const uint8_t maxVis = static_cast<uint8_t>(availH / rowH > 0 ? availH / rowH : 1);
    const uint8_t start = selected_ >= maxVis ? static_cast<uint8_t>(selected_ - maxVis + 1u) : 0u;

    for (uint8_t row = 0; row < maxVis && (start + row) < count_; ++row) {
        const uint8_t idx = static_cast<uint8_t>(start + row);
        const core::Rect rr{static_cast<int16_t>(frame.x + 5),
                            static_cast<int16_t>(bodyY + row * rowH),
                            static_cast<int16_t>(frame.w - 10), rowH};
        const bool focused = (idx == selected_);
        const bool ink = !focused;
        canvas.fillRect(rr, focused);

        int16_t tx = static_cast<int16_t>(rr.x + 5);
        if (itemIcons_[idx]) {
            canvas.drawBitmap1BppProgmem(tx, static_cast<int16_t>(rr.y + (rr.h - 16) / 2),
                                         itemIcons_[idx], 16, 16, ink);
            tx = static_cast<int16_t>(tx + 20);
        }
        int16_t rightLimit = static_cast<int16_t>(rr.right() - 5);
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
    const int16_t maxRows = viewport.h >= 200 ? 8 : 4;
    const int16_t rows = count_ > maxRows ? maxRows : count_;
    const int16_t h = static_cast<int16_t>(kHeaderDivY + 10 + rows * 18);
    return centeredDialogBox(viewport, 212, h);
}

void OptionPicker::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                          core::Rect viewport, core::Rect /*damage*/) {
    const core::Rect frame = drawDialogFrame(canvas, font, bounds(viewport), title_);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    const int16_t rowH = 18;
    const int16_t bodyY = static_cast<int16_t>(frame.y + kHeaderDivY + 4);
    const int16_t availH = static_cast<int16_t>(frame.bottom() - 4 - bodyY);
    const uint8_t maxVis = static_cast<uint8_t>(availH / rowH > 0 ? availH / rowH : 1);
    if (selected_ < scrollTop_) scrollTop_ = selected_;
    if (selected_ >= scrollTop_ + maxVis) scrollTop_ = static_cast<uint8_t>(selected_ - maxVis + 1u);

    for (uint8_t row = 0; row < maxVis && (scrollTop_ + row) < count_; ++row) {
        const uint8_t idx = static_cast<uint8_t>(scrollTop_ + row);
        const core::Rect rr{static_cast<int16_t>(frame.x + 5),
                            static_cast<int16_t>(bodyY + row * rowH),
                            static_cast<int16_t>(frame.w - 10), rowH};
        const bool focused = (idx == selected_);
        canvas.fillRect(rr, focused);
        char line[28];
        std::snprintf(line, sizeof(line), "%s %s", (idx == active_) ? "[*]" : "[ ]", options_[idx]);
        font.drawTextEllipsis(canvas, static_cast<int16_t>(rr.x + 5),
                              static_cast<int16_t>(rr.y + 3),
                              static_cast<uint16_t>(rr.w - 10), line, !focused);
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
StepperDialog::StepperDialog(uint16_t requestId, const char* title,
                             int16_t initialValue, int16_t minVal, int16_t maxVal,
                             int16_t step, const char* unit)
    : requestId_(requestId),
      value_(initialValue),
      min_(minVal),
      max_(maxVal >= minVal ? maxVal : minVal),
      step_(step > 0 ? step : 1) {
    if (value_ < min_) value_ = min_;
    if (value_ > max_) value_ = max_;
    std::snprintf(title_, sizeof(title_), "%s", title ? title : "");
    std::snprintf(unit_, sizeof(unit_), "%s", unit ? unit : "");
}

core::Rect StepperDialog::bounds(core::Rect viewport) const {
    return centeredDialogBox(viewport, 208, 86);
}

void StepperDialog::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                           core::Rect viewport, core::Rect /*damage*/) {
    const core::Rect frame = drawDialogFrame(canvas, font, bounds(viewport), title_);

    char valText[32];
    if (unit_[0]) {
        std::snprintf(valText, sizeof(valText), "<  %d %s  >", static_cast<int>(value_), unit_);
    } else {
        std::snprintf(valText, sizeof(valText), "<  %d  >", static_cast<int>(value_));
    }

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    font.drawTextCentered(canvas, static_cast<int16_t>(frame.x + 8),
                          static_cast<int16_t>(frame.y + kHeaderDivY + 14),
                          static_cast<uint16_t>(frame.w - 16), valText, true);
    const core::Rect bar{static_cast<int16_t>(frame.x + 12),
                         static_cast<int16_t>(frame.bottom() - 18),
                         static_cast<int16_t>(frame.w - 24), 8};
    const uint32_t span = static_cast<uint32_t>(static_cast<int32_t>(max_) - static_cast<int32_t>(min_));
    const uint32_t cur = static_cast<uint32_t>(static_cast<int32_t>(value_) - static_cast<int32_t>(min_));
    drawProgressBar(canvas, bar, cur, span > 0u ? span : 1u, true);
    font.setTargetPixelSize(prevPx);
}

bool StepperDialog::onAction(core::Action action, core::DialogResultData& outResult, bool& outDismissed) {
    outDismissed = false;
    switch (action) {
        case core::Action::kPrev: {
            const int32_t next = static_cast<int32_t>(value_) - step_;
            const int16_t clamped = next < min_ ? min_ : static_cast<int16_t>(next);
            if (clamped == value_) return false;
            value_ = clamped;
            return true;
        }
        case core::Action::kNext: {
            const int32_t next = static_cast<int32_t>(value_) + step_;
            const int16_t clamped = next > max_ ? max_ : static_cast<int16_t>(next);
            if (clamped == value_) return false;
            value_ = clamped;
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
    return centeredDialogBox(viewport, 228, 94);
}

void MessageBox::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                        core::Rect viewport, core::Rect /*damage*/) {
    const core::Rect frame = drawDialogFrame(canvas, font, bounds(viewport), title_, titleIcon_);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    const core::Rect body{static_cast<int16_t>(frame.x + 8),
                          static_cast<int16_t>(frame.y + kHeaderDivY + 5),
                          static_cast<int16_t>(frame.w - 16),
                          static_cast<int16_t>(frame.h - kHeaderDivY - 32)};
    drawTextBlock(canvas, font, body, body_, true, 4);
    font.setTargetPixelSize(prevPx);

    const int16_t btnW = 76;
    drawButton(canvas, font,
               {static_cast<int16_t>(frame.x + (frame.w - btnW) / 2),
                static_cast<int16_t>(frame.bottom() - 24), btnW, 18},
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

#include "dialogs.h"
#include "widgets.h"

#include <cstdio>

namespace uikit {

namespace {

core::Rect centeredDialogBox(core::Rect viewport, int16_t prefW, int16_t prefH) {
    const int16_t maxW = static_cast<int16_t>(viewport.w - 16);
    const int16_t maxH = static_cast<int16_t>(viewport.h - 12);
    const int16_t w = prefW < maxW ? prefW : (maxW > 64 ? maxW : viewport.w);
    const int16_t h = prefH < maxH ? prefH : (maxH > 48 ? maxH : viewport.h);
    return {
        static_cast<int16_t>(viewport.x + (viewport.w - w) / 2),
        static_cast<int16_t>(viewport.y + (viewport.h - h) / 2),
        w,
        h,
    };
}

void drawDialogFrame(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect box,
                     const char* title) {
    canvas.fillRect(box, false);
    canvas.drawRect(box, true);
    canvas.drawRect(box.inset(1), true);
    const core::Rect header{static_cast<int16_t>(box.x + 2), static_cast<int16_t>(box.y + 2),
                            static_cast<int16_t>(box.w - 4), 16};
    canvas.fillRect(header, true);
    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    font.drawTextCentered(canvas, static_cast<int16_t>(header.x + 4),
                          static_cast<int16_t>(header.y + 2),
                          static_cast<uint16_t>(header.w > 8 ? header.w - 8 : header.w),
                          title, false);
    font.setTargetPixelSize(prevPx);
}

void drawButton(gfx::Canvas& canvas, const gfx::FontRenderer& font, core::Rect r,
                const char* label, bool focused) {
    if (focused) {
        canvas.fillRoundRect(r.x, r.y, r.w, r.h, 2, true);
    } else {
        canvas.fillRect(r, false);
        canvas.drawRoundRect(r.x, r.y, r.w, r.h, 2, true);
    }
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
                             const char* cancelLabel, const char* okLabel, bool defaultConfirm)
    : requestId_(requestId), focusConfirm_(defaultConfirm) {
    std::snprintf(title_, sizeof(title_), "%s", title ? title : "");
    std::snprintf(message_, sizeof(message_), "%s", message ? message : "");
    std::snprintf(cancelLabel_, sizeof(cancelLabel_), "%s", cancelLabel ? cancelLabel : "Cancel");
    std::snprintf(okLabel_, sizeof(okLabel_), "%s", okLabel ? okLabel : "OK");
}

core::Rect ConfirmDialog::bounds(core::Rect viewport) const {
    return centeredDialogBox(viewport, 224, 88);
}

void ConfirmDialog::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                           core::Rect viewport, core::Rect /*damage*/) {
    const core::Rect box = bounds(viewport);
    drawDialogFrame(canvas, font, box, title_);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    const core::Rect body{static_cast<int16_t>(box.x + 8), static_cast<int16_t>(box.y + 22),
                          static_cast<int16_t>(box.w - 16), static_cast<int16_t>(box.h - 48)};
    drawTextBlock(canvas, font, body, message_, true, 3);
    font.setTargetPixelSize(prevPx);

    const int16_t btnW = static_cast<int16_t>((box.w - 24) / 2);
    const int16_t btnY = static_cast<int16_t>(box.bottom() - 24);
    drawButton(canvas, font, {static_cast<int16_t>(box.x + 8), btnY, btnW, 18},
               cancelLabel_, !focusConfirm_);
    drawButton(canvas, font, {static_cast<int16_t>(box.x + 16 + btnW), btnY, btnW, 18},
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
                         const char* const* items, uint8_t count, uint8_t initialIndex)
    : requestId_(requestId),
      count_(count > kMaxItems ? kMaxItems : count),
      selected_(count_ > 0u && initialIndex < count_ ? initialIndex : 0u) {
    std::snprintf(title_, sizeof(title_), "%s", title ? title : "");
    for (uint8_t i = 0; i < count_; ++i) {
        std::snprintf(items_[i], sizeof(items_[i]), "%s", items && items[i] ? items[i] : "");
    }
}

core::Rect ActionSheet::bounds(core::Rect viewport) const {
    const int16_t h = static_cast<int16_t>(24 + count_ * 18);
    return centeredDialogBox(viewport, 200, h);
}

void ActionSheet::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                         core::Rect viewport, core::Rect /*damage*/) {
    const core::Rect box = bounds(viewport);
    drawDialogFrame(canvas, font, box, title_);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    const int16_t rowH = 18;
    const int16_t availH = static_cast<int16_t>(box.h - 22);
    const uint8_t maxVis = static_cast<uint8_t>(availH / rowH > 0 ? availH / rowH : 1);
    const uint8_t start = selected_ >= maxVis ? static_cast<uint8_t>(selected_ - maxVis + 1u) : 0u;

    for (uint8_t row = 0; row < maxVis && (start + row) < count_; ++row) {
        const uint8_t idx = static_cast<uint8_t>(start + row);
        const core::Rect rr{static_cast<int16_t>(box.x + 4),
                            static_cast<int16_t>(box.y + 20 + row * rowH),
                            static_cast<int16_t>(box.w - 8), rowH};
        const bool focused = (idx == selected_);
        canvas.fillRect(rr, focused);
        font.drawTextEllipsis(canvas, static_cast<int16_t>(rr.x + 6),
                              static_cast<int16_t>(rr.y + 3),
                              static_cast<uint16_t>(rr.w - 12), items_[idx], !focused);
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
    const int16_t h = static_cast<int16_t>(24 + (count_ > 5 ? 5 : count_) * 18);
    return centeredDialogBox(viewport, 208, h);
}

void OptionPicker::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                          core::Rect viewport, core::Rect /*damage*/) {
    const core::Rect box = bounds(viewport);
    drawDialogFrame(canvas, font, box, title_);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    const int16_t rowH = 18;
    const int16_t availH = static_cast<int16_t>(box.h - 22);
    const uint8_t maxVis = static_cast<uint8_t>(availH / rowH > 0 ? availH / rowH : 1);
    if (selected_ < scrollTop_) scrollTop_ = selected_;
    if (selected_ >= scrollTop_ + maxVis) scrollTop_ = static_cast<uint8_t>(selected_ - maxVis + 1u);

    for (uint8_t row = 0; row < maxVis && (scrollTop_ + row) < count_; ++row) {
        const uint8_t idx = static_cast<uint8_t>(scrollTop_ + row);
        const core::Rect rr{static_cast<int16_t>(box.x + 4),
                            static_cast<int16_t>(box.y + 20 + row * rowH),
                            static_cast<int16_t>(box.w - 8), rowH};
        const bool focused = (idx == selected_);
        canvas.fillRect(rr, focused);
        char line[28];
        std::snprintf(line, sizeof(line), "%s %s", (idx == active_) ? "[*]" : "[ ]", options_[idx]);
        font.drawTextEllipsis(canvas, static_cast<int16_t>(rr.x + 4),
                              static_cast<int16_t>(rr.y + 3),
                              static_cast<uint16_t>(rr.w - 8), line, !focused);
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
    return centeredDialogBox(viewport, 200, 82);
}

void StepperDialog::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                           core::Rect viewport, core::Rect /*damage*/) {
    const core::Rect box = bounds(viewport);
    drawDialogFrame(canvas, font, box, title_);

    char valText[32];
    if (unit_[0]) {
        std::snprintf(valText, sizeof(valText), "<  %d %s  >", static_cast<int>(value_), unit_);
    } else {
        std::snprintf(valText, sizeof(valText), "<  %d  >", static_cast<int>(value_));
    }

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(16);
    font.drawTextCentered(canvas, static_cast<int16_t>(box.x + 8),
                          static_cast<int16_t>(box.y + 28),
                          static_cast<uint16_t>(box.w - 16), valText, true);
    font.setTargetPixelSize(12);
    const core::Rect bar{static_cast<int16_t>(box.x + 12), static_cast<int16_t>(box.bottom() - 18),
                         static_cast<int16_t>(box.w - 24), 8};
    const uint32_t span = static_cast<uint32_t>(static_cast<int32_t>(max_) - static_cast<int32_t>(min_));
    const uint32_t cur = static_cast<uint32_t>(static_cast<int32_t>(value_) - static_cast<int32_t>(min_));
    drawProgressBar(canvas, bar, cur, span > 0u ? span : 1u);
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
MessageBox::MessageBox(uint16_t requestId, const char* title, const char* body, const char* okLabel)
    : requestId_(requestId) {
    std::snprintf(title_, sizeof(title_), "%s", title ? title : "");
    std::snprintf(body_, sizeof(body_), "%s", body ? body : "");
    std::snprintf(okLabel_, sizeof(okLabel_), "%s", okLabel ? okLabel : "OK");
}

core::Rect MessageBox::bounds(core::Rect viewport) const {
    return centeredDialogBox(viewport, 224, 90);
}

void MessageBox::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                        core::Rect viewport, core::Rect /*damage*/) {
    const core::Rect box = bounds(viewport);
    drawDialogFrame(canvas, font, box, title_);

    const uint8_t prevPx = font.pixelSize();
    font.setTargetPixelSize(12);
    const core::Rect body{static_cast<int16_t>(box.x + 8), static_cast<int16_t>(box.y + 22),
                          static_cast<int16_t>(box.w - 16), static_cast<int16_t>(box.h - 48)};
    drawTextBlock(canvas, font, body, body_, true, 3);
    font.setTargetPixelSize(prevPx);

    const int16_t btnW = 72;
    drawButton(canvas, font,
               {static_cast<int16_t>(box.x + (box.w - btnW) / 2),
                static_cast<int16_t>(box.bottom() - 24), btnW, 18},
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

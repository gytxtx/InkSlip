#pragma once

#include <cstdint>
#include "layer.h"

namespace uikit {

// 1. ConfirmDialog: two-button confirmation modal (Cancel / Confirm).
class ConfirmDialog final : public compositor::IOverlay {
public:
    ConfirmDialog(uint16_t requestId, const char* title, const char* message,
                  const char* cancelLabel = "Cancel", const char* okLabel = "OK",
                  bool defaultConfirm = false, const uint8_t* titleIcon16Pgm = nullptr);

    core::Rect bounds(core::Rect viewport) const override;
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage) override;
    bool onAction(core::Action action, core::DialogResultData& outResult, bool& outDismissed) override;

private:
    uint16_t requestId_ = 0;
    bool focusConfirm_ = false;
    const uint8_t* titleIcon_ = nullptr;
    char title_[32]{};
    char message_[96]{};
    char cancelLabel_[16]{};
    char okLabel_[16]{};
};

// 2. ActionSheet: compact vertical menu of up to 6 contextual actions with optional icons and hints.
class ActionSheet final : public compositor::IOverlay {
public:
    static constexpr uint8_t kMaxItems = 6;

    ActionSheet(uint16_t requestId, const char* title,
                const char* const* items, uint8_t count, uint8_t initialIndex = 0,
                const uint8_t* titleIcon16Pgm = nullptr,
                const uint8_t* const* itemIcons16Pgm = nullptr,
                const char* const* itemHints = nullptr,
                bool preserveTitleExtension = false);

    core::Rect bounds(core::Rect viewport) const override;
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage) override;
    bool onAction(core::Action action, core::DialogResultData& outResult, bool& outDismissed) override;

private:
    uint16_t requestId_ = 0;
    uint8_t count_ = 0;
    uint8_t selected_ = 0;
    uint8_t scrollTop_ = 0;
    bool preserveTitleExt_ = false;
    const uint8_t* titleIcon_ = nullptr;
    const uint8_t* itemIcons_[kMaxItems]{};
    char title_[64]{};
    char items_[kMaxItems][24]{};
    char hints_[kMaxItems][16]{};
};

// 3. OptionPicker: radio-style selection list of up to 8 options with active checkmark.
class OptionPicker final : public compositor::IOverlay {
public:
    static constexpr uint8_t kMaxOptions = 8;

    OptionPicker(uint16_t requestId, const char* title,
                 const char* const* options, uint8_t count, uint8_t activeIndex = 0);

    core::Rect bounds(core::Rect viewport) const override;
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage) override;
    bool onAction(core::Action action, core::DialogResultData& outResult, bool& outDismissed) override;

private:
    uint16_t requestId_ = 0;
    uint8_t count_ = 0;
    uint8_t active_ = 0;
    uint8_t selected_ = 0;
    uint8_t scrollTop_ = 0;
    char title_[32]{};
    char options_[kMaxOptions][20]{};
};

enum class StepperFormat : uint8_t {
    kInteger = 0,
    kSigned,
    kUtcOffset,
    kPageNumber,
};

// 4. StepperDialog: numeric value editor with min/max/step and optional unit suffix.
class StepperDialog final : public compositor::IOverlay {
public:
    StepperDialog(uint16_t requestId, const char* title,
                  int16_t initialValue, int16_t minVal, int16_t maxVal,
                  int16_t step = 1, const char* unit = "",
                  StepperFormat format = StepperFormat::kInteger);

    core::Rect bounds(core::Rect viewport) const override;
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage) override;
    bool onAction(core::Action action, core::DialogResultData& outResult, bool& outDismissed) override;

private:
    uint16_t requestId_ = 0;
    int16_t value_ = 0;
    int16_t min_ = 0;
    int16_t max_ = 100;
    int16_t step_ = 1;
    int16_t baseStep_ = 1;
    StepperFormat format_ = StepperFormat::kInteger;
    char title_[32]{};
    char unit_[12]{};
};

// 5. MessageBox: informational modal dismissed with Confirm or Back.
class MessageBox final : public compositor::IOverlay {
public:
    MessageBox(uint16_t requestId, const char* title, const char* body,
               const char* okLabel = "OK", const uint8_t* titleIcon16Pgm = nullptr);

    core::Rect bounds(core::Rect viewport) const override;
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage) override;
    bool onAction(core::Action action, core::DialogResultData& outResult, bool& outDismissed) override;

private:
    uint16_t requestId_ = 0;
    const uint8_t* titleIcon_ = nullptr;
    char title_[32]{};
    char body_[220]{};
    char okLabel_[16]{};
};

}  // namespace uikit

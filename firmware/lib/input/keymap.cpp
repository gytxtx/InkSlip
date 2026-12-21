#include "keymap.h"

namespace input {

namespace {

constexpr KeymapEntry kDualKeyEntries[] = {
    {RawKeyId::kMid, RawPressKind::kShort, core::Action::kNext},
    {RawKeyId::kMid, RawPressKind::kLong, core::Action::kConfirm},
    {RawKeyId::kMid, RawPressKind::kHold2s, core::Action::kHome},
    {RawKeyId::kRight, RawPressKind::kShort, core::Action::kPrev},
    {RawKeyId::kRight, RawPressKind::kLong, core::Action::kBack},
    {RawKeyId::kRight, RawPressKind::kHold2s, core::Action::kQuickHold},
};

constexpr KeymapEntry kFourKeyEntries[] = {
    {RawKeyId::kMid, RawPressKind::kShort, core::Action::kNext},
    {RawKeyId::kMid, RawPressKind::kLong, core::Action::kPageNext},
    {RawKeyId::kRight, RawPressKind::kShort, core::Action::kPrev},
    {RawKeyId::kRight, RawPressKind::kLong, core::Action::kPagePrev},
    {RawKeyId::kAux1, RawPressKind::kShort, core::Action::kConfirm},
    {RawKeyId::kAux1, RawPressKind::kHold2s, core::Action::kQuickHold},
    {RawKeyId::kAux2, RawPressKind::kShort, core::Action::kBack},
    {RawKeyId::kAux2, RawPressKind::kLong, core::Action::kHome},
};

}  // namespace

core::Action Keymap::translate(const RawKeyEvent& raw) const {
    if (!raw.valid() || !entries_) return core::Action::kNone;
    for (size_t i = 0; i < count_; ++i) {
        if (entries_[i].key == raw.key && entries_[i].kind == raw.kind) {
            return entries_[i].action;
        }
    }
    return core::Action::kNone;
}

Keymap Keymap::dualKeyBoard() {
    return Keymap(kDualKeyEntries, sizeof(kDualKeyEntries) / sizeof(kDualKeyEntries[0]));
}

Keymap Keymap::fourKeyBoard() {
    return Keymap(kFourKeyEntries, sizeof(kFourKeyEntries) / sizeof(kFourKeyEntries[0]));
}

}  // namespace input

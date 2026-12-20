#include "app_controller.h"

#include <cstdio>
#include <cstring>
#include "app_info.h"
#include "display_numerals.h"
#include "icons.h"
#include "telemetry.h"
#include "view_helpers.h"
#include "widgets.h"

namespace ui {

namespace {

enum SettingsItem : uint16_t {
    kSetLanguage = 0,
    kSetOrientation,
    kSetFontSize,
    kSetFont,
    kSetLayout,
    kSetFullClean,
    kSetStatusBar,
    kSetKinsoku,
    kSetWordWrap,
    kSetAutoSleep,
    kSetRightHold2s,
    kSetBootPage,
    kSetRtcChip,
    kSetZone,
    kSetRightKeyPin,
    kSetManualClean,
    kSetDeviceInfo,
    kSetResetConfig,
    kSetInvertDisplay,
    kSetSleepMode,
    kSetLowPowerIdle,
    kSetStorageClear,
    kSettingsCount,
    kSetAutoTurn = kSettingsCount,
};

constexpr uint8_t kSettingsGroupCount = 4;

const StrId kGroupLabelIds[kSettingsGroupCount] = {
    StrId::kSetGrpReading,
    StrId::kSetGrpPower,
    StrId::kSetGrpHardware,
    StrId::kSetGrpSystem,
};

const uint8_t* const kGroupIcons[kSettingsGroupCount] = {
    icons::kType16,
    icons::kPower16,
    icons::kClock16,
    icons::kInfo16,
};

const SettingsItem kGrpReadingItems[] = {
    kSetOrientation, kSetFontSize, kSetFont, kSetLayout, kSetStatusBar,
    kSetKinsoku, kSetWordWrap, kSetFullClean, kSetInvertDisplay,
};
const SettingsItem kGrpPowerItems[] = {
    kSetAutoSleep, kSetRightHold2s, kSetBootPage, kSetManualClean,
    kSetSleepMode, kSetLowPowerIdle, kSetStorageClear,
};
const SettingsItem kGrpHardwareItems[] = {
    kSetZone, kSetRtcChip, kSetRightKeyPin,
};
const SettingsItem kGrpSystemItems[] = {
    kSetLanguage, kSetDeviceInfo, kSetResetConfig,
};

struct SettingsGroupDef {
    const SettingsItem* items;
    uint16_t count;
};

const SettingsGroupDef kSettingsGroups[kSettingsGroupCount] = {
    {kGrpReadingItems, static_cast<uint16_t>(sizeof(kGrpReadingItems) / sizeof(kGrpReadingItems[0]))},
    {kGrpPowerItems, static_cast<uint16_t>(sizeof(kGrpPowerItems) / sizeof(kGrpPowerItems[0]))},
    {kGrpHardwareItems, static_cast<uint16_t>(sizeof(kGrpHardwareItems) / sizeof(kGrpHardwareItems[0]))},
    {kGrpSystemItems, static_cast<uint16_t>(sizeof(kGrpSystemItems) / sizeof(kGrpSystemItems[0]))},
};

constexpr uint16_t kReaderLayoutCount = 10;
const SettingsItem kReaderLayoutItems[kReaderLayoutCount] = {
    kSetOrientation,
    kSetFontSize,
    kSetFont,
    kSetLayout,
    kSetStatusBar,
    kSetKinsoku,
    kSetWordWrap,
    kSetFullClean,
    kSetInvertDisplay,
    kSetAutoTurn,
};

const StrId kSettingsLabelIds[kSettingsCount + 1] = {
    StrId::kSetLanguage,
    StrId::kSetOrientation,
    StrId::kSetFontSize,
    StrId::kSetFont,
    StrId::kSetLayout,
    StrId::kSetFullClean,
    StrId::kSetStatusBar,
    StrId::kSetKinsoku,
    StrId::kSetWordWrap,
    StrId::kSetAutoSleep,
    StrId::kSetRightHold2s,
    StrId::kSetBootPage,
    StrId::kSetRtcChip,
    StrId::kSetZone,
    StrId::kSetRightKeyPin,
    StrId::kSetManualClean,
    StrId::kSetDeviceInfo,
    StrId::kSetResetConfig,
    StrId::kSetInvertDisplay,
    StrId::kSetSleepMode,
    StrId::kSetLowPowerIdle,
    StrId::kSetStorageClear,
    StrId::kSetAutoTurn,
};

constexpr uint16_t kFullCleanPresets[] = {5, 10, 15, 20, 30};
constexpr uint16_t kAutoSleepPresets[] = {0, 1, 3, 5, 10, 15, 30, 60};
constexpr uint16_t kAutoTurnPresets[] = {0, 15, 30, 45, 60};

template <size_t N>
uint16_t nextPresetValue(uint16_t current, const uint16_t (&presets)[N]) {
    for (size_t i = 0; i < N; ++i) {
        if (presets[i] == current) {
            return presets[(i + 1u) % N];
        }
    }
    for (size_t i = 0; i < N; ++i) {
        if (presets[i] > current) {
            return presets[i];
        }
    }
    return presets[0];
}

}  // namespace

uint16_t AppController::activeSettingsCount() const {
    if (settingsGroup_ < 0 || settingsGroup_ >= kSettingsGroupCount) {
        return kSettingsGroupCount;
    }
    return kSettingsGroups[settingsGroup_].count;
}

uint16_t AppController::settingIdAt(uint16_t idx) const {
    if (settingsGroup_ < 0 || settingsGroup_ >= kSettingsGroupCount) return 0u;
    const auto& grp = kSettingsGroups[settingsGroup_];
    return static_cast<uint16_t>(grp.items[idx % grp.count]);
}

RenderResult AppController::handleSettings(input::InputEvent ev) {
    auto& cur = router_.current();
    if (settingsOverlay_ == SettingsOverlay::kZone) {
        if (ev == input::InputEvent::kMidShort || ev == input::InputEvent::kRightShort) {
            zoneDraft_ += ev == input::InputEvent::kMidShort ? 60 : 15;
            if (zoneDraft_ > telemetry::kMaxOffset) zoneDraft_ = telemetry::kMinOffset;
            renderZone();
            return commit(display_sched::RefreshHint::kRegionPartial);
        }
        if (ev == input::InputEvent::kRightLong || ev == input::InputEvent::kMidLong) {
            if (ev == input::InputEvent::kRightLong && zoneDraft_ != config_->utcOffsetMinutes) {
                config_->utcOffsetMinutes = zoneDraft_;
                configChanged_ = true;
            }
            settingsOverlay_ = SettingsOverlay::kNone;
            renderSettingsFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        return unchanged();
    }
    if (settingsOverlay_ == SettingsOverlay::kDeviceInfo) {
        settingsOverlay_ = SettingsOverlay::kNone;
        renderSettingsFull();
        return commit(display_sched::RefreshHint::kForceFullClean);
    }
    if (settingsOverlay_ == SettingsOverlay::kResetConfirm) {
        if (ev == input::InputEvent::kMidShort || ev == input::InputEvent::kRightShort) {
            resetConfirmOkSelected_ = !resetConfirmOkSelected_;
            drawConfirmDialog(canvas_, uiFont_, text(StrId::kResetTitle),
                              text(StrId::kResetMsg), text(StrId::kResetCancel),
                              text(StrId::kResetOk), resetConfirmOkSelected_, icons::kInfo16);
            return commit(display_sched::RefreshHint::kRegionPartial);
        }
        if (ev == input::InputEvent::kRightLong) {
            const bool doReset = resetConfirmOkSelected_;
            settingsOverlay_ = SettingsOverlay::kNone;
            resetConfirmOkSelected_ = false;
            if (doReset) {
                services::ConfigStore::resetDefaults(*config_, true);
                scheduler_.setPolicy({.fullCleanEveryPages = config_->fullCleanEveryPages});
                applyConfigToReader();
                configChanged_ = true;
                fontChanged_ = true;
                telemetryRefreshRequested_ = true;
            }
            renderSettingsFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        if (ev == input::InputEvent::kMidLong) {
            settingsOverlay_ = SettingsOverlay::kNone;
            resetConfirmOkSelected_ = false;
            renderSettingsFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        return unchanged();
    }
    if (settingsOverlay_ == SettingsOverlay::kStorageClearConfirm) {
        if (ev == input::InputEvent::kMidShort || ev == input::InputEvent::kRightShort) {
            resetConfirmOkSelected_ = !resetConfirmOkSelected_;
            drawConfirmDialog(canvas_, uiFont_, text(StrId::kStorageClearTitle),
                              text(StrId::kStorageClearMsg), text(StrId::kResetCancel),
                              text(StrId::kStorageClearOk), resetConfirmOkSelected_, icons::kPower16);
            return commit(display_sched::RefreshHint::kRegionPartial);
        }
        if (ev == input::InputEvent::kRightLong) {
            const bool doClear = resetConfirmOkSelected_;
            settingsOverlay_ = SettingsOverlay::kNone;
            resetConfirmOkSelected_ = false;
            if (doClear) {
                storageClearRequested_ = true;
                return unchanged();
            }
            renderSettingsFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        if (ev == input::InputEvent::kMidLong) {
            settingsOverlay_ = SettingsOverlay::kNone;
            resetConfirmOkSelected_ = false;
            renderSettingsFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        return unchanged();
    }

    const uint16_t count = activeSettingsCount();
    if ((ev == input::InputEvent::kMidShort || ev == input::InputEvent::kRightShort) && count > 0) {
        const uint16_t prev = cur.focusIndex % count;
        cur.focusIndex = (ev == input::InputEvent::kRightShort)
                             ? static_cast<uint16_t>((prev + 1u) % count)
                             : static_cast<uint16_t>((prev + count - 1u) % count);
        const uint16_t prevPage = prev / kListPageRows;
        const uint16_t nextPage = cur.focusIndex / kListPageRows;
        if (prevPage != nextPage) {
            renderSettingsFull();
            return commit(display_sched::RefreshHint::kRegionPartial);
        }
        renderSettingsRowAt(prev % kListPageRows, prev, false);
        renderSettingsRowAt(cur.focusIndex % kListPageRows, cur.focusIndex, true);
        return commit(display_sched::RefreshHint::kRegionPartial);
    }

    if (ev == input::InputEvent::kRightLong) {
        if (settingsGroup_ < 0) {
            settingsRootFocus_ = cur.focusIndex % kSettingsGroupCount;
            settingsGroup_ = static_cast<int8_t>(settingsRootFocus_);
            cur.focusIndex = 0;
            renderSettingsFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        return activateSettingItem(settingIdAt(cur.focusIndex));
    }

    if (ev == input::InputEvent::kMidLong) {
        flushPendingLayoutIfNeeded();
        if (settingsGroup_ >= 0) {
            settingsGroup_ = -1;
            cur.focusIndex = settingsRootFocus_;
            renderSettingsFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        if (router_.pop()) {
            renderCurrentPageFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
    }
    return unchanged();
}

RenderResult AppController::handleReaderLayout(input::InputEvent ev) {
    auto& cur = router_.current();
    const uint16_t pageRows = canvas_.isPortrait() ? kListPageRowsPortrait : kListPageRows;
    if (ev == input::InputEvent::kMidShort || ev == input::InputEvent::kRightShort) {
        const uint16_t prev = cur.focusIndex;
        cur.focusIndex = (ev == input::InputEvent::kRightShort)
                             ? static_cast<uint16_t>((cur.focusIndex + 1u) % kReaderLayoutCount)
                             : static_cast<uint16_t>((cur.focusIndex + kReaderLayoutCount - 1u) % kReaderLayoutCount);
        const uint16_t prevPage = prev / pageRows;
        const uint16_t nextPage = cur.focusIndex / pageRows;
        if (prevPage != nextPage) {
            renderReaderLayoutFull();
            return commit(display_sched::RefreshHint::kRegionPartial);
        }
        renderReaderLayoutRowAt(prev % pageRows, prev, false);
        renderReaderLayoutRowAt(cur.focusIndex % pageRows, cur.focusIndex, true);
        return commit(display_sched::RefreshHint::kRegionPartial);
    }
    if (ev == input::InputEvent::kRightLong) {
        const uint16_t itemIdx = cur.focusIndex % kReaderLayoutCount;
        return activateSettingItem(kReaderLayoutItems[itemIdx]);
    }
    if (ev == input::InputEvent::kMidLong) {
        flushPendingLayoutIfNeeded();
        if (router_.pop()) {
            renderCurrentPageFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
    }
    return unchanged();
}

void AppController::renderReaderLayoutFull() {
    canvas_.setPortrait(isPortraitPage(PageId::kReaderLayout));
    canvas_.clear(true);
    const uint16_t pageRows = canvas_.isPortrait() ? kListPageRowsPortrait : kListPageRows;
    const uint16_t focus = router_.current().focusIndex % kReaderLayoutCount;
    const uint16_t curPage = focus / pageRows;
    const uint16_t totalPages = static_cast<uint16_t>((kReaderLayoutCount + pageRows - 1) / pageRows);

    char pageBuf[16];
    std::snprintf(pageBuf, sizeof(pageBuf), "%u/%u",
                  static_cast<unsigned>(curPage + 1), static_cast<unsigned>(totalPages));
    drawHeaderBar(canvas_, uiFont_, text(StrId::kMenuType), pageBuf);

    const uint16_t startIdx = static_cast<uint16_t>(curPage * pageRows);
    for (uint16_t row = 0; row < pageRows; ++row) {
        const uint16_t idx = static_cast<uint16_t>(startIdx + row);
        if (idx < kReaderLayoutCount) {
            renderReaderLayoutRowAt(row, idx, idx == focus);
        } else {
            canvas_.fillRect(layout::kMarginX, static_cast<int16_t>(kListTopY + row * kListRowStep),
                             static_cast<int16_t>(canvas_.width() - layout::kMarginX * 2), kListRowH, false);
        }
    }
    drawScrollbar(canvas_, kListTopY, static_cast<int16_t>(pageRows * kListRowStep - 2),
                  kReaderLayoutCount, pageRows, curPage);
}

void AppController::renderReaderLayoutRowAt(uint16_t visibleRow, uint16_t itemIndex, bool selected) {
    if (itemIndex >= kReaderLayoutCount) return;
    const uint16_t pageRows = canvas_.isPortrait() ? kListPageRowsPortrait : kListPageRows;
    const SettingsItem setting = kReaderLayoutItems[itemIndex];
    const int16_t y = static_cast<int16_t>(kListTopY + visibleRow * kListRowStep);
    char valBuf[24];
    formatSettingValue(setting, valBuf, sizeof(valBuf));
    ListRowOptions opts{};
    opts.hasScrollbar = kReaderLayoutCount > pageRows;
    drawListRow(canvas_, uiFont_, y, kListRowH, text(kSettingsLabelIds[setting]), valBuf, selected, opts);
}

void AppController::formatSettingValue(uint16_t itemIndex, char* out, size_t outCap) const {
    switch (itemIndex) {
        case kSetLanguage:
            std::snprintf(out, outCap, "%s", localeNativeName(currentLang()));
            break;
        case kSetOrientation:
            std::snprintf(out, outCap, "%s",
                          config_->readerPortrait() ? text(StrId::kValOrientPort)
                                                    : text(StrId::kValOrientLand));
            break;
        case kSetFontSize:
            std::snprintf(out, outCap, text(StrId::kValFontSizeFmt),
                          static_cast<unsigned>(sanitizeFontSize(config_->fontPixelSize)));
            break;
        case kSetFont:
            if (config_->activeFontPath[0] != '\0') {
                std::snprintf(out, outCap, "%s", baseFileName(config_->activeFontPath));
            } else {
                std::snprintf(out, outCap, "%s", text(StrId::kDevInfoFontBuiltin));
            }
            break;
        case kSetLayout: {
            static const StrId kLayoutIds[4] = {
                StrId::kValLayoutStd, StrId::kValLayoutCmp,
                StrId::kValLayoutCmf, StrId::kValLayoutLrg};
            std::snprintf(out, outCap, "%s", text(kLayoutIds[config_->layoutPreset() & 0x03u]));
            break;
        }
        case kSetFullClean:
            std::snprintf(out, outCap, text(StrId::kValPagesFmt),
                          static_cast<unsigned>(config_->fullCleanEveryPages));
            break;
        case kSetStatusBar:
            std::snprintf(out, outCap, "%s",
                          config_->hideStatusBar() ? text(StrId::kValHide) : text(StrId::kValShow));
            break;
        case kSetKinsoku:
            std::snprintf(out, outCap, "%s",
                          config_->kinsokuEnabled() ? text(StrId::kValOn) : text(StrId::kValOff));
            break;
        case kSetWordWrap:
            std::snprintf(out, outCap, "%s",
                          config_->keepAsciiWords() ? text(StrId::kValWordKeep)
                                                    : text(StrId::kValWordSplit));
            break;
        case kSetAutoSleep:
            if (config_->autoSleepMinutes == 0) {
                std::snprintf(out, outCap, "%s", text(StrId::kValOff));
            } else {
                std::snprintf(out, outCap, text(StrId::kValMinutesFmt),
                              static_cast<unsigned>(config_->autoSleepMinutes));
            }
            break;
        case kSetRightHold2s: {
            static const StrId kRightIds[3] = {
                StrId::kValRightSleep, StrId::kValRightSync, StrId::kValRightClean};
            const uint8_t idx = (config_->rightHold2sAction <= 2) ? config_->rightHold2sAction : 0;
            std::snprintf(out, outCap, "%s", text(kRightIds[idx]));
            break;
        }
        case kSetBootPage:
            std::snprintf(out, outCap, "%s",
                          config_->bootToReader() ? text(StrId::kValBootReader)
                                                  : text(StrId::kValBootModes));
            break;
        case kSetRtcChip:
            std::snprintf(out, outCap, "%s", config_->rtcChipType == 1 ? "RX8025T" : "BL8025T");
            break;
        case kSetZone:
            formatZone(out, outCap, config_->utcOffsetMinutes);
            break;
        case kSetRightKeyPin:
            if (config_->rightKeyPin == 3u) {
                std::snprintf(out, outCap, "GPIO3");
            } else if (config_->rightKeyPin == 5u) {
                std::snprintf(out, outCap, "GPIO5");
            } else {
                std::snprintf(out, outCap, "%s", text(StrId::kValAuto));
            }
            break;
        case kSetManualClean:
            std::snprintf(out, outCap, "%s", text(StrId::kValRun));
            break;
        case kSetDeviceInfo:
            std::snprintf(out, outCap, "%s", text(StrId::kValView));
            break;
        case kSetResetConfig:
            std::snprintf(out, outCap, "%s", text(StrId::kValRun));
            break;
        case kSetInvertDisplay:
            std::snprintf(out, outCap, "%s",
                          config_->invertDisplay ? text(StrId::kValOn) : text(StrId::kValOff));
            break;
        case kSetSleepMode: {
            static const StrId kSleepIds[4] = {
                StrId::kValSleepCard, StrId::kValSleepFreeze,
                StrId::kValSleepNote, StrId::kValSleepWall};
            std::snprintf(out, outCap, "%s", text(kSleepIds[config_->sleepMode & 0x03u]));
            break;
        }
        case kSetLowPowerIdle:
            std::snprintf(out, outCap, "%s",
                          config_->lowPowerIdle ? text(StrId::kValOn) : text(StrId::kValOff));
            break;
        case kSetStorageClear:
            std::snprintf(out, outCap, "%s", text(StrId::kValRun));
            break;
        case kSetAutoTurn:
            if (autoTurnSeconds_ == 0) {
                std::snprintf(out, outCap, "%s", text(StrId::kValOff));
            } else {
                std::snprintf(out, outCap, text(StrId::kValSecondsFmt),
                              static_cast<unsigned>(autoTurnSeconds_));
            }
            break;
        default:
            out[0] = '\0';
            break;
    }
}

void AppController::formatSettingsGroupSummary(uint8_t group, char* out, size_t outCap) const {
    char a[16]{};
    char b[16]{};
    switch (group) {
        case 0:  // Reading & Type
            formatSettingValue(kSetFontSize, a, sizeof(a));
            formatSettingValue(kSetOrientation, b, sizeof(b));
            std::snprintf(out, outCap, "%s / %s", a, b);
            break;
        case 1:  // Power & Keys
            formatSettingValue(kSetAutoSleep, a, sizeof(a));
            formatSettingValue(kSetRightHold2s, b, sizeof(b));
            std::snprintf(out, outCap, "%s / %s", a, b);
            break;
        case 2:  // Time & Hardware
            formatZone(out, outCap, config_->utcOffsetMinutes);
            break;
        case 3:  // System & About
            formatSettingValue(kSetLanguage, out, outCap);
            break;
        default:
            out[0] = '\0';
            break;
    }
}

RenderResult AppController::activateSettingItem(uint16_t itemIndex) {
    bool modified = false;
    switch (itemIndex) {
        case kSetLanguage: {
            const Lang next = nextLang(currentLang());
            config_->setLocale(localeCode(next));
            configChanged_ = true;
            renderSettingsFull();
            return commit(display_sched::RefreshHint::kRegionPartial);
        }
        case kSetOrientation:
            config_->setReaderPortrait(!config_->readerPortrait());
            readerLayoutDirty_ = true;
            configChanged_ = true;
            if (router_.current().page == PageId::kReaderLayout) {
                // Immediately reflect portrait/landscape switch in inline Reader Layout!
                renderReaderLayoutFull();
                return commit(display_sched::RefreshHint::kForceFullClean);
            }
            modified = true;
            break;
        case kSetFontSize:
            config_->fontPixelSize = static_cast<uint8_t>(
                nextPresetValue(sanitizeFontSize(config_->fontPixelSize), services::kReaderFontSizes));
            fontReloadPending_ = true;
            readerLayoutDirty_ = true;
            modified = true;
            break;
        case kSetFont:
            if (config_->activeFontPath[0] != '\0') {
                config_->activeFontPath[0] = '\0';
                fontChanged_ = true;
                readerLayoutDirty_ = true;
                modified = true;
            }
            break;
        case kSetLayout:
            config_->setLayoutPreset(static_cast<uint8_t>((config_->layoutPreset() + 1u) % 4u));
            readerLayoutDirty_ = true;
            modified = true;
            break;
        case kSetFullClean:
            config_->fullCleanEveryPages = nextPresetValue(config_->fullCleanEveryPages, kFullCleanPresets);
            scheduler_.setPolicy({.fullCleanEveryPages = config_->fullCleanEveryPages});
            modified = true;
            break;
        case kSetStatusBar:
            config_->setHideStatusBar(!config_->hideStatusBar());
            readerLayoutDirty_ = true;
            modified = true;
            break;
        case kSetKinsoku:
            config_->setKinsokuEnabled(!config_->kinsokuEnabled());
            readerLayoutDirty_ = true;
            modified = true;
            break;
        case kSetWordWrap:
            config_->setKeepAsciiWords(!config_->keepAsciiWords());
            readerLayoutDirty_ = true;
            modified = true;
            break;
        case kSetAutoSleep:
            config_->autoSleepMinutes = nextPresetValue(config_->autoSleepMinutes, kAutoSleepPresets);
            modified = true;
            break;
        case kSetRightHold2s:
            config_->rightHold2sAction = static_cast<uint8_t>((config_->rightHold2sAction + 1u) % 3u);
            modified = true;
            break;
        case kSetBootPage:
            config_->setBootToReader(!config_->bootToReader());
            modified = true;
            break;
        case kSetRtcChip:
            config_->rtcChipType = (config_->rtcChipType == 0) ? 1 : 0;
            telemetryRefreshRequested_ = true;
            modified = true;
            break;
        case kSetZone:
            zoneDraft_ = config_->utcOffsetMinutes;
            settingsOverlay_ = SettingsOverlay::kZone;
            renderZone();
            return commit(display_sched::RefreshHint::kForceFullClean);
        case kSetRightKeyPin:
            if (config_->rightKeyPin == 0u) {
                config_->rightKeyPin = 3u;
            } else if (config_->rightKeyPin == 3u) {
                config_->rightKeyPin = 5u;
            } else {
                config_->rightKeyPin = 0u;
            }
            modified = true;
            break;
        case kSetManualClean:
            return forceFullRedraw();
        case kSetDeviceInfo:
            settingsOverlay_ = SettingsOverlay::kDeviceInfo;
            renderDeviceInfoOverlay();
            return commit(display_sched::RefreshHint::kForceFullClean);
        case kSetResetConfig:
            settingsOverlay_ = SettingsOverlay::kResetConfirm;
            resetConfirmOkSelected_ = false;
            drawConfirmDialog(canvas_, uiFont_, text(StrId::kResetTitle),
                              text(StrId::kResetMsg), text(StrId::kResetCancel),
                              text(StrId::kResetOk), false, icons::kInfo16);
            return commit(display_sched::RefreshHint::kRegionPartial);
        case kSetInvertDisplay:
            config_->invertDisplay = !config_->invertDisplay;
            configChanged_ = true;
            if (router_.current().page == PageId::kReaderLayout) {
                renderReaderLayoutFull();
            } else {
                renderSettingsFull();
            }
            return commit(display_sched::RefreshHint::kForceFullClean);
        case kSetSleepMode:
            config_->sleepMode = static_cast<uint8_t>((config_->sleepMode + 1u) % 4u);
            modified = true;
            break;
        case kSetLowPowerIdle:
            config_->lowPowerIdle = !config_->lowPowerIdle;
            modified = true;
            break;
        case kSetStorageClear:
            settingsOverlay_ = SettingsOverlay::kStorageClearConfirm;
            resetConfirmOkSelected_ = false;
            drawConfirmDialog(canvas_, uiFont_, text(StrId::kStorageClearTitle),
                              text(StrId::kStorageClearMsg), text(StrId::kResetCancel),
                              text(StrId::kStorageClearOk), false, icons::kPower16);
            return commit(display_sched::RefreshHint::kRegionPartial);
        case kSetAutoTurn:
            autoTurnSeconds_ = nextPresetValue(autoTurnSeconds_, kAutoTurnPresets);
            if (router_.current().page == PageId::kReaderLayout) {
                const uint16_t pageRows = canvas_.isPortrait() ? kListPageRowsPortrait : kListPageRows;
                const auto focus = router_.current().focusIndex;
                renderReaderLayoutRowAt(focus % pageRows, focus, true);
                return commit(display_sched::RefreshHint::kRegionPartial);
            }
            break;
        default:
            break;
    }

    if (modified) {
        configChanged_ = true;
        if (router_.current().page == PageId::kReaderLayout) {
            const uint16_t pageRows = canvas_.isPortrait() ? kListPageRowsPortrait : kListPageRows;
            const auto focus = router_.current().focusIndex;
            renderReaderLayoutRowAt(focus % pageRows, focus, true);
        } else {
            const uint16_t focus = router_.current().focusIndex;
            renderSettingsRowAt(focus % kListPageRows, focus, true);
        }
        return commit(display_sched::RefreshHint::kRegionPartial);
    }
    return unchanged();
}

void AppController::renderZone() {
    canvas_.clear(true);
    char value[16];
    formatZone(value, sizeof(value), zoneDraft_);
    drawHeaderBar(canvas_, uiFont_, text(StrId::kSetZone), "UTC");

    const uint16_t numW = gfx::measureDisplayNumerals(value, gfx::DisplayNumeralSize::kMedium);
    const int16_t numX = static_cast<int16_t>((gfx::Canvas::kWidth - static_cast<int16_t>(numW)) / 2);
    gfx::drawDisplayNumerals(canvas_, numX, 34, value, gfx::DisplayNumeralSize::kMedium, true);

    canvas_.drawDottedHLine(12, 72, static_cast<int16_t>(gfx::Canvas::kWidth - 24), 2, true);
    const char* k1 = text(StrId::kZoneKeys);
    const char* k2 = text(StrId::kZoneConfirm);
    const uint16_t w1 = uiFont_.measureText(k1);
    const uint16_t w2 = uiFont_.measureText(k2);
    uiFont_.drawTextEllipsis(canvas_,
                             (w1 + 16 < gfx::Canvas::kWidth) ? static_cast<int16_t>((gfx::Canvas::kWidth - w1) / 2) : 8,
                             82, static_cast<uint16_t>(gfx::Canvas::kWidth - 16), k1, true);
    uiFont_.drawTextEllipsis(canvas_,
                             (w2 + 16 < gfx::Canvas::kWidth) ? static_cast<int16_t>((gfx::Canvas::kWidth - w2) / 2) : 8,
                             102, static_cast<uint16_t>(gfx::Canvas::kWidth - 16), k2, true);
}

void AppController::renderSettingsFull() {
    canvas_.clear(true);
    const uint16_t count = activeSettingsCount();
    const uint16_t focus = (count > 0) ? (router_.current().focusIndex % count) : 0;
    const uint16_t curPage = focus / kListPageRows;
    const uint16_t totalPages = (count == 0) ? 1 : static_cast<uint16_t>((count + kListPageRows - 1) / kListPageRows);

    char pageBuf[16];
    std::snprintf(pageBuf, sizeof(pageBuf), "%u/%u",
                  static_cast<unsigned>(curPage + 1), static_cast<unsigned>(totalPages));
    const char* header = (settingsGroup_ < 0)
                             ? text(StrId::kSettingsHeader)
                             : text(kGroupLabelIds[settingsGroup_]);
    drawHeaderBar(canvas_, uiFont_, header, pageBuf);

    const uint16_t startIdx = static_cast<uint16_t>(curPage * kListPageRows);
    for (uint16_t row = 0; row < kListPageRows; ++row) {
        const uint16_t idx = static_cast<uint16_t>(startIdx + row);
        if (idx < count) {
            renderSettingsRowAt(row, idx, idx == focus);
        } else {
            canvas_.fillRect(layout::kMarginX, static_cast<int16_t>(kListTopY + row * kListRowStep),
                             gfx::Canvas::kWidth - layout::kMarginX * 2, kListRowH, false);
        }
    }
    drawScrollbar(canvas_, kListTopY, static_cast<int16_t>(kListPageRows * kListRowStep - 2),
                  count, kListPageRows, curPage);
}

void AppController::renderSettingsRowAt(uint16_t visibleRow, uint16_t itemIndex, bool selected) {
    const uint16_t count = activeSettingsCount();
    if (itemIndex >= count) return;
    const int16_t y = static_cast<int16_t>(kListTopY + visibleRow * kListRowStep);
    char valBuf[32]{};
    ListRowOptions opts{};
    opts.hasScrollbar = count > kListPageRows;

    if (settingsGroup_ < 0) {
        opts.leftIcon = kGroupIcons[itemIndex];
        opts.chevron = true;
        formatSettingsGroupSummary(static_cast<uint8_t>(itemIndex), valBuf, sizeof(valBuf));
        drawListRow(canvas_, uiFont_, y, kListRowH, text(kGroupLabelIds[itemIndex]), valBuf, selected, opts);
        return;
    }

    const uint16_t settingId = settingIdAt(itemIndex);
    formatSettingValue(settingId, valBuf, sizeof(valBuf));
    drawListRow(canvas_, uiFont_, y, kListRowH, text(kSettingsLabelIds[settingId]), valBuf, selected, opts);
}

void AppController::renderDeviceInfoOverlay() {
    canvas_.clear(true);
    drawHeaderBar(canvas_, uiFont_, text(StrId::kDevInfoTitle), app_info::kVersion);

    auto drawTagPair = [&](int16_t x, int16_t y, int16_t tagW, const char* tag,
                           const char* value, uint16_t maxValW) {
        canvas_.fillRect(x, y, tagW, 15, true);
        const uint16_t tw = uiFont_.measureText(tag);
        uiFont_.drawText(canvas_, static_cast<int16_t>(x + (tagW - static_cast<int16_t>(tw)) / 2),
                         static_cast<int16_t>(y + (15 - uiFont_.pixelSize()) / 2), tag, false);
        uiFont_.drawTextEllipsis(canvas_, static_cast<int16_t>(x + tagW + 5),
                                 static_cast<int16_t>(y + (15 - uiFont_.pixelSize()) / 2),
                                 maxValW, value, true);
    };

    char fwVal[32];
    std::snprintf(fwVal, sizeof(fwVal), "%s", app_info::kName);
    char sdVal[32];
    std::snprintf(sdVal, sizeof(sdVal), "%s (%s)",
                  telemetry_.sdReady ? text(StrId::kDevInfoSdReady) : text(StrId::kDevInfoSdNone),
                  telemetry_.sdDiag ? telemetry_.sdDiag : "-");
    const char* fontName = nullptr;
    if (telemetry_.externalFontLoaded && telemetry_.loadedFontName && telemetry_.loadedFontName[0] != '\0') {
        fontName = telemetry_.loadedFontName;
    } else {
        fontName = text(StrId::kDevInfoFontBuiltin);
    }

    char batVal[16];
    std::snprintf(batVal, sizeof(batVal), "%u%%", static_cast<unsigned>(telemetry_.batteryPct));
    char heapVal[16];
    if (telemetry_.freeHeapBytes > 0) {
        std::snprintf(heapVal, sizeof(heapVal), "%u.%uK",
                      static_cast<unsigned>(telemetry_.freeHeapBytes / 1024u),
                      static_cast<unsigned>(((telemetry_.freeHeapBytes % 1024u) * 10u) / 1024u));
    } else {
        std::snprintf(heapVal, sizeof(heapVal), "--");
    }
    char epdVal[24];
    std::snprintf(epdVal, sizeof(epdVal), "F%u/P%u",
                  static_cast<unsigned>(scheduler_.totalFullRefreshes()),
                  static_cast<unsigned>(scheduler_.totalPartialRefreshes()));

    // Left column (x=8..164)
    drawTagPair(8, 28, 38, text(StrId::kDevTagFw), fwVal, 110);
    drawTagPair(8, 52, 38, "SD", sdVal, 110);
    drawTagPair(8, 76, 38, text(StrId::kDevTagFont), fontName, 110);

    // Center vertical divider
    canvas_.drawVLine(166, 26, 70, true);

    // Right column (x=174..290)
    drawTagPair(174, 28, 38, text(StrId::kDevTagBat), batVal, 72);
    drawTagPair(174, 52, 38, text(StrId::kDevTagHeap), heapVal, 72);
    drawTagPair(174, 76, 38, text(StrId::kDevTagEpd), epdVal, 72);

    canvas_.drawDottedHLine(8, 102, static_cast<int16_t>(gfx::Canvas::kWidth - 16), 2, true);
    const char* hint = text(StrId::kDevInfoCloseHint);
    const uint16_t hw = uiFont_.measureText(hint);
    uiFont_.drawTextEllipsis(canvas_,
                             (hw + 16 < gfx::Canvas::kWidth) ? static_cast<int16_t>((gfx::Canvas::kWidth - hw) / 2) : 8,
                             109, static_cast<uint16_t>(gfx::Canvas::kWidth - 16), hint, true);
}

}  // namespace ui

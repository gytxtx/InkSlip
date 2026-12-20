#include "app_controller.h"

#include <cstdio>
#include <cstring>
#include "app_info.h"
#include "telemetry.h"
#include "widgets.h"
#include "view_helpers.h"

namespace ui {

namespace {
enum SettingsItem : uint16_t {
    kSetLanguage = 0,
    kSetOrientation,
    kSetFontSize,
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
    kSettingsCount,
    kSetAutoTurn = kSettingsCount,
};

constexpr uint16_t kReaderLayoutCount = 8;
const SettingsItem kReaderLayoutItems[kReaderLayoutCount] = {
    kSetOrientation,
    kSetFontSize,
    kSetLayout,
    kSetStatusBar,
    kSetKinsoku,
    kSetWordWrap,
    kSetFullClean,
    kSetAutoTurn,
};

const StrId kSettingsLabelIds[kSettingsCount + 1] = {
    StrId::kSetLanguage,
    StrId::kSetOrientation,
    StrId::kSetFontSize,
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
            return commit(display_sched::RefreshHint::kRegionPartial);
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
                              text(StrId::kResetOk), resetConfirmOkSelected_);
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

    if (ev == input::InputEvent::kMidShort || ev == input::InputEvent::kRightShort) {
        const uint16_t prev = cur.focusIndex;
        cur.focusIndex = (ev == input::InputEvent::kRightShort)
                             ? static_cast<uint16_t>((cur.focusIndex + 1u) % kSettingsCount)
                             : static_cast<uint16_t>((cur.focusIndex + kSettingsCount - 1u) % kSettingsCount);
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
        return activateSettingItem(cur.focusIndex);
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

RenderResult AppController::handleReaderLayout(input::InputEvent ev) {
    auto& cur = router_.current();
    if (ev == input::InputEvent::kMidShort || ev == input::InputEvent::kRightShort) {
        const uint16_t prev = cur.focusIndex;
        cur.focusIndex = (ev == input::InputEvent::kRightShort)
                             ? static_cast<uint16_t>((cur.focusIndex + 1u) % kReaderLayoutCount)
                             : static_cast<uint16_t>((cur.focusIndex + kReaderLayoutCount - 1u) % kReaderLayoutCount);
        const uint16_t prevPage = prev / kListPageRows;
        const uint16_t nextPage = cur.focusIndex / kListPageRows;
        if (prevPage != nextPage) {
            renderReaderLayoutFull();
            return commit(display_sched::RefreshHint::kRegionPartial);
        }
        renderReaderLayoutRowAt(prev % kListPageRows, prev, false);
        renderReaderLayoutRowAt(cur.focusIndex % kListPageRows, cur.focusIndex, true);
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
    canvas_.clear(true);
    const uint16_t focus = router_.current().focusIndex % kReaderLayoutCount;
    const uint16_t curPage = focus / kListPageRows;
    const uint16_t totalPages = static_cast<uint16_t>((kReaderLayoutCount + kListPageRows - 1) / kListPageRows);

    char pageBuf[16];
    std::snprintf(pageBuf, sizeof(pageBuf), "%u/%u",
                  static_cast<unsigned>(curPage + 1), static_cast<unsigned>(totalPages));
    drawHeaderBar(canvas_, uiFont_, text(StrId::kMenuType), pageBuf);

    const uint16_t startIdx = curPage * kListPageRows;
    for (uint16_t row = 0; row < kListPageRows; ++row) {
        const uint16_t idx = startIdx + row;
        if (idx < kReaderLayoutCount) {
            renderReaderLayoutRowAt(row, idx, idx == focus);
        } else {
            canvas_.fillRect(layout::kMarginX, static_cast<int16_t>(kListTopY + row * kListRowH),
                             gfx::Canvas::kWidth - layout::kMarginX * 2, kListRowH, false);
        }
    }
}

void AppController::renderReaderLayoutRowAt(uint16_t visibleRow, uint16_t itemIndex, bool selected) {
    if (itemIndex >= kReaderLayoutCount) return;
    const SettingsItem setting = kReaderLayoutItems[itemIndex];
    const int16_t y = static_cast<int16_t>(kListTopY + visibleRow * kListRowH);
    char valBuf[24];
    formatSettingValue(setting, valBuf, sizeof(valBuf));
    drawListRow(canvas_, uiFont_, y, kListRowH,
                text(kSettingsLabelIds[setting]), valBuf, selected);
}

void AppController::formatSettingValue(uint16_t itemIndex, char* out, size_t outCap) const {
    switch (itemIndex) {
        case kSetLanguage:
            std::snprintf(out, outCap, "%s",
                          (currentLang() == Lang::kEn) ? text(StrId::kValLangEn)
                                                       : text(StrId::kValLangZh));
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

RenderResult AppController::activateSettingItem(uint16_t itemIndex) {
    bool modified = false;
    switch (itemIndex) {
        case kSetLanguage:
            config_->setLanguage((config_->language() == 0) ? 1u : 0u);
            configChanged_ = true;
            renderSettingsFull();
            return commit(display_sched::RefreshHint::kRegionPartial);
        case kSetOrientation:
            config_->setReaderPortrait(!config_->readerPortrait());
            readerLayoutDirty_ = true;
            modified = true;
            break;
        case kSetFontSize:
            config_->fontPixelSize = static_cast<uint8_t>(
                nextPresetValue(sanitizeFontSize(config_->fontPixelSize), kFontSizePresets));
            fontReloadPending_ = true;
            readerLayoutDirty_ = true;
            modified = true;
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
            return commit(display_sched::RefreshHint::kRegionPartial);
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
            return commit(display_sched::RefreshHint::kRegionPartial);
        case kSetResetConfig:
            settingsOverlay_ = SettingsOverlay::kResetConfirm;
            resetConfirmOkSelected_ = false;  // Default to Cancel for safety
            drawConfirmDialog(canvas_, uiFont_, text(StrId::kResetTitle),
                              text(StrId::kResetMsg), text(StrId::kResetCancel),
                              text(StrId::kResetOk), false);
            return commit(display_sched::RefreshHint::kRegionPartial);
        case kSetAutoTurn:
            autoTurnSeconds_ = nextPresetValue(autoTurnSeconds_, kAutoTurnPresets);
            if (router_.current().page == PageId::kReaderLayout) {
                const auto focus = router_.current().focusIndex;
                renderReaderLayoutRowAt(focus % kListPageRows, focus, true);
                return commit(display_sched::RefreshHint::kRegionPartial);
            }
            break;
        default:
            break;
    }

    if (modified) {
        configChanged_ = true;
        if (router_.current().page == PageId::kReaderLayout) {
            const auto focus = router_.current().focusIndex;
            renderReaderLayoutRowAt(focus % kListPageRows, focus, true);
        } else {
            renderSettingsRowAt(itemIndex % kListPageRows, itemIndex, true);
        }
        return commit(display_sched::RefreshHint::kRegionPartial);
    }
    return unchanged();
}

void AppController::renderZone() {
    canvas_.clear(true);
    char value[16];
    formatZone(value, sizeof(value), zoneDraft_);
    drawHeaderBar(canvas_, uiFont_, text(StrId::kSetZone), nullptr);
    drawListRow(canvas_, uiFont_, 28, 24, text(StrId::kClockHeader), value, true);
    uiFont_.drawText(canvas_, 12, 66, text(StrId::kZoneKeys), true);
    uiFont_.drawText(canvas_, 12, 92, text(StrId::kZoneConfirm), true);
}

void AppController::renderSettingsFull() {
    canvas_.clear(true);
    const uint16_t focus = router_.current().focusIndex % kSettingsCount;
    const uint16_t curPage = focus / kListPageRows;
    const uint16_t totalPages = static_cast<uint16_t>((kSettingsCount + kListPageRows - 1) / kListPageRows);

    char pageBuf[16];
    std::snprintf(pageBuf, sizeof(pageBuf), "%u/%u",
                  static_cast<unsigned>(curPage + 1), static_cast<unsigned>(totalPages));
    drawHeaderBar(canvas_, uiFont_, text(StrId::kSettingsHeader), pageBuf);

    const uint16_t startIdx = curPage * kListPageRows;
    for (uint16_t row = 0; row < kListPageRows; ++row) {
        const uint16_t idx = startIdx + row;
        if (idx < kSettingsCount) {
            renderSettingsRowAt(row, idx, idx == focus);
        } else {
            canvas_.fillRect(layout::kMarginX, static_cast<int16_t>(kListTopY + row * kListRowH),
                             gfx::Canvas::kWidth - layout::kMarginX * 2, kListRowH, false);
        }
    }
}

void AppController::renderSettingsRowAt(uint16_t visibleRow, uint16_t itemIndex, bool selected) {
    if (itemIndex >= kSettingsCount) return;
    const int16_t y = static_cast<int16_t>(kListTopY + visibleRow * kListRowH);
    char valBuf[24];
    formatSettingValue(itemIndex, valBuf, sizeof(valBuf));
    drawListRow(canvas_, uiFont_, y, kListRowH,
                text(kSettingsLabelIds[itemIndex]), valBuf, selected);
}

void AppController::renderDeviceInfoOverlay() {
    const int16_t x = 18;
    const int16_t y = 14;
    const int16_t w = 260;
    const int16_t h = 100;
    canvas_.fillRect(x, y, w, h, false);
    canvas_.drawRect(x, y, w, h, true);
    canvas_.drawRect(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1),
                     static_cast<int16_t>(w - 2), static_cast<int16_t>(h - 2), true);

    uiFont_.drawTextEllipsis(canvas_, static_cast<int16_t>(x + 10), static_cast<int16_t>(y + 8),
                             static_cast<uint16_t>(w - 20), text(StrId::kDevInfoTitle), true);
    canvas_.drawHLine(static_cast<int16_t>(x + 8), static_cast<int16_t>(y + 24),
                      static_cast<int16_t>(w - 16), true);

    char line1[64];
    std::snprintf(line1, sizeof(line1), text(StrId::kDevInfoFwBatFmt),
                  app_info::kName, app_info::kVersion,
                  static_cast<unsigned>(telemetry_.batteryPct));
    uiFont_.drawTextEllipsis(canvas_, static_cast<int16_t>(x + 10), static_cast<int16_t>(y + 30),
                             static_cast<uint16_t>(w - 20), line1, true);

    char line2[64];
    std::snprintf(line2, sizeof(line2), text(StrId::kDevInfoSdFmt),
                  telemetry_.sdReady ? text(StrId::kDevInfoSdReady) : text(StrId::kDevInfoSdNone),
                  telemetry_.sdDiag ? telemetry_.sdDiag : "-");
    uiFont_.drawTextEllipsis(canvas_, static_cast<int16_t>(x + 10), static_cast<int16_t>(y + 48),
                             static_cast<int16_t>(w - 20), line2, true);

    char line3[80];
    const char* fontName = (config_->activeFontPath[0] != '\0')
                               ? baseFileName(config_->activeFontPath)
                               : text(StrId::kDevInfoFontBuiltin);
    if (telemetry_.freeHeapBytes > 0) {
        std::snprintf(line3, sizeof(line3), "%s %uK F%u/P%u", fontName,
                      static_cast<unsigned>(telemetry_.freeHeapBytes / 1024u),
                      static_cast<unsigned>(scheduler_.totalFullRefreshes()),
                      static_cast<unsigned>(scheduler_.totalPartialRefreshes()));
    } else {
        std::snprintf(line3, sizeof(line3), text(StrId::kDevInfoFontFmt), fontName);
    }
    uiFont_.drawTextEllipsis(canvas_, static_cast<int16_t>(x + 10), static_cast<int16_t>(y + 66),
                             static_cast<int16_t>(w - 20), line3, true);

    uiFont_.drawTextEllipsis(canvas_, static_cast<int16_t>(x + 10), static_cast<int16_t>(y + 84),
                             static_cast<uint16_t>(w - 20), text(StrId::kDevInfoCloseHint), true);
}

}  // namespace ui

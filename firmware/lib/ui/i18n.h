#pragma once

#include <cstdint>

namespace ui {

enum class Lang : uint8_t {
    kZhCn = 0,
    kEn   = 1,
    kCount = 2,
};

inline Lang langFromConfig(uint8_t raw) {
    return (raw == 1u) ? Lang::kEn : Lang::kZhCn;
}

enum class StrId : uint16_t {
    // Mode select
    kModeHeader = 0,
    kModeRead,
    kModeClock,
    kModeWeather,
    kModeSync,
    kModeSetup,
    kModeLastRead,
    kModeHint,

    // Reader menu
    kMenuToc,
    kMenuJump,
    kMenuType,
    kMenuBooks,
    kMenuMore,

    // Reader & Quick Sleep
    kDefaultBookTitle,
    kPreviewChapter,
    kQuickSleepTitle,
    kQuickSleepMsg,
    kQuickSleepStay,
    kQuickSleepOk,
    kSleepLowBatTitle,
    kSleepWakeHint,

    // Library
    kLibraryHeader,
    kLibraryEmptyFmt,
    kLibraryHintSd,
    kLibraryHintNoSd,
    kLibraryMetaNew,
    kFileParent,
    kFileSdRoot,
    kFileFlashRoot,
    kFileDirTag,
    kFileDelTitle,
    kFileDelMsg,
    kFileDelOk,

    // TOC / Chapters
    kTocHeader,
    kTocEmpty,

    // Clock
    kClockHeader,
    kClockIndoor,
    kClockOutdoor,

    // Weather
    kWeatherHeader,
    kWeatherIndoorFmt,
    kHintBack,

    // Web Transfer
    kTransferHeader,
    kTransferReady,
    kTransferPrompt,
    kTransferBackHint,
    kTransferSwitchHint,
    kTransferPassLabel,
    kTransferQrWifi,
    kTransferQrWebAp,
    kTransferQrWebSta,
    kTransferConnecting,
    kTransferError,

    // Settings header & labels
    kSettingsHeader,
    kSetLanguage,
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
    kZoneKeys,
    kZoneConfirm,
    kSetRightKeyPin,
    kSetManualClean,
    kSetDeviceInfo,
    kSetResetConfig,
    kSetAutoTurn,

    // Settings values
    kValLangZh,
    kValLangEn,
    kValOrientLand,
    kValOrientPort,
    kValFontSizeFmt,
    kValLayoutStd,
    kValLayoutCmp,
    kValLayoutCmf,
    kValLayoutLrg,
    kValPagesFmt,
    kValShow,
    kValHide,
    kValOn,
    kValOff,
    kValWordKeep,
    kValWordSplit,
    kValMinutesFmt,
    kValSecondsFmt,
    kValRightSleep,
    kValRightSync,
    kValRightClean,
    kValBootModes,
    kValBootReader,
    kValRun,
    kValView,
    kValAuto,

    // Reset confirm dialog
    kResetTitle,
    kResetMsg,
    kResetCancel,
    kResetOk,

    // Device info overlay
    kDevInfoTitle,
    kDevInfoFwBatFmt,
    kDevInfoSdFmt,
    kDevInfoSdReady,
    kDevInfoSdNone,
    kDevInfoFontFmt,
    kDevInfoFontBuiltin,
    kDevInfoFontBuiltinFull,
    kDevInfoFontEmergency,
    kDevInfoCloseHint,
    kBookmark,
    kPreviousPosition,
    kPosition,
    kSaveFailed,
    kOpenFailed,
    kDeleteFailed,
    kBookmarkFull,
    kPrevChapter,
    kNextChapter,
    kWeatherNoData,

    // Redesigned UI strings (Home, File Action Menu, Reader, Jump, Clock/Weather, Grouped Settings, Sleep/Notice)
    kResumeBadge,
    kNoRecentBook,
    kActOpenRead,
    kActUseFont,
    kActUseBuiltinFont,
    kActRestore,
    kActDelete,
    kTagReading,
    kTagActive,
    kTagRestore,
    kFileParentShort,
    kMenuBookmarked,
    kMenuAddBookmark,
    kJumpSlider,
    kJumpHintLand,
    kJumpHintPort,
    kClockToWeatherHint,
    kWeatherDayPrefix,
    kSetGrpReading,
    kSetGrpPower,
    kSetGrpHardware,
    kSetGrpSystem,
    kSleepStatus,
    kSleepLowBatMsg,
    kNoticeTitle,

    kCount,
};

const char* tr(Lang lang, StrId id);

}  // namespace ui

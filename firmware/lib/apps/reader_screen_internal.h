#pragma once

#include "chapter_scanner.h"
#include "config_generated.h"
#include "font_renderer.h"
#include "i18n_generated.h"
#include "text_encoding.h"

namespace apps::reader_detail {

constexpr int16_t kStatusBarH = 16;
constexpr int16_t kLargeStatusBarH = 20;
constexpr uint16_t kLayoutItemCount = 7u;

inline int16_t statusBarHeightFor(core::Rect viewport) {
    return viewport.h >= 200 ? kLargeStatusBarH : kStatusBarH;
}

inline services::i18n::Lang activeLang(const services::Config* cfg) {
    return services::i18n::langFromConfig(cfg ? cfg->locale : 0u);
}

inline const char* encodingLabel(reader::TextEncoding enc, services::i18n::Lang lang) {
    using services::i18n::StrId;
    using services::i18n::tr;
    switch (enc) {
        case reader::TextEncoding::kUtf16LE: return tr(lang, StrId::kReaderEncodingUtf16Le);
        case reader::TextEncoding::kUtf16BE: return tr(lang, StrId::kReaderEncodingUtf16Be);
        case reader::TextEncoding::kUtf8:
        default: return tr(lang, StrId::kReaderEncodingUtf8);
    }
}

inline const char* encodingPrefLabel(reader::EncodingPreference pref, services::i18n::Lang lang) {
    using services::i18n::StrId;
    using services::i18n::tr;
    switch (pref) {
        case reader::EncodingPreference::kUtf8: return tr(lang, StrId::kReaderEncodingUtf8);
        case reader::EncodingPreference::kUtf16LE: return tr(lang, StrId::kReaderEncodingUtf16Le);
        case reader::EncodingPreference::kUtf16BE: return tr(lang, StrId::kReaderEncodingUtf16Be);
        case reader::EncodingPreference::kAuto:
        default: return tr(lang, StrId::kReaderEncodingAuto);
    }
}

inline const char* layoutPresetLabel(uint8_t layoutVal, services::i18n::Lang lang) {
    using services::i18n::StrId;
    using services::i18n::tr;
    switch (static_cast<services::LayoutPreset>(layoutVal)) {
        case services::LayoutPreset::kCompact: return tr(lang, StrId::kSettingsLayoutCmp);
        case services::LayoutPreset::kComfort: return tr(lang, StrId::kSettingsLayoutCmf);
        case services::LayoutPreset::kLarge: return tr(lang, StrId::kSettingsLayoutLrg);
        case services::LayoutPreset::kStandard:
        default: return tr(lang, StrId::kSettingsLayoutStd);
    }
}

constexpr int16_t kNoChapter = -1;
constexpr int16_t kScanning = -2;
constexpr int16_t kChapterLimit = -3;

inline int16_t chapterAt(const reader::ChapterScanner& chapters, uint32_t offset) {
    if (chapters.cursor() <= offset) {
        if (!chapters.isComplete()) return kScanning;
        if (chapters.count() == reader::ChapterScanner::kMaxChapters) return kChapterLimit;
    }
    for (uint16_t i = chapters.count(); i > 0; --i) {
        if (chapters.entry(i - 1).byteOffset <= offset) return static_cast<int16_t>(i - 1);
    }
    return kNoChapter;
}

inline int16_t summaryHeight(core::Rect vp) { return vp.w < 200 ? 64 : 34; }

inline const gfx::IFontSource* readerFallbackSource(const gfx::FontRenderer& font) {
    const gfx::IFontSource* fallback = font.fallbackSource();
    return fallback ? fallback : font.primarySource();
}

}  // namespace apps::reader_detail

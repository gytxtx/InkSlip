#pragma once

#include <cstdint>
#include "canvas.h"
#include "font_renderer.h"
#include "page_index.h"
#include "stream_if.h"
#include "text_encoding.h"
#include "text_paginator.h"

namespace reader {

// High-level streaming TXT reader coordinating TextPaginator + PageIndex + Canvas rendering.
class ReaderEngine {
public:
    ReaderEngine(const gfx::FontRenderer& font, LayoutConfig cfg = {});

    bool open(const hal::IReadStream* stream, hal::IIndexStore* indexStore = nullptr,
              uint32_t resumeByteOffset = 0, EncodingPreference preference = EncodingPreference::kAuto);

    bool changeEncoding(EncodingPreference preference);
    EncodingPreference preference() const { return preference_; }
    // Original byte chosen by resume/jump, retained across reflow until the next page turn.
    uint32_t readingPosition() const { return position_; }
    const hal::IReadStream* stream() const { return stream_; }

    void setYieldHook(void (*hook)()) { index_.setYieldHook(hook); }
    void close() {
        stream_ = nullptr;
        indexStore_ = nullptr;
        currentPage_ = {};
        currentPageIndex_ = 0;
        encoding_ = {};
        position_ = 0;
        preference_ = EncodingPreference::kAuto;
        paginator_.setEncoding(TextEncoding::kUtf8);
    }
    bool isOpen() const { return stream_ != nullptr; }
    TextEncoding textEncoding() const { return paginator_.encoding(); }
    const EncodingDetection& encodingDetection() const { return encoding_; }

    // Apply page delta (supports coalesced multi-page jumps like +3 or -2).
    // Returns true if current page changed.
    bool turnPages(int32_t delta);

    // Jump directly to the page containing byteOffset (for TOC / bookmarks).
    bool jumpToByteOffset(uint32_t byteOffset);

    // Cooperative background indexing tick (call when idle).
    uint16_t backgroundIndexStep(uint16_t maxPages = 8);

    // Change layout config while preserving current reading byte offset.
    void updateLayout(LayoutConfig cfg, hal::IIndexStore* indexStore = nullptr);

    // Render current page text onto Canvas (Plan C margins).
    void renderBody(gfx::Canvas& canvas, int16_t marginX = 12, int16_t topY = 4) const;

    uint32_t currentPageNumber() const { return currentPageIndex_ + 1; }  // 1-based
    uint32_t totalPagesKnown() const { return index_.indexedPages(); }
    bool isIndexComplete() const { return index_.isComplete(); }
    uint32_t currentByteOffset() const { return currentPage_.startOffset; }
    uint32_t currentFileSize() const { return stream_ ? stream_->size() : 0u; }
    uint8_t progressPercent() const;
    const PageLayout& currentLayout() const { return currentPage_; }
    const LayoutConfig& layoutConfig() const { return paginator_.config(); }

private:
    bool rebuildAt(uint32_t offset);
    bool loadPageAtIndex(uint32_t pageIdx);

    const gfx::FontRenderer& font_;
    TextPaginator paginator_;
    PageIndex index_;
    const hal::IReadStream* stream_ = nullptr;
    hal::IIndexStore* indexStore_ = nullptr;
    uint32_t currentPageIndex_ = 0;
    uint32_t position_ = 0;
    EncodingPreference preference_ = EncodingPreference::kAuto;
    EncodingDetection encoding_{};
    PageLayout currentPage_{};
};

}  // namespace reader

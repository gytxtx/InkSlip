#include "reader_engine.h"

#include <algorithm>

namespace reader {

ReaderEngine::ReaderEngine(const gfx::FontRenderer& font, LayoutConfig cfg)
    : font_(font), paginator_(font, cfg) {}

bool ReaderEngine::open(const hal::IReadStream* stream, hal::IIndexStore* indexStore,
                        uint32_t resumeByteOffset, EncodingPreference preference) {
    close();
    if (!stream) return false;
    stream_ = stream;
    indexStore_ = indexStore;
    encoding_ = detectTextEncoding(*stream);
    preference_ = preference;
    if (!encoding_.readError && rebuildAt(resumeByteOffset)) return true;
    close();
    return false;
}

bool ReaderEngine::changeEncoding(EncodingPreference preference) {
    if (!stream_) return false;
    const auto detection = detectTextEncoding(*stream_);
    if (detection.readError) return false;
    const auto previous = encoding_;
    const auto previousPref = preference_;
    const auto previousSize = index_.fileSize();
    encoding_ = detection;
    preference_ = preference;
    if (rebuildAt(position_)) return true;

    // Page contents only change after a successful layout. Reconstruct the
    // previous index lazily if the new one failed partway through a read.
    encoding_ = previous;
    preference_ = previousPref;
    paginator_.setEncoding(resolveEncoding(preference_, encoding_.encoding));
    index_.open(previousSize, paginator_.indexHash());
    return false;
}

bool ReaderEngine::rebuildAt(uint32_t offset) {
    paginator_.setEncoding(resolveEncoding(preference_, encoding_.encoding));
    // A signature alone is an empty book. There is no page offset
    // before EOF to persist in the index.
    const bool bomOnly = encoding_.encoding == textEncoding() && encoding_.bomBytes == stream_->size();
    index_.open(bomOnly ? 0 : stream_->size(), paginator_.indexHash(), bomOnly ? nullptr : indexStore_);
    if (!index_.fileSize()) {
        currentPage_ = {};
        currentPageIndex_ = 0;
        position_ = 0;
        currentPage_.startOffset = currentPage_.nextOffset = stream_->size();
        currentPage_.reachedEof = true;
        return true;
    }

    return jumpToByteOffset(offset);
}

bool ReaderEngine::loadPageAtIndex(uint32_t pageIdx) {
    if (!stream_) return false;
    bool ready = index_.ensureIndexedThrough(*stream_, paginator_, pageIdx);
    if (!ready && !index_.isComplete() && index_.persistent()) {
        // Flash may have filled since boot. Reconstruct from the source in bounded RAM.
        index_.open(stream_->size(), paginator_.indexHash(), nullptr);
        ready = index_.ensureIndexedThrough(*stream_, paginator_, pageIdx);
    }
    if (!ready) {
        if (!index_.isComplete() || !index_.indexedPages()) return false;
        pageIdx = index_.indexedPages() - 1;
    }
    uint32_t off = 0;
    if (!index_.getPageOffset(pageIdx, off)) {
        return false;
    }
    if (off >= stream_->size()) return false;
    auto page = paginator_.layoutPage(*stream_, off);
    if (page.readError) return false;
    currentPageIndex_ = pageIdx;
    currentPage_ = page;
    position_ = page.startOffset;
    return true;
}

bool ReaderEngine::turnPages(int32_t delta) {
    if (!stream_ || delta == 0) return false;

    int64_t target = static_cast<int64_t>(currentPageIndex_) + static_cast<int64_t>(delta);
    if (target < 0) target = 0;

    const uint32_t targetIdx = static_cast<uint32_t>(target);
    if (targetIdx == currentPageIndex_) return false;

    const uint32_t prev = currentPageIndex_;
    const uint32_t anchor = position_;
    loadPageAtIndex(targetIdx);
    // An attempted turn past EOF can resolve to the same page.
    if (currentPageIndex_ == prev) position_ = anchor;
    return currentPageIndex_ != prev;
}

bool ReaderEngine::jumpToByteOffset(uint32_t byteOffset) {
    if (!stream_) return false;
    if (!index_.fileSize()) return false;
    const auto locate = [&]() {
        const auto page = index_.locatePageByOffset(*stream_, paginator_, byteOffset);
        if (page == PageIndex::kNotFound || !loadPageAtIndex(page)) return false;
        if (byteOffset >= currentPage_.startOffset && byteOffset < currentPage_.nextOffset)
            position_ = byteOffset;
        return true;
    };
    if (locate()) return true;
    if (!index_.persistent()) return false;
    index_.open(stream_->size(), paginator_.indexHash(), nullptr);
    return locate();
}

uint16_t ReaderEngine::backgroundIndexStep(uint16_t maxPages) {
    if (!stream_ || !index_.persistent() || index_.isComplete()) return 0;
    return index_.stepIndex(*stream_, paginator_, maxPages);
}

void ReaderEngine::updateLayout(LayoutConfig cfg, hal::IIndexStore* indexStore) {
    const auto previous = paginator_.config();
    paginator_.setConfig(cfg);
    if (!stream_ || !index_.fileSize()) return;

    // Relocate in place. Only loadPageAtIndex commits a successfully read page.
    auto* nextStore = indexStore ? indexStore : indexStore_;
    index_.open(stream_->size(), paginator_.indexHash(), nextStore);
    if (jumpToByteOffset(position_)) {
        indexStore_ = nextStore;
        return;
    }
    // Keep the last readable page and rebuild its offsets lazily after an I/O error.
    paginator_.setConfig(previous);
    index_.open(stream_->size(), paginator_.indexHash(), nullptr);
}

uint8_t ReaderEngine::progressPercent() const {
    if (!stream_ || stream_->size() == 0) return 0;
    if (index_.isComplete() && index_.indexedPages() > 0) {
        const uint32_t pct = ((currentPageIndex_ + 1ULL) * 100u) / index_.indexedPages();
        return static_cast<uint8_t>(std::min<uint32_t>(100u, pct));
    }
    const uint32_t endOff = currentPage_.nextOffset;
    const uint32_t pct = (static_cast<uint64_t>(endOff) * 100u) / stream_->size();
    return static_cast<uint8_t>(std::min<uint32_t>(100u, pct));
}

void ReaderEngine::renderBody(gfx::Canvas& canvas, int16_t marginX, int16_t topY) const {
    if (!stream_) return;
    StreamWindow win(*stream_);
    char lineBuf[TextPaginator::kMaxLineBytes];
    const uint8_t step = paginator_.config().lineStepPx;
    const uint16_t maxW = paginator_.config().maxWidthPx;

    for (uint8_t i = 0; i < currentPage_.lineCount; ++i) {
        const LineSpan& span = currentPage_.lines[i];
        if (span.byteLen == 0) continue;
        TextDecoder decoder(win, textEncoding(), span.startOffset);
        const uint32_t end = span.startOffset + span.byteLen;
        size_t n = 0;
        while (decoder.offset() < end) {
            DecodedChar ch;
            if (!decoder.next(ch) || ch.end > end || n + 4 > sizeof(lineBuf)) return;
            n += encodeUtf8(ch.codepoint, lineBuf + n);
        }
        const int16_t y = static_cast<int16_t>(topY + i * step);
        if (!span.hardBreak && maxW > 0u) {
            font_.drawTextJustified(canvas, marginX, y, maxW,
                                    lineBuf, n, true);
        } else {
            font_.drawText(canvas, marginX, y, lineBuf, n, true);
        }
    }
}

}  // namespace reader

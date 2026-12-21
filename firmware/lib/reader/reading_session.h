#pragma once
#include "bookmark_store.h"
#include "chapter_scanner.h"
#include "library_if.h"
#include "reader_engine.h"

namespace reader {

// Couples a live stream to its records. A sample/guide never owns user progress.
class ReadingSession {
public:
    bool attach(hal::IBookLibrary& library, ReaderEngine& engine, BookmarkStore* marks,
                ChapterScanner* chapters, uint32_t legacyOffset) {
        reset();
        const auto* stream = library.activeStream();
        if (!stream) return false;
        if (marks) {
            marks->clear();
            if (auto* store = library.activeBookmarkStore())
                marks->load(*store, stream->size());
            if (marks->hasResume()) legacyOffset = marks->resumeOffset();
        }
        const auto preference = marks ? marks->preference() : EncodingPreference::kAuto;
        if (!engine.open(stream, library.activeIndexStore(), legacyOffset, preference)) {
            engine.close();
            library.closeActiveBook();
            return false;
        }
        if (chapters) {
            chapters->reset(engine.textEncoding());
            chapters->scanStep(*stream, 4096);
        }
        stream_ = stream;
        return true;
    }

    void reset() { stream_ = nullptr; turns_ = 0; timing_ = false; }
    bool active() const { return stream_ != nullptr; }
    bool dirty() const { return turns_ != 0; }
    bool moved(uint32_t count) {
        turns_ = count >= 5u - turns_ ? 5 : static_cast<uint8_t>(turns_ + count);
        return turns_ >= 5;
    }
    bool due(uint32_t now) {
        if (!dirty()) return false;
        if (!timing_) { since_ = now; timing_ = true; }
        return now - since_ >= 60000u;
    }
    bool save(hal::IBookLibrary& library, const ReaderEngine& engine, BookmarkStore* marks) {
        if (!active() || stream_ != library.activeStream() || !engine.isOpen()) return false;
        auto* store = library.activeBookmarkStore();
        if (marks && store) {
            marks->setPreference(engine.preference());
            marks->setResume(engine.readingPosition());
            if (!marks->save(*store, stream_->size())) {
                turns_ = 5;
                timing_ = false;
                return false;
            }
        }
        turns_ = 0;
        timing_ = false;
        return true;
    }

private:
    const hal::IReadStream* stream_ = nullptr;
    uint32_t since_ = 0;
    uint8_t turns_ = 0;
    bool timing_ = false;
};

}  // namespace reader

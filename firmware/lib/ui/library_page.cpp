#include "app_controller.h"

#include <cstdio>
#include <cstring>
#include "icons.h"
#include "telemetry.h"
#include "view_helpers.h"
#include "widgets.h"

namespace ui {

namespace {

void formatSizeShort(uint32_t bytes, char* out, size_t outCap) {
    if (bytes >= 1048576u) {
        std::snprintf(out, outCap, "%u.%uM",
                      static_cast<unsigned>(bytes / 1048576u),
                      static_cast<unsigned>(((bytes % 1048576u) * 10u) / 1048576u));
    } else if (bytes >= 1024u) {
        std::snprintf(out, outCap, "%uK", static_cast<unsigned>(bytes / 1024u));
    } else {
        std::snprintf(out, outCap, "%uB", static_cast<unsigned>(bytes));
    }
}

bool endsWithIgnoreCase(const char* s, const char* suffix) {
    if (!s || !suffix) return false;
    const size_t sl = std::strlen(s);
    const size_t el = std::strlen(suffix);
    if (sl < el) return false;
    const char* p = s + (sl - el);
    for (size_t i = 0; i < el; ++i) {
        char a = p[i];
        char b = suffix[i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

}  // namespace

uint8_t AppController::libraryActionCount(const hal::BookEntry& entry) const {
    if (entry.isDir || entry.isParent) return 0u;
    if (endsWithIgnoreCase(entry.name, ".txt")) return 3u;       // Open, Delete, Cancel
    if (endsWithIgnoreCase(entry.name, ".rfnt")) return 2u;      // Use Font, Cancel
    if (endsWithIgnoreCase(entry.name, ".txt.del")) return 2u;   // Restore, Cancel
    return 0u;
}

RenderResult AppController::handleLibrary(input::InputEvent ev) {
    auto& cur = router_.current();
    const uint16_t total = libraryRowCount();

    // 1) Delete confirmation modal (defaults to Cancel for safety)
    if (libraryOverlay_ == LibraryOverlay::kDeleteConfirm) {
        if (ev == input::InputEvent::kMidShort || ev == input::InputEvent::kRightShort) {
            libraryDeleteOkSelected_ = !libraryDeleteOkSelected_;
            drawConfirmDialog(canvas_, uiFont_, text(StrId::kFileDelTitle),
                              text(StrId::kFileDelMsg), text(StrId::kResetCancel),
                              text(StrId::kFileDelOk), libraryDeleteOkSelected_, icons::kTrash16);
            return commit(display_sched::RefreshHint::kRegionPartial);
        }
        if (ev == input::InputEvent::kRightLong) {
            const bool doDelete = libraryDeleteOkSelected_;
            libraryOverlay_ = LibraryOverlay::kNone;
            libraryActionFocus_ = 0;
            libraryDeleteOkSelected_ = false;
            if (doDelete && library_ && total > 0) {
                const uint16_t idx = cur.focusIndex % total;
                if (library_->deleteEntry(idx)) {
                    const uint16_t newTotal = library_->count();
                    if (newTotal == 0) {
                        cur.focusIndex = 0;
                    } else if (cur.focusIndex >= newTotal) {
                        cur.focusIndex = static_cast<uint16_t>(newTotal - 1u);
                    }
                } else {
                    renderLibraryFull();
                    return notice(StrId::kDeleteFailed);
                }
            }
            renderLibraryFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        if (ev == input::InputEvent::kMidLong) {
            libraryOverlay_ = LibraryOverlay::kNone;
            libraryActionFocus_ = 0;
            libraryDeleteOkSelected_ = false;
            renderLibraryFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        return unchanged();
    }

    // 2) File Action Sheet modal
    if (libraryOverlay_ == LibraryOverlay::kActionSheet) {
        if (total == 0) {
            libraryOverlay_ = LibraryOverlay::kNone;
            renderLibraryFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        const uint16_t idx = cur.focusIndex % total;
        hal::BookEntry entry{};
        uint8_t actCount = 2u;  // Fallback demo: Open / Cancel
        bool hasEntry = false;
        if (library_) {
            hasEntry = library_->getEntry(idx, entry);
            actCount = hasEntry ? libraryActionCount(entry) : 0u;
            if (actCount == 0u) {
                libraryOverlay_ = LibraryOverlay::kNone;
                renderLibraryFull();
                return commit(display_sched::RefreshHint::kForceFullClean);
            }
        }

        if (ev == input::InputEvent::kMidShort || ev == input::InputEvent::kRightShort) {
            libraryActionFocus_ = (ev == input::InputEvent::kRightShort)
                                      ? static_cast<uint8_t>((libraryActionFocus_ + 1u) % actCount)
                                      : static_cast<uint8_t>((libraryActionFocus_ + actCount - 1u) % actCount);
            renderLibraryActionSheet();
            return commit(display_sched::RefreshHint::kRegionPartial);
        }
        if (ev == input::InputEvent::kMidLong) {
            libraryOverlay_ = LibraryOverlay::kNone;
            libraryActionFocus_ = 0;
            renderLibraryFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        if (ev == input::InputEvent::kRightLong) {
            const uint8_t chosen = static_cast<uint8_t>(libraryActionFocus_ % actCount);
            libraryOverlay_ = LibraryOverlay::kNone;
            libraryActionFocus_ = 0;

            // Cancel is always the last action item
            if (chosen == actCount - 1u) {
                renderLibraryFull();
                return commit(display_sched::RefreshHint::kForceFullClean);
            }

            if (!library_) {
                activeBookIndex_ = idx;
                readerPage_ = 1;
                router_.showReader();
                renderCurrentPageFull();
                return commit(display_sched::RefreshHint::kForceFullClean);
            }

            if (endsWithIgnoreCase(entry.name, ".txt")) {
                if (chosen == 0u) {  // Open & Read
                    if (readerEngine_) {
                        if (std::strlen(entry.path) >= sizeof(config_->lastBookPath) || !saveProgress()) {
                            renderLibraryFull();
                            return notice(StrId::kSaveFailed);
                        }
                        if (library_->openBook(idx) &&
                            attachBook(entry.path, entry.name, entry.fromSd)) {
                            activeBookIndex_ = idx;
                            configChanged_ = true;
                            router_.showReader();
                            renderCurrentPageFull();
                            return commit(display_sched::RefreshHint::kForceFullClean);
                        }
                        if (!library_->activeStream()) {
                            session_.reset();
                            readerEngine_->close();
                            resumeLastBook();
                        }
                        renderLibraryFull();
                        return notice(StrId::kOpenFailed);
                    }
                    renderLibraryFull();
                    return commit(display_sched::RefreshHint::kForceFullClean);
                }
                if (chosen == 1u) {  // Delete File
                    const bool isActive = config_->matchesLastBook(entry.path, entry.fromSd) &&
                                          readerEngine_ && readerEngine_->isOpen();
                    if (isActive) {
                        renderLibraryFull();
                        return notice(StrId::kDeleteFailed);
                    }
                    renderLibraryFull();
                    libraryOverlay_ = LibraryOverlay::kDeleteConfirm;
                    libraryDeleteOkSelected_ = false;
                    drawConfirmDialog(canvas_, uiFont_, text(StrId::kFileDelTitle),
                                      text(StrId::kFileDelMsg), text(StrId::kResetCancel),
                                      text(StrId::kFileDelOk), false, icons::kTrash16);
                    return commit(display_sched::RefreshHint::kRegionPartial);
                }
            } else if (endsWithIgnoreCase(entry.name, ".rfnt") && chosen == 0u) {
                const bool isActive = (config_->activeFontPath[0] != '\0' &&
                                       std::strcmp(config_->activeFontPath, entry.path) == 0);
                if (isActive) {
                    config_->activeFontPath[0] = '\0';
                } else {
                    if (std::strlen(entry.path) >= sizeof(config_->activeFontPath)) {
                        renderLibraryFull();
                        return notice(StrId::kOpenFailed);
                    }
                    std::snprintf(config_->activeFontPath, sizeof(config_->activeFontPath),
                                  "%.*s",
                                  static_cast<int>(sizeof(config_->activeFontPath) - 1),
                                  entry.path);
                }
                configChanged_ = true;
                fontChanged_ = true;
                renderLibraryFull();
                return commit(display_sched::RefreshHint::kForceFullClean);
            } else if (endsWithIgnoreCase(entry.name, ".txt.del") && chosen == 0u) {
                if (!library_->restoreEntry(idx)) {
                    renderLibraryFull();
                    return notice(StrId::kOpenFailed);
                }
                renderLibraryFull();
                return commit(display_sched::RefreshHint::kForceFullClean);
            }

            renderLibraryFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        return unchanged();
    }

    // 3) Main file list navigation
    if ((ev == input::InputEvent::kMidShort || ev == input::InputEvent::kRightShort) && total > 0) {
        const uint16_t prev = cur.focusIndex;
        cur.focusIndex = (ev == input::InputEvent::kRightShort)
                             ? static_cast<uint16_t>((cur.focusIndex + 1u) % total)
                             : static_cast<uint16_t>((cur.focusIndex + total - 1u) % total);
        const uint16_t prevPage = prev / kListPageRows;
        const uint16_t nextPage = cur.focusIndex / kListPageRows;
        if (prevPage != nextPage) {
            renderLibraryFull();
            return commit(display_sched::RefreshHint::kRegionPartial);
        }
        renderLibraryRowAt(prev % kListPageRows, prev, false);
        renderLibraryRowAt(cur.focusIndex % kListPageRows, cur.focusIndex, true);
        return commit(display_sched::RefreshHint::kRegionPartial);
    }

    if (ev == input::InputEvent::kRightLong && total > 0) {
        const uint16_t idx = cur.focusIndex % total;
        if (library_) {
            hal::BookEntry entry{};
            if (!library_->getEntry(idx, entry)) return unchanged();
            // Directories and parent entries navigate immediately without a modal
            if (entry.isDir || entry.isParent) {
                if (library_->enterDirectory(idx)) {
                    cur.focusIndex = 0;
                    renderLibraryFull();
                    return commit(display_sched::RefreshHint::kForceFullClean);
                }
                return unchanged();
            }
            if (libraryActionCount(entry) > 0u) {
                libraryOverlay_ = LibraryOverlay::kActionSheet;
                libraryActionFocus_ = 0;
                renderLibraryActionSheet();
                return commit(display_sched::RefreshHint::kRegionPartial);
            }
            return unchanged();
        }
        // Fallback demo list -> also opens action sheet
        libraryOverlay_ = LibraryOverlay::kActionSheet;
        libraryActionFocus_ = 0;
        renderLibraryActionSheet();
        return commit(display_sched::RefreshHint::kRegionPartial);
    }

    if (ev == input::InputEvent::kMidLong) {
        if (library_ && library_->supportsFileManager() && library_->navigateUp()) {
            cur.focusIndex = 0;
            renderLibraryFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
        if (router_.pop()) {
            renderCurrentPageFull();
            return commit(display_sched::RefreshHint::kForceFullClean);
        }
    }
    return unchanged();
}

uint16_t AppController::libraryRowCount() const {
    return library_ ? library_->count() : kLibraryCount;
}

void AppController::renderLibraryFull() {
    canvas_.clear(true);
    const uint16_t total = libraryRowCount();
    const uint16_t focus = (total > 0) ? (router_.current().focusIndex % total) : 0;
    const uint16_t curPage = focus / kListPageRows;
    const uint16_t totalPages = (total == 0) ? 1 : static_cast<uint16_t>((total + kListPageRows - 1) / kListPageRows);

    char pageBuf[16];
    std::snprintf(pageBuf, sizeof(pageBuf), "%u/%u",
                  static_cast<unsigned>(curPage + 1), static_cast<unsigned>(totalPages));
    const char* headerTitle = text(StrId::kLibraryHeader);
    if (library_ && library_->supportsFileManager()) {
        const char* loc = library_->currentLocation();
        if (loc && loc[0] != '\0' && std::strcmp(loc, "STORAGE") != 0) {
            headerTitle = loc;
        }
    }
    drawHeaderBar(canvas_, uiFont_, headerTitle, pageBuf);

    if (total == 0) {
        char msg[64];
        std::snprintf(msg, sizeof(msg), text(StrId::kLibraryEmptyFmt),
                      telemetry_.sdDiag ? telemetry_.sdDiag : text(StrId::kDevInfoSdNone));
        uiFont_.drawTextEllipsis(canvas_, 12, 42, 272, msg, true);
        uiFont_.drawTextEllipsis(canvas_, 12, 62, 272,
                                 telemetry_.sdReady ? text(StrId::kLibraryHintSd)
                                                    : text(StrId::kLibraryHintNoSd),
                                 true);
        return;
    }

    const uint16_t startIdx = curPage * kListPageRows;
    for (uint16_t row = 0; row < kListPageRows; ++row) {
        const uint16_t idx = startIdx + row;
        if (idx < total) {
            renderLibraryRowAt(row, idx, idx == focus);
        } else {
            canvas_.fillRect(layout::kMarginX, static_cast<int16_t>(kListTopY + row * kListRowStep),
                             gfx::Canvas::kWidth - layout::kMarginX * 2, kListRowH, false);
        }
    }
    drawScrollbar(canvas_, kListTopY, static_cast<int16_t>(kListPageRows * kListRowStep - 2),
                  total, kListPageRows, curPage);
}

void AppController::renderLibraryRowAt(uint16_t visibleRow, uint16_t itemIndex, bool selected) {
    const int16_t y = static_cast<int16_t>(kListTopY + visibleRow * kListRowStep);
    const bool hasScroll = libraryRowCount() > kListPageRows;
    const uint8_t savedFontPx = font_.targetPixelSize();
    // Clamp large external fonts (e.g. 20/24px) to 16px so rows fit cleanly inside 22px height.
    font_.setTargetPixelSize(listRowTargetFontPx(font_.nativePixelSize()));

    ListRowOptions opts{};
    opts.rightFont = &uiFont_;
    opts.hasScrollbar = hasScroll;

    if (library_) {
        hal::BookEntry entry{};
        if (library_->getEntry(itemIndex, entry)) {
            if (entry.isParent) {
                opts.leftIcon = icons::kParent16;
                drawListRow(canvas_, uiFont_, y, kListRowH, text(StrId::kFileParentShort), nullptr, selected, opts);
            } else if (entry.isDir && std::strcmp(entry.path, "/") == 0) {
                opts.leftIcon = icons::kFolder16;
                const char* label = entry.fromSd ? text(StrId::kFileSdRoot) : text(StrId::kFileFlashRoot);
                drawListRow(canvas_, uiFont_, y, kListRowH, label, text(StrId::kFileDirTag), selected, opts);
            } else if (entry.isDir) {
                opts.leftIcon = icons::kFolder16;
                drawListRow(canvas_, font_, y, kListRowH, entry.name, text(StrId::kFileDirTag), selected, opts);
            } else if (endsWithIgnoreCase(entry.name, ".txt.del")) {
                opts.leftIcon = icons::kRotateCcw16;
                drawListRow(canvas_, font_, y, kListRowH, entry.name, text(StrId::kTagRestore), selected, opts);
            } else if (endsWithIgnoreCase(entry.name, ".rfnt")) {
                opts.leftIcon = icons::kType16;
                const bool activeFont = (config_->activeFontPath[0] != '\0' &&
                                         std::strcmp(config_->activeFontPath, entry.path) == 0);
                if (activeFont) {
                    opts.badge = true;
                    drawListRow(canvas_, font_, y, kListRowH, entry.name, text(StrId::kTagActive), selected, opts);
                } else {
                    char meta[16];
                    formatSizeShort(entry.fileSize, meta, sizeof(meta));
                    drawListRow(canvas_, font_, y, kListRowH, entry.name, meta, selected, opts);
                }
            } else {
                const bool isReading = config_->matchesLastBook(entry.path, entry.fromSd);
                opts.leftIcon = isReading ? icons::kBookOpen16 : icons::kFile16;
                if (isReading) {
                    opts.badge = true;
                    char badgeBuf[16];
                    if (readerEngine_ && readerEngine_->isOpen()) {
                        std::snprintf(badgeBuf, sizeof(badgeBuf), "%s %u%%",
                                      text(StrId::kTagReading),
                                      static_cast<unsigned>(readerEngine_->progressPercent()));
                    } else {
                        std::snprintf(badgeBuf, sizeof(badgeBuf), "%s", text(StrId::kTagReading));
                    }
                    drawListRow(canvas_, font_, y, kListRowH, entry.name, badgeBuf, selected, opts);
                } else {
                    char meta[16];
                    formatSizeShort(entry.fileSize, meta, sizeof(meta));
                    drawListRow(canvas_, font_, y, kListRowH, entry.name, meta, selected, opts);
                }
            }
        }
        font_.setTargetPixelSize(savedFontPx);
        return;
    }

    if (itemIndex < kLibraryCount) {
        opts.leftIcon = (itemIndex == activeBookIndex_) ? icons::kBookOpen16 : icons::kFile16;
        opts.badge = (itemIndex == activeBookIndex_);
        const char* meta = kLibraryMeta[itemIndex] ? kLibraryMeta[itemIndex] : text(StrId::kLibraryMetaNew);
        drawListRow(canvas_, font_, y, kListRowH, kLibraryTitles[itemIndex], meta, selected, opts);
    }
    font_.setTargetPixelSize(savedFontPx);
}

void AppController::renderLibraryActionSheet() {
    const uint16_t total = libraryRowCount();
    if (total == 0) return;
    const uint16_t idx = router_.current().focusIndex % total;

    ActionSheetItem items[3]{};
    uint8_t count = 0;
    const char* title = nullptr;
    const uint8_t* titleIcon = icons::kFile16;

    if (library_) {
        hal::BookEntry entry{};
        if (!library_->getEntry(idx, entry)) return;
        title = entry.name;
        if (endsWithIgnoreCase(entry.name, ".txt")) {
            const bool isActive = config_->matchesLastBook(entry.path, entry.fromSd) &&
                                  readerEngine_ && readerEngine_->isOpen();
            titleIcon = isActive ? icons::kBookOpen16 : icons::kFile16;
            items[0] = {icons::kBookOpen16, text(StrId::kActOpenRead), nullptr};
            items[1] = {icons::kTrash16, text(StrId::kActDelete),
                        isActive ? text(StrId::kTagReading) : nullptr};
            items[2] = {icons::kParent16, text(StrId::kResetCancel), nullptr};
            count = 3;
        } else if (endsWithIgnoreCase(entry.name, ".rfnt")) {
            titleIcon = icons::kType16;
            const bool isActive = (config_->activeFontPath[0] != '\0' &&
                                   std::strcmp(config_->activeFontPath, entry.path) == 0);
            items[0] = {icons::kType16,
                        isActive ? text(StrId::kActUseBuiltinFont) : text(StrId::kActUseFont),
                        nullptr};
            items[1] = {icons::kParent16, text(StrId::kResetCancel), nullptr};
            count = 2;
        } else if (endsWithIgnoreCase(entry.name, ".txt.del")) {
            titleIcon = icons::kRotateCcw16;
            items[0] = {icons::kRotateCcw16, text(StrId::kActRestore), nullptr};
            items[1] = {icons::kParent16, text(StrId::kResetCancel), nullptr};
            count = 2;
        }
    } else {
        title = kLibraryTitles[idx % kLibraryCount];
        titleIcon = icons::kBookOpen16;
        items[0] = {icons::kBookOpen16, text(StrId::kActOpenRead), nullptr};
        items[1] = {icons::kParent16, text(StrId::kResetCancel), nullptr};
        count = 2;
    }

    if (count > 0) {
        drawActionSheet(canvas_, uiFont_, title, titleIcon, items, count, libraryActionFocus_);
    }
}

}  // namespace ui

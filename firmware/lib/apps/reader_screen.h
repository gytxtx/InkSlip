#pragma once

#include "screen.h"
#include "text_paginator.h"

namespace apps {

class ReaderScreen final : public runtime::IScreen {
public:
    ReaderScreen();
    core::AppId appId() const override { return core::AppId::kReader; }
    core::SleepPolicy sleepPolicy() const override { return core::SleepPolicy::kReader; }
    bool wantsSystemBar() const override { return showSystemBar_; }
    bool wantsPortrait() const override { return portrait_; }
    const char* barTitle() const override;

    void onEnter(runtime::ScreenContext& ctx) override;
    void onSuspend(runtime::ScreenContext& ctx) override;
    void onResume(runtime::ScreenContext& ctx) override;
    void onExit(runtime::ScreenContext& ctx) override;
    bool persistBeforeModeChange(runtime::ScreenContext& ctx) override;
    void onEvent(const core::Event& ev, runtime::ScreenContext& ctx) override;
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage) override;

    uint32_t currentOffset() const { return currentOffset_; }
    uint32_t currentPage() const { return currentPage_; }
    bool hasPendingUnsavedProgress() const { return progressDirty_; }
    bool hasReadError() const { return page_.readError; }

private:
    static constexpr uint16_t kDlgMenu = 301u;
    static constexpr uint16_t kDlgFontSize = 302u;
    static constexpr uint16_t kDlgChapters = 303u;
    static constexpr uint16_t kDlgJumpMenu = 304u;
    static constexpr uint16_t kDlgJumpPercent = 305u;
    static constexpr uint16_t kDlgJumpPage = 306u;
    static constexpr uint16_t kDlgBookmarks = 307u;
    static constexpr uint16_t kDlgTypeMenu = 308u;
    static constexpr uint16_t kDlgAutoTurn = 309u;
    static constexpr uint16_t kDlgEncoding = 310u;
    static constexpr uint16_t kDlgBookInfo = 311u;

    runtime::ReaderWorkspace* workspace() const;
    void mountWorkspaceAndBook(runtime::ScreenContext& ctx, const char* bookPath, bool preserveOffset);
    void releaseWorkspace(runtime::ScreenContext& ctx);
    void loadExternalFont(runtime::ScreenContext& ctx, runtime::ReaderWorkspace* ws);
    reader::LayoutConfig buildLayoutConfig(core::Rect viewport, const services::Config& cfg,
                                           uint32_t fontId) const;
    void drawPage(runtime::ReaderWorkspace& ws, gfx::Canvas& canvas, const gfx::FontRenderer& font,
                  core::Rect viewport, core::Rect damage);
    void openPageIndexForLayout(runtime::ReaderWorkspace& ws, uint32_t idxHash);
    void reflowCurrentPage(const gfx::FontRenderer& font, core::Rect viewport);
    bool persistProgress(runtime::ScreenContext& ctx);
    bool advanceToNextPage(runtime::ScreenContext& ctx, bool showEofToast);
    void applyEncodingPreference(runtime::ScreenContext& ctx, runtime::ReaderWorkspace& ws,
                                 reader::EncodingPreference pref);

    class ChapterScanTask final : public core::ICooperativeTask {
    public:
        void bind(runtime::WorkArena* arena, runtime::ArenaHandle<runtime::ReaderWorkspace> handle) {
            arena_ = arena;
            handle_ = handle;
            cancelled_ = false;
        }
        const char* name() const override { return "chapter_scan"; }
        core::Status step(const core::TaskBudget& budget, core::TaskProgress& outProgress) override;
        bool isDone() const override;
        void cancel() override {
            cancelled_ = true;
            arena_ = nullptr;
            handle_.reset();
        }

    private:
        runtime::WorkArena* arena_ = nullptr;
        runtime::ArenaHandle<runtime::ReaderWorkspace> handle_{};
        bool cancelled_ = false;
    };

    runtime::WorkArena* arenaRef_ = nullptr;
    vfs::MountTable* vfsRef_ = nullptr;
    runtime::ArenaHandle<runtime::ReaderWorkspace> wsHandle_{};
    ChapterScanTask chapterTask_{};
    const services::Config* cfgRef_ = nullptr;
    const services::ReadingRun* readingRunRef_ = nullptr;
    const services::AutoTurnController* autoTurnRef_ = nullptr;
    reader::BookIdentity identity_{};
    char bookPath_[128]{};
    bool showSystemBar_ = true;
    bool portrait_ = false;
    bool layoutDirty_ = true;
    bool progressDirty_ = false;
    bool notifiedAutoTurnCap_ = false;
    uint32_t currentOffset_ = 0u;
    uint32_t currentPage_ = 0u;
    uint32_t lastFooterMinute_ = 0u;
    uint8_t unsavedTurns_ = 0u;
    core::Rect lastViewport_{};
    reader::PageLayout page_{};
};

}  // namespace apps

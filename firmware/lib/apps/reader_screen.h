#pragma once

#include "layer.h"
#include "screen.h"
#include "text_paginator.h"
#include "widgets.h"

namespace apps {

class ReaderScreen final : public runtime::IScreen {
public:
    ReaderScreen();
    core::AppId appId() const override { return core::AppId::kReader; }
    core::SleepPolicy sleepPolicy() const override { return core::SleepPolicy::kReader; }
    // ReaderScreen disables global L1 SystemBar and owns bottom ReaderStatusBar (ADR-0022).
    bool wantsSystemBar() const override { return false; }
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
    enum class SubView : uint8_t {
        kBody = 0,
        kToc,
        kLayout,
    };

    // Compact L2 Reader Menu Overlay (landscape 5-tile 20x20 dock / portrait 5-row 16x16 drawer).
    class ReaderMenuOverlay final : public compositor::IOverlay {
    public:
        static constexpr uint8_t kItemCount = 5u;

        void configure(uint16_t requestId, uint8_t locale, bool bookmarked) {
            requestId_ = requestId;
            locale_ = locale;
            bookmarked_ = bookmarked;
            focus_ = 0u;
        }

        core::Rect bounds(core::Rect viewport) const override;
        void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                    core::Rect viewport, core::Rect damage) override;
        bool onAction(core::Action action, core::DialogResultData& outResult, bool& outDismissed) override;

    private:
        uint16_t requestId_ = 0u;
        uint8_t locale_ = 0u;
        uint8_t focus_ = 0u;
        bool bookmarked_ = false;
    };

    static constexpr uint16_t kDlgMenu = 301u;
    static constexpr uint16_t kDlgJumpMenu = 304u;
    static constexpr uint16_t kDlgJumpPercent = 305u;
    static constexpr uint16_t kDlgJumpPage = 306u;
    static constexpr uint16_t kDlgBookmarks = 307u;
    static constexpr uint16_t kDlgBookInfo = 311u;

    runtime::ReaderWorkspace* workspace() const;
    void mountWorkspaceAndBook(runtime::ScreenContext& ctx, const char* bookPath, bool preserveOffset);
    void releaseWorkspace(runtime::ScreenContext& ctx);
    void loadExternalFont(runtime::ScreenContext& ctx, runtime::ReaderWorkspace* ws);
    void syncStatusTelemetry(const runtime::AppState& state, int16_t utcOffsetMinutes);
    void enterSubView(SubView view, runtime::ScreenContext& ctx);
    void syncSubList(core::Rect viewport);
    void handleSubViewAction(core::Action action, runtime::ScreenContext& ctx);
    void renderSubView(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                       core::Rect viewport, core::Rect damage);
    reader::LayoutConfig buildLayoutConfig(core::Rect viewport, const services::Config& cfg,
                                           uint32_t fontId) const;
    void drawPage(runtime::ReaderWorkspace& ws, gfx::Canvas& canvas, const gfx::FontRenderer& font,
                  core::Rect viewport, core::Rect damage);
    void drawReaderStatusBar(runtime::ReaderWorkspace& ws, gfx::Canvas& canvas,
                             const gfx::FontRenderer& font, core::Rect viewport);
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
    ReaderMenuOverlay menuOverlay_{};
    uikit::ListView subList_{};
    SubView subView_ = SubView::kBody;
    const services::Config* cfgRef_ = nullptr;
    const services::ReadingRun* readingRunRef_ = nullptr;
    const services::AutoTurnController* autoTurnRef_ = nullptr;
    reader::BookIdentity identity_{};
    char bookPath_[128]{};
    char clockText_[8]{};
    uint8_t batteryPct_ = 0u;
    bool batteryValid_ = false;
    bool showStatusBar_ = true;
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

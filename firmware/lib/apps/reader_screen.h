#pragma once

#include "screen.h"
#include "text_paginator.h"

namespace apps {

class ReaderScreen final : public runtime::IScreen {
public:
    core::AppId appId() const override { return core::AppId::kReader; }
    core::SleepPolicy sleepPolicy() const override { return core::SleepPolicy::kReader; }
    bool wantsSystemBar() const override { return showSystemBar_; }
    bool wantsPortrait() const override { return portrait_; }
    const char* barTitle() const override;

    void onEnter(runtime::ScreenContext& ctx) override;
    void onExit(runtime::ScreenContext& ctx) override;
    void onEvent(const core::Event& ev, runtime::ScreenContext& ctx) override;
    void render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                core::Rect viewport, core::Rect damage) override;

    uint32_t currentOffset() const { return currentOffset_; }
    uint32_t currentPage() const { return currentPage_; }

private:
    static constexpr uint16_t kDlgMenu = 301u;
    static constexpr uint16_t kDlgFontSize = 302u;
    static constexpr uint16_t kDlgChapters = 303u;

    void loadExternalFont(runtime::ScreenContext& ctx);
    reader::LayoutConfig buildLayoutConfig(core::Rect viewport, const services::Config& cfg,
                                           uint32_t fontId) const;
    void reflowCurrentPage(const gfx::FontRenderer& font, core::Rect viewport);
    void persistProgress(runtime::ScreenContext& ctx);

    runtime::ReaderWorkspace* ws_ = nullptr;
    const services::Config* cfgRef_ = nullptr;
    bool showSystemBar_ = true;
    bool portrait_ = false;
    bool layoutDirty_ = true;
    uint32_t currentOffset_ = 0u;
    uint32_t currentPage_ = 0u;
    uint8_t unsavedTurns_ = 0u;
    core::Rect lastViewport_{};
    reader::PageLayout page_{};
};

}  // namespace apps

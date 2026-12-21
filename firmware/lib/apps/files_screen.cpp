#include "files_screen.h"
#include "fhs_paths.h"
#include "file_browser.h"
#include "i18n_generated.h"
#include "icons.h"
#include "system_bar.h"

#include <cstdio>
#include <cstring>

namespace apps {

// Keep the permanent screen in .bss instead of storing its buffers in the image.
FilesScreen::FilesScreen() = default;

const char* FilesScreen::barTitle() const {
    const auto lang = services::i18n::langFromConfig(cfg_ ? cfg_->locale : 0u);
    return services::i18n::tr(lang, services::i18n::StrId::kFilesTitle);
}

runtime::FilesWorkspace* FilesScreen::workspace() const {
    return arenaRef_ ? arenaRef_->resolve(wsHandle_) : nullptr;
}

void FilesScreen::mountAndReload(runtime::ScreenContext& ctx, const char* dir,
                                 uint16_t restoreSelection) {
    cfg_ = &ctx.config;
    arenaRef_ = &ctx.arena;
    (void)ctx.arena.acquireFiles(core::AppId::kFiles, &wsHandle_);
    lastViewport_ = ctx.compositor.viewport();
    reloadDir(ctx, (dir && dir[0]) ? dir : "/");
    if (runtime::FilesWorkspace* ws = workspace()) {
        if (restoreSelection < ws->count) {
            list_.setSelected(restoreSelection);
        }
    }
}

void FilesScreen::releaseWorkspace(runtime::ScreenContext& ctx) {
    if (runtime::FilesWorkspace* ws = workspace()) {
        if (std::strlen(ws->currentDir) < sizeof(savedDir_)) {
            std::snprintf(savedDir_, sizeof(savedDir_), "%.127s", ws->currentDir);
        } else {
            std::snprintf(savedDir_, sizeof(savedDir_), "/");
        }
        savedSelected_ = list_.selected();
    }
    (void)ctx.arena.release(wsHandle_);
    arenaRef_ = nullptr;
}

void FilesScreen::onEnter(runtime::ScreenContext& ctx) {
    mountAndReload(ctx, savedDir_[0] ? savedDir_ : "/", 0u);
}

void FilesScreen::onSuspend(runtime::ScreenContext& ctx) {
    releaseWorkspace(ctx);
}

void FilesScreen::onResume(runtime::ScreenContext& ctx) {
    mountAndReload(ctx, savedDir_[0] ? savedDir_ : "/", savedSelected_);
}

void FilesScreen::onExit(runtime::ScreenContext& ctx) {
    releaseWorkspace(ctx);
    savedDir_[0] = '\0';
    savedSelected_ = 0u;
}

void FilesScreen::reloadDir(runtime::ScreenContext& ctx, const char* dir) {
    runtime::FilesWorkspace* ws = workspace();
    if (!ws) return;
    char norm[vfs::MountTable::kMaxPathLen];
    if (!vfs::normalizePath(dir, norm, sizeof(norm))) {
        std::snprintf(norm, sizeof(norm), "/");
    }
    std::snprintf(ws->currentDir, sizeof(ws->currentDir), "%s", norm);
    if (std::strlen(norm) < sizeof(savedDir_)) {
        std::snprintf(savedDir_, sizeof(savedDir_), "%.127s", norm);
    } else {
        std::snprintf(savedDir_, sizeof(savedDir_), "/");
    }
    vfs::FileBrowser browser(ctx.vfs);
    ws->count = browser.list(ws->currentDir, ws->entries, runtime::FilesWorkspace::kMaxEntries);
    syncList(ctx.compositor.viewport());
    list_.setSelected(0u);
    ctx.compositor.invalidate(ctx.compositor.contentRect());
}

void FilesScreen::syncList(core::Rect viewport) {
    runtime::FilesWorkspace* ws = workspace();
    lastViewport_ = viewport;
    const int16_t top = compositor::SystemBar::kHeight;
    const int16_t hintH = 16;
    const core::Rect area{0, top, viewport.w, static_cast<int16_t>(viewport.h - top - hintH)};
    list_.configure(area, ws ? static_cast<uint16_t>(ws->count) : 0u, 20);
}

bool FilesScreen::buildSelectedPath(char* out, size_t cap) const {
    const runtime::FilesWorkspace* ws = workspace();
    if (!ws || ws->count == 0u || list_.selected() >= ws->count) return false;
    return vfs::joinPath(ws->currentDir, ws->entries[list_.selected()].name, out, cap);
}

void FilesScreen::onEvent(const core::Event& ev, runtime::ScreenContext& ctx) {
    cfg_ = &ctx.config;
    const auto lang = services::i18n::langFromConfig(ctx.config.locale);
    using services::i18n::StrId;
    using services::i18n::tr;
    runtime::FilesWorkspace* ws = workspace();
    if (!ws) return;

    if (ev.type == core::EventType::kDialogResult) {
        if (!ev.data.dialog.accepted) return;
        char fullPath[vfs::MountTable::kMaxPathLen];
        if (!buildSelectedPath(fullPath, sizeof(fullPath))) return;

        if (ev.data.dialog.requestId == kDlgActions) {
            if (ev.data.dialog.value == 0) {
                if (ws->entries[list_.selected()].isDir) {
                    reloadDir(ctx, fullPath);
                } else if (vfs::hasExtensionIgnoreCase(fullPath, ".rfnt")) {
                    std::snprintf(ctx.config.activeFontPath, sizeof(ctx.config.activeFontPath), "%.95s", fullPath);
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                    ctx.commands.push(core::Command::toast(tr(lang, StrId::kFilesFontActivated)));
                } else {
                    ctx.commands.push(core::Command::openBook(fullPath));
                }
            } else if (ev.data.dialog.value == 1) {
                auto* dlg = ctx.overlaySlot.emplace<uikit::ConfirmDialog>(
                    kDlgDeleteConfirm, tr(lang, StrId::kFilesDeleteTitle), tr(lang, StrId::kFilesDeleteMsg),
                    tr(lang, StrId::kCommonCancel), tr(lang, StrId::kFilesDelete), false);
                ctx.compositor.setOverlay(dlg);
            }
        } else if (ev.data.dialog.requestId == kDlgDeleteConfirm) {
            vfs::FileBrowser browser(ctx.vfs);
            if (browser.remove(fullPath)) {
                ctx.commands.push(core::Command::toast(tr(lang, StrId::kFilesDeleted)));
                reloadDir(ctx, ws->currentDir);
            } else {
                ctx.commands.push(core::Command::toast(tr(lang, StrId::kErrorDeleteFailed)));
            }
        }
        return;
    }

    if (ev.type != core::EventType::kAction) return;
    switch (ev.data.action) {
        case core::Action::kPrev: {
            const auto d = list_.moveFocus(-1);
            if (d.changed) ctx.compositor.invalidate(d.damage);
            break;
        }
        case core::Action::kNext: {
            const auto d = list_.moveFocus(1);
            if (d.changed) ctx.compositor.invalidate(d.damage);
            break;
        }
        case core::Action::kConfirm: {
            char fullPath[vfs::MountTable::kMaxPathLen];
            if (!buildSelectedPath(fullPath, sizeof(fullPath))) return;
            const auto& ent = ws->entries[list_.selected()];
            if (ent.isDir) {
                reloadDir(ctx, fullPath);
            } else if (vfs::hasExtensionIgnoreCase(ent.name, ".rfnt")) {
                std::snprintf(ctx.config.activeFontPath, sizeof(ctx.config.activeFontPath), "%.95s", fullPath);
                ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                ctx.commands.push(core::Command::toast(tr(lang, StrId::kFilesFontActivated)));
            } else {
                ctx.commands.push(core::Command::openBook(fullPath));
            }
            break;
        }
        case core::Action::kQuick: {
            if (ws->count > 0u && std::strcmp(ws->currentDir, "/") != 0) {
                const char* items[] = {tr(lang, StrId::kFilesOpen), tr(lang, StrId::kFilesDelete)};
                auto* sheet = ctx.overlaySlot.emplace<uikit::ActionSheet>(
                    kDlgActions, tr(lang, StrId::kFilesActionTitle), items, 2u, 0u);
                ctx.compositor.setOverlay(sheet);
            }
            break;
        }
        case core::Action::kBack: {
            if (std::strcmp(ws->currentDir, "/") == 0) {
                ctx.commands.push(core::Command::simple(core::CommandType::kPopScreen));
            } else {
                char parent[vfs::MountTable::kMaxPathLen];
                if (vfs::parentDir(ws->currentDir, parent, sizeof(parent))) {
                    // Jump from /mnt directly back to / since /mnt itself is not a user root
                    if (std::strcmp(parent, "/mnt") == 0) std::snprintf(parent, sizeof(parent), "/");
                    reloadDir(ctx, parent);
                }
            }
            break;
        }
        default:
            break;
    }
}

void FilesScreen::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                         core::Rect viewport, core::Rect damage) {
    if (viewport != lastViewport_) syncList(viewport);
    const runtime::FilesWorkspace* ws = workspace();
    const auto lang = services::i18n::langFromConfig(cfg_ ? cfg_->locale : 0u);
    using services::i18n::StrId;
    using services::i18n::tr;

    const core::Rect content{0, compositor::SystemBar::kHeight, viewport.w,
                             static_cast<int16_t>(viewport.h - compositor::SystemBar::kHeight - 16)};
    if (!ws || ws->count == 0u) {
        if (content.intersects(damage)) {
            const uint8_t prevPx = font.pixelSize();
            font.setTargetPixelSize(12);
            font.drawTextCentered(canvas, content.x + 8,
                                  static_cast<int16_t>(content.y + content.h / 2 - 6),
                                  static_cast<uint16_t>(content.w - 16),
                                  tr(lang, StrId::kFilesEmptyDir), true);
            font.setTargetPixelSize(prevPx);
        }
    } else {
        list_.render(canvas, font, damage, [&](uint16_t idx) -> uikit::ListItemView {
            const auto& e = ws->entries[idx];
            const uint8_t* icon = e.isDir
                                      ? gfx::icons::kFolder16
                                      : (vfs::hasExtensionIgnoreCase(e.name, ".rfnt")
                                             ? gfx::icons::kType16
                                             : gfx::icons::kBookOpen16);
            return {e.name, e.isDir ? tr(lang, StrId::kFilesDirTag) : nullptr, icon};
        });
    }

    const core::Rect hint{0, static_cast<int16_t>(viewport.h - 16), viewport.w, 16};
    if (hint.intersects(damage)) {
        char hintBuf[64];
        std::snprintf(hintBuf, sizeof(hintBuf), "%.40s  %s", ws ? ws->currentDir : "/",
                      tr(lang, StrId::kFilesHintBackUp));
        uikit::drawKeyHintBar(canvas, font, hint, hintBuf);
    }
}

}  // namespace apps

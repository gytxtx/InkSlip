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
    if (savedDir_[0] != '\0' && std::strcmp(savedDir_, "/") != 0) {
        return savedDir_;
    }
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
    const int16_t top = compositor::SystemBar::heightFor(viewport);
    const int16_t rowH = viewport.h >= 200 ? 24 : 21;
    const core::Rect area{0, top, viewport.w, static_cast<int16_t>(viewport.h - top)};
    list_.configure(area, ws ? static_cast<uint16_t>(ws->count) : 0u, rowH);
}

bool FilesScreen::buildSelectedPath(char* out, size_t cap) const {
    const runtime::FilesWorkspace* ws = workspace();
    if (!ws || ws->count == 0u || list_.selected() >= ws->count) return false;
    return vfs::joinPath(ws->currentDir, ws->entries[list_.selected()].name, out, cap);
}

void FilesScreen::openFileActionSheet(runtime::ScreenContext& ctx) {
    runtime::FilesWorkspace* ws = workspace();
    if (!ws || ws->count == 0u || list_.selected() >= ws->count) return;
    const auto& ent = ws->entries[list_.selected()];
    if (ent.isDir) return;

    const auto lang = services::i18n::langFromConfig(ctx.config.locale);
    using services::i18n::StrId;
    using services::i18n::tr;

    char fullPath[vfs::MountTable::kMaxPathLen];
    if (!buildSelectedPath(fullPath, sizeof(fullPath))) return;

    const bool isFont = vfs::hasExtensionIgnoreCase(ent.name, ".rfnt");
    const bool isDeleted = vfs::hasExtensionIgnoreCase(ent.name, ".del");
    const bool isActiveBook = !isFont && !isDeleted &&
                              ctx.config.lastBookPath[0] != '\0' &&
                              std::strcmp(ctx.config.lastBookPath, fullPath) == 0;
    const bool isActiveReadingFont = isFont &&
                                     ctx.config.activeFontPath[0] != '\0' &&
                                     std::strcmp(ctx.config.activeFontPath, fullPath) == 0;
    const bool isActiveUiFont = isFont &&
                                ctx.config.activeUiFontPath[0] != '\0' &&
                                std::strcmp(ctx.config.activeUiFontPath, fullPath) == 0;

    const uint8_t* titleIcon = isFont ? gfx::icons::kType16
                                      : (isDeleted ? gfx::icons::kTrash16 : gfx::icons::kBookOpen16);
    const char* items[4]{};
    const uint8_t* icons[4]{};
    const char* hints[4]{};
    uint8_t itemCount = 3u;

    if (isFont) {
        items[0] = tr(lang, StrId::kFilesUseFont);
        icons[0] = gfx::icons::kType16;
        hints[0] = isActiveReadingFont ? tr(lang, StrId::kFilesTagActive) : nullptr;
        items[1] = tr(lang, StrId::kFilesUseUiFont);
        icons[1] = gfx::icons::kType16;
        hints[1] = isActiveUiFont ? tr(lang, StrId::kFilesTagActive) : nullptr;
        items[2] = tr(lang, StrId::kFilesDelete);
        icons[2] = gfx::icons::kTrash16;
        hints[2] = nullptr;
        items[3] = tr(lang, StrId::kCommonCancel);
        icons[3] = gfx::icons::kParent16;
        hints[3] = nullptr;
        itemCount = 4u;
    } else if (isDeleted) {
        items[0] = tr(lang, StrId::kFilesRestore);
        icons[0] = gfx::icons::kRotateCcw16;
        hints[0] = nullptr;
    } else {
        items[0] = tr(lang, StrId::kFilesOpen);
        icons[0] = gfx::icons::kBookOpen16;
        hints[0] = isActiveBook ? tr(lang, StrId::kFilesTagReading) : nullptr;
    }
    if (!isFont) {
        items[1] = tr(lang, StrId::kFilesDelete);
        icons[1] = gfx::icons::kTrash16;
        hints[1] = nullptr;
        items[2] = tr(lang, StrId::kCommonCancel);
        icons[2] = gfx::icons::kParent16;
        hints[2] = nullptr;
    }

    auto* sheet = ctx.overlaySlot.emplace<uikit::ActionSheet>(
        kDlgActions, ent.name, items, itemCount, 0u, titleIcon, icons, hints);
    ctx.compositor.setOverlay(sheet);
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
            const int16_t value = ev.data.dialog.value;
            if (vfs::hasExtensionIgnoreCase(fullPath, ".rfnt")) {
                if (value == 0) {
                    std::snprintf(ctx.config.activeFontPath, sizeof(ctx.config.activeFontPath), "%.95s", fullPath);
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                    ctx.commands.push(core::Command::toast(tr(lang, StrId::kFilesFontActivated)));
                    ctx.compositor.invalidate(ctx.compositor.contentRect());
                } else if (value == 1) {
                    std::snprintf(ctx.config.activeUiFontPath, sizeof(ctx.config.activeUiFontPath), "%.95s", fullPath);
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                    ctx.commands.push(core::Command::toast(tr(lang, StrId::kFilesUiFontActivated)));
                    ctx.compositor.invalidate(ctx.compositor.contentRect());
                } else if (value == 2) {
                    auto* dlg = ctx.overlaySlot.emplace<uikit::ConfirmDialog>(
                        kDlgDeleteConfirm, tr(lang, StrId::kFilesDeleteTitle), tr(lang, StrId::kFilesDeleteMsg),
                        tr(lang, StrId::kCommonCancel), tr(lang, StrId::kFilesDelete), false,
                        gfx::icons::kTrash16);
                    ctx.compositor.setOverlay(dlg);
                }
            } else if (value == 0) {
                const auto& ent = ws->entries[list_.selected()];
                if (ent.isDir) {
                    reloadDir(ctx, fullPath);
                } else if (vfs::hasExtensionIgnoreCase(fullPath, ".del")) {
                    const size_t len = std::strlen(fullPath);
                    if (len > 4u) {
                        char restored[vfs::MountTable::kMaxPathLen];
                        std::snprintf(restored, sizeof(restored), "%.*s",
                                      static_cast<int>(len - 4u), fullPath);
                        vfs::FileBrowser browser(ctx.vfs);
                        if (browser.rename(fullPath, restored)) {
                            reloadDir(ctx, ws->currentDir);
                        } else {
                            ctx.commands.push(core::Command::toast(tr(lang, StrId::kErrorSaveFailed)));
                        }
                    }
                } else {
                    ctx.commands.push(core::Command::openBook(fullPath));
                }
            } else if (value == 1) {
                auto* dlg = ctx.overlaySlot.emplace<uikit::ConfirmDialog>(
                    kDlgDeleteConfirm, tr(lang, StrId::kFilesDeleteTitle), tr(lang, StrId::kFilesDeleteMsg),
                    tr(lang, StrId::kCommonCancel), tr(lang, StrId::kFilesDelete), false,
                    gfx::icons::kTrash16);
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
            } else {
                // Dual-key friendly file ActionSheet (Open / Delete / Restore / Use Font, ADR-0022).
                openFileActionSheet(ctx);
            }
            break;
        }
        case core::Action::kQuick: {
            if (ws->count > 0u && std::strcmp(ws->currentDir, "/") != 0) {
                openFileActionSheet(ctx);
            }
            break;
        }
        case core::Action::kBack: {
            if (std::strcmp(ws->currentDir, "/") == 0) {
                ctx.commands.push(core::Command::simple(core::CommandType::kPopScreen));
            } else {
                char exitedName[64]{};
                if (std::strcmp(ws->currentDir, vfs::kSdMountPoint) == 0) {
                    std::snprintf(exitedName, sizeof(exitedName), "mnt/sd");
                } else {
                    std::snprintf(exitedName, sizeof(exitedName), "%.63s", vfs::baseName(ws->currentDir));
                }
                char parent[vfs::MountTable::kMaxPathLen];
                if (vfs::parentDir(ws->currentDir, parent, sizeof(parent))) {
                    // Jump from /mnt directly back to / since /mnt itself is not a user root
                    if (std::strcmp(parent, "/mnt") == 0) std::snprintf(parent, sizeof(parent), "/");
                    reloadDir(ctx, parent);
                    if (exitedName[0]) {
                        for (uint16_t i = 0; i < ws->count; ++i) {
                            if (ws->entries[i].isDir && std::strcmp(ws->entries[i].name, exitedName) == 0) {
                                list_.setSelected(i);
                                break;
                            }
                        }
                    }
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

    const int16_t top = compositor::SystemBar::heightFor(viewport);
    const core::Rect content{0, top, viewport.w, static_cast<int16_t>(viewport.h - top)};
    if (!ws || ws->count == 0u) {
        if (content.intersects(damage)) {
            const uint8_t prevPx = font.pixelSize();
            font.setTargetPixelSize(12);
            const int16_t blockH = 24 + 6 + 12 + 4 + 12;
            const int16_t startY = static_cast<int16_t>(content.y + (content.h - blockH) / 2);
            canvas.drawBitmap1BppProgmem(static_cast<int16_t>(content.x + (content.w - 24) / 2),
                                         startY, gfx::icons::kFolder24, 24, 24, true);
            font.drawTextCentered(canvas, static_cast<int16_t>(content.x + 8),
                                  static_cast<int16_t>(startY + 30),
                                  static_cast<uint16_t>(content.w - 16),
                                  tr(lang, StrId::kFilesEmptyDir), true);
            font.drawTextCentered(canvas, static_cast<int16_t>(content.x + 8),
                                  static_cast<int16_t>(startY + 46),
                                  static_cast<uint16_t>(content.w - 16),
                                  tr(lang, StrId::kFilesHintBackUp), true);
            font.setTargetPixelSize(prevPx);
        }
        return;
    }

    char sizeBuf[16]{};
    list_.render(canvas, font, damage, [&](uint16_t idx) -> uikit::ListItemView {
        const auto& e = ws->entries[idx];
        const bool isFont = !e.isDir && vfs::hasExtensionIgnoreCase(e.name, ".rfnt");
        const bool isDel = !e.isDir && vfs::hasExtensionIgnoreCase(e.name, ".del");
        const uint8_t* icon = e.isDir
                                  ? gfx::icons::kFolder16
                                  : (isFont ? gfx::icons::kType16
                                            : (isDel ? gfx::icons::kTrash16 : gfx::icons::kBookOpen16));
        if (e.isDir) {
            return {e.name, tr(lang, StrId::kFilesDirTag), icon, false, true};
        }
        char fullPath[vfs::MountTable::kMaxPathLen];
        const bool hasPath = vfs::joinPath(ws->currentDir, e.name, fullPath, sizeof(fullPath));
        const bool isReading = hasPath && cfg_ && cfg_->lastBookPath[0] != '\0' &&
                               std::strcmp(cfg_->lastBookPath, fullPath) == 0;
        const bool isActiveFont = isFont && hasPath && cfg_ &&
                                  ((cfg_->activeFontPath[0] != '\0' &&
                                    std::strcmp(cfg_->activeFontPath, fullPath) == 0) ||
                                   (cfg_->activeUiFontPath[0] != '\0' &&
                                    std::strcmp(cfg_->activeUiFontPath, fullPath) == 0));
        if (isReading) {
            return {e.name, tr(lang, StrId::kFilesTagReading), icon, true, false};
        }
        if (isActiveFont) {
            return {e.name, tr(lang, StrId::kFilesTagActive), icon, true, false};
        }
        if (e.size >= 1024u * 1024u) {
            const uint32_t tenths = static_cast<uint32_t>((static_cast<uint64_t>(e.size) * 10u) / (1024u * 1024u));
            std::snprintf(sizeBuf, sizeof(sizeBuf), "%lu.%lu MB",
                          static_cast<unsigned long>(tenths / 10u),
                          static_cast<unsigned long>(tenths % 10u));
        } else if (e.size >= 1024u) {
            std::snprintf(sizeBuf, sizeof(sizeBuf), "%lu KB",
                          static_cast<unsigned long>((e.size + 512u) / 1024u));
        } else {
            std::snprintf(sizeBuf, sizeof(sizeBuf), "%lu B", static_cast<unsigned long>(e.size));
        }
        return {e.name, sizeBuf, icon, false, false};
    });
}

}  // namespace apps

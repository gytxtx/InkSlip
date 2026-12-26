#include "files_screen.h"
#include "fhs_paths.h"
#include "file_browser.h"
#include "i18n_generated.h"
#include "icons.h"
#include "system_bar.h"

#include <cstdio>
#include <cstring>

namespace apps {

namespace {

bool isSimpleMode(const services::Config* cfg) {
    return cfg && cfg->fileManagerMode == static_cast<uint8_t>(services::FileManagerMode::kSimple);
}

bool isUnderSdPath(const char* path) {
    uint8_t number = 0u;
    return path && vfs::parseSdPartitionPath(path, &number);
}

void formatCapacity(uint64_t freeBytes, uint64_t totalBytes, char* out, size_t cap) {
    constexpr double kMiB = 1024.0 * 1024.0;
    constexpr double kGiB = 1024.0 * kMiB;
    if (totalBytes >= static_cast<uint64_t>(kGiB)) {
        std::snprintf(out, cap, "%.1f/%.1fG", static_cast<double>(freeBytes) / kGiB,
                      static_cast<double>(totalBytes) / kGiB);
    } else {
        const unsigned long freeM = static_cast<unsigned long>((freeBytes + 524288u) / (1024u * 1024u));
        const unsigned long totalM = static_cast<unsigned long>((totalBytes + 524288u) / (1024u * 1024u));
        std::snprintf(out, cap, "%lu/%luM", freeM, totalM);
    }
}

}  // namespace

// Keep the permanent screen in .bss instead of storing its buffers in the image.
FilesScreen::FilesScreen() = default;

const char* FilesScreen::barTitle() const {
    const auto lang = services::i18n::langFromConfig(cfg_ ? cfg_->locale : 0u);
    const char* title = nullptr;
    if (simpleView_ == kSimpleRoot) {
        title = services::i18n::tr(lang, services::i18n::StrId::kFilesTitle);
    } else if (simpleView_ == kSimpleInternal) {
        title = services::i18n::tr(lang, services::i18n::StrId::kFilesInternalStorage);
    } else if (simpleView_ == kSimpleDir && savedDir_[0] != '\0') {
        if (std::strcmp(savedDir_, vfs::kBooksDir) == 0) {
            title = services::i18n::tr(lang, services::i18n::StrId::kFilesBooksDir);
        } else if (std::strcmp(savedDir_, vfs::kFontsDir) == 0) {
            title = services::i18n::tr(lang, services::i18n::StrId::kFilesFontsDir);
        } else if (vfs::isSdPartitionRoot(savedDir_)) {
            uint8_t num = 0u;
            (void)vfs::parseSdPartitionPath(savedDir_, &num);
            core::PartitionInfo info{};
            if (findSimplePartition(num, info)) {
                char base[32]{};
                std::snprintf(base, sizeof(base),
                              services::i18n::tr(lang, services::i18n::StrId::kFilesSdPartitionFmt),
                              static_cast<unsigned>(num));
                if (info.state == core::PartitionState::kMounted && info.label[0] != '\0') {
                    INKSLIP_SNPRINTF_P(simpleTitle_, sizeof(simpleTitle_), INKSLIP_PSTR("%.20s - %.11s"), base, info.label);
                } else {
                    INKSLIP_SNPRINTF_P(simpleTitle_, sizeof(simpleTitle_), INKSLIP_PSTR("%s"), base);
                }
                return simpleTitle_;
            }
        } else {
            title = vfs::baseName(savedDir_);
        }
    }
    if (title && title[0] != '\0') return title;
    if (savedDir_[0] != '\0' && std::strcmp(savedDir_, "/") != 0) {
        return savedDir_;
    }
    return services::i18n::tr(lang, services::i18n::StrId::kFilesTitle);
}

runtime::FilesWorkspace* FilesScreen::workspace() const {
    return arenaRef_ ? arenaRef_->resolve(wsHandle_) : nullptr;
}

bool FilesScreen::findSimplePartition(uint8_t number, core::PartitionInfo& out) const {
    if (!sd_) return false;
    const uint8_t count = sd_->partitionCount();
    for (uint8_t i = 0u; i < count; ++i) {
        core::PartitionInfo info{};
        if (sd_->partitionAt(i, info) && info.number == number) {
            out = info;
            return true;
        }
    }
    return false;
}

const char* FilesScreen::partitionStateText(core::PartitionState state,
                                            services::i18n::Lang lang) const {
    using services::i18n::StrId;
    switch (state) {
        case core::PartitionState::kUnsupportedFs:
            return services::i18n::tr(lang, StrId::kFilesSdUnsupportedFs);
        case core::PartitionState::kLimitExceeded:
            return services::i18n::tr(lang, StrId::kFilesSdLimitExceeded);
        case core::PartitionState::kMountFailed:
        default:
            return services::i18n::tr(lang, StrId::kFilesSdMountFailed);
    }
}

void FilesScreen::mountAndReload(runtime::ScreenContext& ctx, const char* dir,
                                 uint16_t restoreSelection) {
    cfg_ = &ctx.config;
    vfs_ = &ctx.vfs;
    sd_ = ctx.sdStorage;
    arenaRef_ = &ctx.arena;
    (void)ctx.arena.acquireFiles(core::AppId::kFiles, &wsHandle_);
    lastViewport_ = ctx.compositor.viewport();
    reloadDir(ctx, (dir && dir[0]) ? dir : "/");
    if (runtime::FilesWorkspace* ws = workspace()) {
        if (restoreSelection < ws->count) list_.setSelected(restoreSelection);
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
    cfg_ = &ctx.config;
    vfs_ = &ctx.vfs;
    sd_ = ctx.sdStorage;
    if (ctx.sdStorage) ctx.sdStorage->refresh();
    arenaRef_ = &ctx.arena;
    (void)ctx.arena.acquireFiles(core::AppId::kFiles, &wsHandle_);
    lastViewport_ = ctx.compositor.viewport();
    if (isSimpleMode(cfg_)) {
        simpleView_ = kSimpleRoot;
        reloadSimpleRoot(ctx);
        list_.setSelected(0u);
    } else {
        simpleView_ = kSimpleNone;
        reloadDir(ctx, savedDir_[0] ? savedDir_ : "/");
        list_.setSelected(0u);
    }
    savedSelected_ = 0u;
}

void FilesScreen::onSuspend(runtime::ScreenContext& ctx) {
    releaseWorkspace(ctx);
}

void FilesScreen::onResume(runtime::ScreenContext& ctx) {
    cfg_ = &ctx.config;
    vfs_ = &ctx.vfs;
    sd_ = ctx.sdStorage;
    if (ctx.sdStorage) ctx.sdStorage->refresh();
    arenaRef_ = &ctx.arena;
    (void)ctx.arena.acquireFiles(core::AppId::kFiles, &wsHandle_);
    lastViewport_ = ctx.compositor.viewport();
    if (isSimpleMode(cfg_)) {
        if (simpleView_ == kSimpleInternal) {
            reloadSimpleInternal(ctx);
        } else if (simpleView_ == kSimpleDir) {
            reloadDir(ctx, savedDir_[0] ? savedDir_ : "/");
        } else {
            simpleView_ = kSimpleRoot;
            reloadSimpleRoot(ctx);
        }
    } else {
        simpleView_ = kSimpleNone;
        reloadDir(ctx, savedDir_[0] ? savedDir_ : "/");
    }
    if (runtime::FilesWorkspace* ws = workspace()) {
        if (savedSelected_ < ws->count) list_.setSelected(savedSelected_);
    }
}

void FilesScreen::onExit(runtime::ScreenContext& ctx) {
    releaseWorkspace(ctx);
    savedDir_[0] = '\0';
    savedSelected_ = 0u;
    simpleView_ = kSimpleNone;
    simpleRootRows_ = 0u;
    simpleTitle_[0] = '\0';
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
    vfs::FileBrowser browser(ctx.vfs, ctx.sdStorage);
    ws->count = browser.list(ws->currentDir, ws->entries, runtime::FilesWorkspace::kMaxEntries,
                             nullptr, ctx.config.showSystemFilesEnabled);
    if (isSimpleMode(cfg_)) simpleView_ = kSimpleDir;
    syncList(ctx.compositor.viewport());
    list_.setSelected(0u);
    ctx.compositor.invalidate(ctx.compositor.contentRect());
}

void FilesScreen::reloadSimpleRoot(runtime::ScreenContext& ctx) {
    runtime::FilesWorkspace* ws = workspace();
    if (!ws) return;
    const auto lang = services::i18n::langFromConfig(ctx.config.locale);
    using services::i18n::StrId;
    using services::i18n::tr;
    simpleView_ = kSimpleRoot;
    simpleRootRows_ = 0u;
    std::snprintf(ws->currentDir, sizeof(ws->currentDir), "/");
    ws->entries[0] = {};
    std::snprintf(ws->entries[0].name, sizeof(ws->entries[0].name), "%s",
                  tr(lang, StrId::kFilesInternalStorage));
    ws->entries[0].isDir = true;
    simpleRootNumbers_[0] = 0u;
    simpleRootRows_ = 1u;

    if (sd_ && sd_->tableState() == core::SdTableState::kReady) {
        sd_->refreshStorageStats();
        struct RootPart {
            uint8_t number = 0u;
            uint32_t lba = 0u;
            core::PartitionInfo info{};
        };
        RootPart parts[vfs::kMaxSdPartitions]{};
        uint8_t partCount = 0u;
        const uint8_t total = sd_->partitionCount();
        const uint8_t limit = total > vfs::kMaxSdPartitions ? vfs::kMaxSdPartitions : total;
        for (uint8_t i = 0u; i < limit; ++i) {
            core::PartitionInfo info{};
            if (!sd_->partitionAt(i, info)) continue;
            parts[partCount].number = info.number;
            parts[partCount].lba = info.startLba;
            parts[partCount].info = info;
            ++partCount;
        }
        for (uint8_t i = 1u; i < partCount; ++i) {
            RootPart key = parts[i];
            uint8_t j = i;
            while (j > 0u && (key.lba < parts[j - 1u].lba ||
                              (key.lba == parts[j - 1u].lba && key.number < parts[j - 1u].number))) {
                parts[j] = parts[j - 1u];
                --j;
            }
            parts[j] = key;
        }
        for (uint8_t i = 0u; i < partCount && simpleRootRows_ < 5u; ++i) {
            const uint8_t row = simpleRootRows_;
            ws->entries[row] = {};
            char base[32]{};
            std::snprintf(base, sizeof(base), tr(lang, StrId::kFilesSdPartitionFmt),
                          static_cast<unsigned>(parts[i].number));
            if (parts[i].info.state == core::PartitionState::kMounted &&
                parts[i].info.label[0] != '\0') {
                std::snprintf(ws->entries[row].name, sizeof(ws->entries[row].name),
                              "%s - %.11s", base, parts[i].info.label);
            } else {
                std::snprintf(ws->entries[row].name, sizeof(ws->entries[row].name), "%s", base);
            }
            ws->entries[row].isDir = parts[i].info.state == core::PartitionState::kMounted;
            simpleRootNumbers_[row] = parts[i].number;
            simpleRootRows_ = static_cast<uint8_t>(row + 1u);
        }
        if (total > vfs::kMaxSdPartitions || sd_->partitionCount() > vfs::kMaxSdPartitions) {
            (void)ctx.commands.push(core::Command::toast(tr(lang, StrId::kFilesSdIgnoredExtra)));
        }
    } else if (sd_ && sd_->tableState() == core::SdTableState::kUnsupported) {
        (void)ctx.commands.push(core::Command::toast(tr(lang, StrId::kFilesSdTableUnsupported)));
    }
    ws->count = simpleRootRows_;
    syncList(ctx.compositor.viewport());
    ctx.compositor.invalidate(ctx.compositor.contentRect());
}

void FilesScreen::reloadSimpleInternal(runtime::ScreenContext& ctx) {
    runtime::FilesWorkspace* ws = workspace();
    if (!ws) return;
    const auto lang = services::i18n::langFromConfig(ctx.config.locale);
    using services::i18n::StrId;
    using services::i18n::tr;
    simpleView_ = kSimpleInternal;
    std::snprintf(ws->currentDir, sizeof(ws->currentDir), "/");
    ws->count = 2u;
    ws->entries[0] = {};
    ws->entries[1] = {};
    std::snprintf(ws->entries[0].name, sizeof(ws->entries[0].name), "%s",
                  tr(lang, StrId::kFilesBooksDir));
    std::snprintf(ws->entries[1].name, sizeof(ws->entries[1].name), "%s",
                  tr(lang, StrId::kFilesFontsDir));
    ws->entries[0].isDir = true;
    ws->entries[1].isDir = true;
    syncList(ctx.compositor.viewport());
    list_.setSelected(0u);
    ctx.compositor.invalidate(ctx.compositor.contentRect());
}

void FilesScreen::resetToRoot(runtime::ScreenContext& ctx, uint16_t focusRow) {
    if (isSimpleMode(cfg_)) {
        reloadSimpleRoot(ctx);
        list_.setSelected(focusRow);
    } else {
        simpleView_ = kSimpleNone;
        reloadDir(ctx, "/");
        if (runtime::FilesWorkspace* ws = workspace()) {
            for (uint16_t i = 0u; i < ws->count; ++i) {
                if (ws->entries[i].isDir && std::strcmp(ws->entries[i].name, "books") == 0) {
                    list_.setSelected(i);
                    break;
                }
            }
        }
    }
    syncList(ctx.compositor.viewport());
    ctx.compositor.invalidate(ctx.compositor.contentRect());
}

void FilesScreen::syncList(core::Rect viewport) {
    runtime::FilesWorkspace* ws = workspace();
    lastViewport_ = viewport;
    const int16_t top = compositor::SystemBar::heightFor(viewport);
    const int16_t rowH = uikit::ListView::defaultRowHeightFor(viewport);
    const core::Rect area{0, top, viewport.w, static_cast<int16_t>(viewport.h - top)};
    list_.configure(area, ws ? static_cast<uint16_t>(ws->count) : 0u, rowH);
}

bool FilesScreen::buildSelectedPath(char* out, size_t cap) const {
    const runtime::FilesWorkspace* ws = workspace();
    if (!ws || ws->count == 0u || list_.selected() >= ws->count) return false;
    if (simpleView_ == kSimpleRoot || simpleView_ == kSimpleInternal) return false;
    return vfs::joinPath(ws->currentDir, ws->entries[list_.selected()].name, out, cap);
}

bool FilesScreen::guardStorageDuringAction(runtime::ScreenContext& ctx) {
    runtime::FilesWorkspace* ws = workspace();
    if (!ws) return false;
    if (!isUnderSdPath(ws->currentDir)) return true;
    if (ctx.sdStorage) ctx.sdStorage->refresh();
    uint8_t number = 0u;
    (void)vfs::parseSdPartitionPath(ws->currentDir, &number);
    bool mounted = false;
    if (ctx.sdStorage) {
        core::PartitionInfo info{};
        mounted = findSimplePartition(number, info) &&
                  info.state == core::PartitionState::kMounted &&
                  ctx.vfs.isMounted(info.path);
    } else {
        char prefix[32]{};
        mounted = vfs::formatSdPartitionPath(number, prefix, sizeof(prefix)) &&
                  ctx.vfs.isMounted(prefix);
    }
    if (mounted) return true;
    const auto lang = services::i18n::langFromConfig(ctx.config.locale);
    (void)ctx.commands.push(core::Command::toast(
        services::i18n::tr(lang, services::i18n::StrId::kFilesSdRemoved)));
    resetToRoot(ctx, 0u);
    return false;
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
                                     ctx.config.readingFontPath[0] != '\0' &&
                                     std::strcmp(ctx.config.readingFontPath, fullPath) == 0;
    const bool isActiveUiFont = isFont &&
                                ctx.config.uiFontPath[0] != '\0' &&
                                std::strcmp(ctx.config.uiFontPath, fullPath) == 0;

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
        kDlgActions, ent.name, items, itemCount, 0u, titleIcon, icons, hints, true);
    ctx.compositor.setOverlay(sheet);
}

void FilesScreen::onEvent(const core::Event& ev, runtime::ScreenContext& ctx) {
    cfg_ = &ctx.config;
    vfs_ = &ctx.vfs;
    sd_ = ctx.sdStorage;
    const auto lang = services::i18n::langFromConfig(ctx.config.locale);
    using services::i18n::StrId;
    using services::i18n::tr;
    runtime::FilesWorkspace* ws = workspace();
    if (!ws) return;

    if (ev.type == core::EventType::kDialogResult) {
        if (!ev.data.dialog.accepted) return;
        if (!guardStorageDuringAction(ctx)) return;
        char fullPath[vfs::MountTable::kMaxPathLen];
        if (!buildSelectedPath(fullPath, sizeof(fullPath))) return;

        if (ev.data.dialog.requestId == kDlgActions) {
            const int16_t value = ev.data.dialog.value;
            if (vfs::hasExtensionIgnoreCase(fullPath, ".rfnt")) {
                if (value == 0) {
                    std::snprintf(ctx.config.readingFontPath, sizeof(ctx.config.readingFontPath), "%.95s", fullPath);
                    ctx.commands.push(core::Command::simple(core::CommandType::kSaveConfig));
                    ctx.commands.push(core::Command::toast(tr(lang, StrId::kFilesFontActivated)));
                    ctx.compositor.invalidate(ctx.compositor.contentRect());
                } else if (value == 1) {
                    std::snprintf(ctx.config.uiFontPath, sizeof(ctx.config.uiFontPath), "%.95s", fullPath);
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
                        vfs::FileBrowser browser(ctx.vfs, ctx.sdStorage);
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
            vfs::FileBrowser browser(ctx.vfs, ctx.sdStorage);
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
    const auto action = ev.data.action;
    if (action == core::Action::kConfirm || action == core::Action::kBack ||
        action == core::Action::kQuick) {
        if (!guardStorageDuringAction(ctx)) return;
        ws = workspace();
        if (!ws) return;
    }
    switch (action) {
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
            if (simpleView_ == kSimpleRoot) {
                const uint16_t selected = list_.selected();
                if (selected >= simpleRootRows_) return;
                if (simpleRootNumbers_[selected] == 0u) {
                    reloadSimpleInternal(ctx);
                    break;
                }
                if (sd_) sd_->refresh();
                core::PartitionInfo info{};
                if (!findSimplePartition(simpleRootNumbers_[selected], info)) {
                    ctx.commands.push(core::Command::toast(tr(lang, StrId::kFilesSdRemoved)));
                    reloadSimpleRoot(ctx);
                    list_.setSelected(0u);
                    break;
                }
                if (info.state != core::PartitionState::kMounted || !ctx.vfs.isMounted(info.path)) {
                    ctx.commands.push(core::Command::toast(partitionStateText(info.state, lang)));
                    break;
                }
                reloadDir(ctx, info.path);
                break;
            }
            if (simpleView_ == kSimpleInternal) {
                const uint16_t selected = list_.selected();
                reloadDir(ctx, selected == 0u ? vfs::kBooksDir : vfs::kFontsDir);
                break;
            }
            char fullPath[vfs::MountTable::kMaxPathLen];
            if (!buildSelectedPath(fullPath, sizeof(fullPath))) return;
            const auto& ent = ws->entries[list_.selected()];
            if (ent.isDir) {
                if (simpleView_ == kSimpleNone && std::strcmp(ws->currentDir, "/") == 0 &&
                    ctx.sdStorage && std::strncmp(ent.name, "mnt/", 4) == 0) {
                    ctx.sdStorage->refresh();
                    if (!ctx.vfs.isMounted(fullPath)) {
                        ctx.commands.push(core::Command::toast(tr(lang, StrId::kFilesSdRemoved)));
                        reloadDir(ctx, "/");
                        break;
                    }
                }
                reloadDir(ctx, fullPath);
            } else {
                // Dual-key friendly file ActionSheet (Open / Delete / Restore / Use Font, ADR-0022).
                openFileActionSheet(ctx);
            }
            break;
        }
        case core::Action::kQuick: {
            if (simpleView_ == kSimpleNone || simpleView_ == kSimpleDir) {
                if (ws->count > 0u && std::strcmp(ws->currentDir, "/") != 0) {
                    openFileActionSheet(ctx);
                }
            }
            break;
        }
        case core::Action::kBack: {
            if (simpleView_ == kSimpleRoot) {
                ctx.commands.push(core::Command::simple(core::CommandType::kPopScreen));
                break;
            }
            if (simpleView_ == kSimpleInternal) {
                reloadSimpleRoot(ctx);
                list_.setSelected(0u);
                break;
            }
            if (simpleView_ == kSimpleDir) {
                if (vfs::isSdPartitionRoot(ws->currentDir)) {
                    uint8_t num = 0u;
                    (void)vfs::parseSdPartitionPath(ws->currentDir, &num);
                    reloadSimpleRoot(ctx);
                    for (uint16_t i = 0u; i < simpleRootRows_; ++i) {
                        if (simpleRootNumbers_[i] == num) {
                            list_.setSelected(i);
                            break;
                        }
                    }
                    break;
                }
                if (std::strcmp(ws->currentDir, vfs::kBooksDir) == 0 ||
                    std::strcmp(ws->currentDir, vfs::kFontsDir) == 0) {
                    const bool books = std::strcmp(ws->currentDir, vfs::kBooksDir) == 0;
                    reloadSimpleInternal(ctx);
                    list_.setSelected(books ? 0u : 1u);
                    break;
                }
                char parent[vfs::MountTable::kMaxPathLen];
                if (vfs::parentDir(ws->currentDir, parent, sizeof(parent))) {
                    const char* exitedName = vfs::baseName(ws->currentDir);
                    reloadDir(ctx, parent);
                    for (uint16_t i = 0u; i < ws->count; ++i) {
                        if (ws->entries[i].isDir && std::strcmp(ws->entries[i].name, exitedName) == 0) {
                            list_.setSelected(i);
                            break;
                        }
                    }
                }
                break;
            }
            if (std::strcmp(ws->currentDir, "/") == 0) {
                ctx.commands.push(core::Command::simple(core::CommandType::kPopScreen));
            } else {
                char exitedName[64]{};
                if (vfs::isSdPartitionRoot(ws->currentDir)) {
                    std::snprintf(exitedName, sizeof(exitedName), "%s", ws->currentDir + 1u);
                } else {
                    std::snprintf(exitedName, sizeof(exitedName), "%.63s", vfs::baseName(ws->currentDir));
                }
                char parent[vfs::MountTable::kMaxPathLen];
                if (vfs::parentDir(ws->currentDir, parent, sizeof(parent))) {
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
            uikit::drawEmptyState(canvas, font, content, gfx::icons::kFolder24,
                                  tr(lang, StrId::kFilesEmptyDir),
                                  tr(lang, StrId::kFilesHintBackUp));
        }
        return;
    }

    // Buffers must outlive the lambda call: ListView::drawRow dereferences the returned pointers
    // after the fetch callback has returned.
    char sizeBuf[24]{};
    char capBuf[24]{};
    list_.render(canvas, font, damage, [&](uint16_t idx) -> uikit::ListItemView {
        const auto& e = ws->entries[idx];
        if (simpleView_ == kSimpleInternal) {
            return {e.name, nullptr, gfx::icons::kFolder16, false, true};
        }
        if (simpleView_ == kSimpleRoot) {
            if (idx == 0u || simpleRootNumbers_[idx] == 0u) {
                capBuf[0] = '\0';
                if (vfs_) {
                    const core::StorageStats st = vfs_->storageStats("/");
                    if (st.mounted && st.totalBytes >= st.usedBytes) {
                        formatCapacity(st.totalBytes - st.usedBytes, st.totalBytes,
                                       capBuf, sizeof(capBuf));
                    }
                }
                return {e.name, capBuf[0] ? capBuf : nullptr, gfx::icons::kFolder16,
                        false, true};
            }
            core::PartitionInfo info{};
            if (!findSimplePartition(simpleRootNumbers_[idx], info)) {
                return {e.name, nullptr, gfx::icons::kHardDrive16, false, false};
            }
            if (info.state == core::PartitionState::kMounted) {
                formatCapacity(info.freeBytes, info.totalBytes, capBuf, sizeof(capBuf));
                return {e.name, capBuf, gfx::icons::kHardDrive16, false, true};
            }
            return {e.name, partitionStateText(info.state, lang), gfx::icons::kHardDrive16, false, false};
        }
        const bool isFont = !e.isDir && vfs::hasExtensionIgnoreCase(e.name, ".rfnt");
        const bool isDel = !e.isDir && vfs::hasExtensionIgnoreCase(e.name, ".del");
        const uint8_t* icon = e.isDir
                                  ? gfx::icons::kFolder16
                                  : (isFont ? gfx::icons::kType16
                                            : (isDel ? gfx::icons::kTrash16 : gfx::icons::kBookOpen16));
        if (e.isDir) {
            if (std::strcmp(ws->currentDir, "/") == 0 && std::strncmp(e.name, "mnt/", 4) == 0) {
                char mountPath[32]{};
                std::snprintf(mountPath, sizeof(mountPath), "/%s", e.name);
                uint8_t partNum = 0u;
                if (vfs::parseSdPartitionPath(mountPath, &partNum)) {
                    core::PartitionInfo info{};
                    if (findSimplePartition(partNum, info) &&
                        info.state == core::PartitionState::kMounted &&
                        info.label[0] != '\0') {
                        std::snprintf(capBuf, sizeof(capBuf), "%.11s", info.label);
                        return {e.name, capBuf, gfx::icons::kHardDrive16, false, true};
                    }
                    return {e.name, tr(lang, StrId::kFilesDirTag), gfx::icons::kHardDrive16, false, true};
                }
            }
            return {e.name, tr(lang, StrId::kFilesDirTag), icon, false, true};
        }
        char fullPath[vfs::MountTable::kMaxPathLen];
        const bool hasPath = vfs::joinPath(ws->currentDir, e.name, fullPath, sizeof(fullPath));
        const bool isReading = hasPath && cfg_ && cfg_->lastBookPath[0] != '\0' &&
                               std::strcmp(cfg_->lastBookPath, fullPath) == 0;
        const bool isActiveFont = isFont && hasPath && cfg_ &&
                                  ((cfg_->readingFontPath[0] != '\0' &&
                                    std::strcmp(cfg_->readingFontPath, fullPath) == 0) ||
                                   (cfg_->uiFontPath[0] != '\0' &&
                                    std::strcmp(cfg_->uiFontPath, fullPath) == 0));
        if (isReading) {
            return {e.name, tr(lang, StrId::kFilesTagReading), icon, true, false, true};
        }
        if (isActiveFont) {
            return {e.name, tr(lang, StrId::kFilesTagActive), icon, true, false, true};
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
        return {e.name, sizeBuf, icon, false, false, true};
    });
}

}  // namespace apps

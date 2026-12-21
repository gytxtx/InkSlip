#pragma once

#include <cstdint>
#include <cstring>
#include "font_format.h"
#include "mount_table.h"
#include "status.h"
#include "types.h"

namespace services {

// Streaming validator and atomic installer for External Font (.rfnt) resource packages (ADR-0018).
// Uses <= 256 B stack buffers, zero heap, and preserves fallback fonts on any write/CRC failure.
class ResourcePackageValidator {
public:
    static constexpr uint32_t kDefaultFreeReserveBytes = 4096u;

    static core::Status checkUploadSpace(const vfs::MountTable& vfs, const char* mountPrefix,
                                         uint32_t payloadBytes,
                                         uint32_t reserveBytes = kDefaultFreeReserveBytes) {
        if (!mountPrefix || payloadBytes == 0u) {
            return core::Status::Fail(core::ErrorCode::kInvalidArgument);
        }
        const core::StorageStats st = vfs.storageStats(mountPrefix);
        if (!st.mounted) return core::Status::Fail(core::ErrorCode::kNotFound);
        if (st.readOnly) return core::Status::Fail(core::ErrorCode::kUnsupported);
        if (st.totalBytes < st.usedBytes) return core::Status::Fail(core::ErrorCode::kIoError);
        const uint64_t freeBytes = st.totalBytes - st.usedBytes;
        const uint64_t need = static_cast<uint64_t>(payloadBytes) + static_cast<uint64_t>(reserveBytes);
        if (freeBytes < need) {
            return core::Status::Fail(core::ErrorCode::kNoSpace);
        }
        return core::Status::Ok();
    }

    static core::Status validateRfntFile(const vfs::MountTable& vfs, const char* vfsPath,
                                         uint32_t expectedSize = 0u, uint32_t expectedCrc = 0u) {
        if (!vfsPath || !vfsPath[0]) return core::Status::Fail(core::ErrorCode::kInvalidArgument);
        const core::VfsStat st = vfs.stat(vfsPath);
        if (!st.exists || st.isDir) return core::Status::Fail(core::ErrorCode::kNotFound);
        if (expectedSize != 0u && st.size != expectedSize) {
            return core::Status::Fail(core::ErrorCode::kCorrupted);
        }
        if (st.size < sizeof(gfx::RfntHeader)) {
            return core::Status::Fail(core::ErrorCode::kCorrupted);
        }

        gfx::RfntHeader hdr{};
        if (vfs.readAt(vfsPath, 0u, reinterpret_cast<uint8_t*>(&hdr), sizeof(hdr)) != sizeof(hdr)) {
            return core::Status::Fail(core::ErrorCode::kIoError);
        }
        if (std::memcmp(hdr.magic, "RFNT", 4) != 0 || hdr.version != 1u) {
            return core::Status::Fail(core::ErrorCode::kCorrupted);
        }
        if (hdr.pixelSize < 8u || hdr.pixelSize > 32u || hdr.lineHeight < hdr.pixelSize ||
            hdr.glyphCount == 0u) {
            return core::Status::Fail(core::ErrorCode::kCorrupted);
        }
        const uint32_t maxEntries =
            (st.size - static_cast<uint32_t>(sizeof(gfx::RfntHeader))) /
            static_cast<uint32_t>(sizeof(gfx::RfntGlyphEntry));
        if (hdr.glyphCount > maxEntries) {
            return core::Status::Fail(core::ErrorCode::kCorrupted);
        }

        // Verify first and last glyph entries have valid monotonic codepoints and in-bounds bitmaps.
        auto checkEntry = [&](uint32_t idx, gfx::RfntGlyphEntry& out) -> core::Status {
            const uint32_t off = static_cast<uint32_t>(sizeof(gfx::RfntHeader)) +
                                 idx * static_cast<uint32_t>(sizeof(gfx::RfntGlyphEntry));
            if (vfs.readAt(vfsPath, off, reinterpret_cast<uint8_t*>(&out), sizeof(out)) != sizeof(out)) {
                return core::Status::Fail(core::ErrorCode::kIoError);
            }
            const size_t bmpBytes = ((static_cast<size_t>(out.width) + 7u) / 8u) * out.height;
            if (bmpBytes > st.size || out.bitmapOffset > st.size - bmpBytes) {
                return core::Status::Fail(core::ErrorCode::kCorrupted);
            }
            return core::Status::Ok();
        };

        gfx::RfntGlyphEntry first{};
        gfx::RfntGlyphEntry last{};
        core::Status eSt = checkEntry(0u, first);
        if (!eSt.ok()) return eSt;
        eSt = checkEntry(hdr.glyphCount - 1u, last);
        if (!eSt.ok()) return eSt;
        if (hdr.glyphCount > 1u && first.codepoint >= last.codepoint) {
            return core::Status::Fail(core::ErrorCode::kCorrupted);
        }

        // Optional streaming FNV-1a integrity verification (256 B stack buffer, ESP8266-safe).
        if (expectedCrc != 0u) {
            uint8_t buf[256];
            uint32_t hash = 2166136261u;
            uint32_t off = 0u;
            while (off < st.size) {
                const size_t want = (st.size - off) < sizeof(buf) ? (st.size - off) : sizeof(buf);
                const size_t got = vfs.readAt(vfsPath, off, buf, want);
                if (got == 0u) return core::Status::Fail(core::ErrorCode::kIoError);
                for (size_t i = 0; i < got; ++i) {
                    hash ^= buf[i];
                    hash *= 16777619u;
                }
                off += static_cast<uint32_t>(got);
            }
            if (hash != expectedCrc) {
                return core::Status::Fail(core::ErrorCode::kCorrupted);
            }
        }
        return core::Status::Ok();
    }

    // Validate staging file BEFORE activating at targetPath; discards corrupt staging and
    // preserves any existing working target font (or Emergency Font fallback).
    static core::Status installValidatedFont(vfs::MountTable& vfs, const char* stagingPath,
                                             const char* targetPath,
                                             uint32_t expectedSize = 0u, uint32_t expectedCrc = 0u) {
        if (!stagingPath || !targetPath) {
            return core::Status::Fail(core::ErrorCode::kInvalidArgument);
        }
        const core::Status st = validateRfntFile(vfs, stagingPath, expectedSize, expectedCrc);
        if (!st.ok()) {
            (void)vfs.remove(stagingPath);
            return st;
        }
        if (!vfs.rename(stagingPath, targetPath)) {
            (void)vfs.remove(stagingPath);
            return core::Status::Fail(core::ErrorCode::kIoError);
        }
        return core::Status::Ok();
    }
};

}  // namespace services

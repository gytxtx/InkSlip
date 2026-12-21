#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include "book_state.h"
#include "fhs_paths.h"
#include "interfaces.h"
#include "mount_table.h"
#include "text_encoding.h"

namespace reader {

// Format-agnostic document abstraction (ADR-0011).
// Phase 1 provides TxtDocument; ESP32 Capability Profile can extend with EpubDocument / MdDocument.
class IDocument {
public:
    virtual ~IDocument() = default;
    virtual bool isOpen() const = 0;
    virtual void close() = 0;
    virtual uint32_t size() const = 0;
    virtual TextEncoding encoding() const = 0;
    virtual uint8_t bomBytes() const = 0;
    virtual EncodingDetection detection() const = 0;
    virtual void setEncodingPreference(EncodingPreference pref) = 0;
    virtual const core::IReadStream* stream() const = 0;
    virtual const char* vfsPath() const = 0;
    virtual const char* title() const = 0;
};

// Streaming TXT document backed by VFS (UTF-8 / UTF-16 LE/BE, zero heap).
class TxtDocument final : public IDocument {
public:
    bool open(const vfs::MountTable& vfs, const char* path,
              EncodingPreference pref = EncodingPreference::kAuto) {
        close();
        if (!vfs::normalizePath(path, vfsPath_, sizeof(vfsPath_))) return false;
        if (!stream_.open(vfs, vfsPath_)) {
            vfsPath_[0] = '\0';
            return false;
        }
        detection_ = detectTextEncoding(stream_);
        encoding_ = resolveEncoding(pref, detection_.encoding);
        if (detection_.readError || !computeBookIdentity(stream_, vfsPath_, identity_)) {
            close();
            return false;
        }

        // Derive clean display title from basename without trailing extension.
        const char* base = vfs::baseName(vfsPath_);
        std::snprintf(title_, sizeof(title_), "%.63s", base);
        char* dot = std::strrchr(title_, '.');
        if (dot && dot != title_) *dot = '\0';
        return true;
    }

    void close() override {
        stream_.close();
        vfsPath_[0] = '\0';
        title_[0] = '\0';
        detection_ = {};
        identity_ = {};
        encoding_ = TextEncoding::kUtf8;
    }

    const BookIdentity& identity() const { return identity_; }

    bool isOpen() const override { return stream_.isOpen(); }
    uint32_t size() const override { return stream_.size(); }
    TextEncoding encoding() const override { return encoding_; }
    uint8_t bomBytes() const override { return detection_.bomBytes; }
    EncodingDetection detection() const override { return detection_; }

    void setEncodingPreference(EncodingPreference pref) override {
        encoding_ = resolveEncoding(pref, detection_.encoding);
    }

    const core::IReadStream* stream() const override {
        return stream_.isOpen() ? &stream_ : nullptr;
    }

    const char* vfsPath() const override { return vfsPath_; }
    const char* title() const override { return title_; }

private:
    vfs::VfsReadStream stream_{};
    char vfsPath_[vfs::MountTable::kMaxPathLen]{};
    char title_[64]{};
    EncodingDetection detection_{};
    BookIdentity identity_{};
    TextEncoding encoding_ = TextEncoding::kUtf8;
};

}  // namespace reader

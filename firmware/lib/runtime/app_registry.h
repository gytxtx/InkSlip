#pragma once

#include <cstddef>
#include <cstdint>
#include "screen.h"
#include "types.h"

namespace runtime {

// Static descriptor for each top-level AppModule (ADR-0010, ADR-0014, GLOSSARY: AppModule).
// All defaults are zero/null so static AppRegistry remains in .bss (ADR-0011).
struct AppModuleDescriptor {
    core::AppId id = core::AppId::kLauncher;
    const char* title = nullptr;
    const uint8_t* icon24Pgm = nullptr;
    core::BoardCaps requiredCaps = core::kCapNone;
    bool showInLauncher = false;
    IScreen* screen = nullptr;
    void (*onActivate)(void* userData) = nullptr;
    void (*onDeactivate)(void* userData) = nullptr;
    void (*onBackgroundTick)(void* userData, uint32_t nowMs) = nullptr;
    void* moduleUserData = nullptr;
};

// Static AppRegistry decouples LauncherScreen and AppRuntime from concrete app implementations.
class AppRegistry {
public:
    static constexpr size_t kMaxModules = 10;

    bool registerModule(const AppModuleDescriptor& desc) {
        if (!desc.screen || count_ >= kMaxModules) return false;
        for (size_t i = 0; i < count_; ++i) {
            if (modules_[i].id == desc.id) {
                modules_[i] = desc;
                return true;
            }
        }
        modules_[count_++] = desc;
        return true;
    }

    const AppModuleDescriptor* find(core::AppId id) const {
        for (size_t i = 0; i < count_; ++i) {
            if (modules_[i].id == id) return &modules_[i];
        }
        return nullptr;
    }

    size_t listLauncherModules(core::BoardCaps caps, const AppModuleDescriptor** out, size_t maxOut) const {
        if (!out || maxOut == 0u) return 0u;
        size_t n = 0;
        for (size_t i = 0; i < count_ && n < maxOut; ++i) {
            if (!modules_[i].showInLauncher) continue;
            if ((caps & modules_[i].requiredCaps) != modules_[i].requiredCaps) continue;
            out[n++] = &modules_[i];
        }
        return n;
    }

    size_t count() const { return count_; }
    const AppModuleDescriptor& at(size_t index) const { return modules_[index]; }

private:
    AppModuleDescriptor modules_[kMaxModules]{};
    size_t count_ = 0;
};

}  // namespace runtime

#pragma once

#include <cstdint>

namespace runtime {
class AppRuntime;
}

namespace net {

// Non-blocking short-lived Wi-Fi STA outdoor weather synchronization controller (ADR-0029).
// Runs outside WorkArena and TransferMode: powers Wi-Fi STA on only for the sync window and
// powers it off immediately after completion, or reuses an already-connected TransferMode STA.
void requestWeatherSync(runtime::AppRuntime& rt, bool manual, uint32_t nowMs);
void tickWeatherSync(runtime::AppRuntime& rt, uint32_t nowMs);
void abortWeatherSync(runtime::AppRuntime& rt);
bool weatherSyncActive();

}  // namespace net

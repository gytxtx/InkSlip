#pragma once

#include <cstdint>

namespace runtime {
class AppRuntime;
}

namespace net {

// TransferMode network entry points. Called only from loop() top level (never from
// Screen callbacks) so Wi-Fi/HTTP setup has the full stack headroom.
//
// The HTTP server, Wi-Fi state and AuthService are heap-allocated for the duration of
// one TransferMode session and released by stopTransfer(); the permanent footprint is a
// single pointer. Returns false when Wi-Fi is unsupported or allocation fails.
bool startTransfer(runtime::AppRuntime& rt, uint32_t nowMs);

// Services Wi-Fi state, workspace publication and pending HTTP clients (no-op when idle).
void tickTransfer(uint32_t nowMs);

// Stops HTTP, powers the radio down, wipes secrets. Idempotent.
void stopTransfer();

bool transferActive();

}  // namespace net

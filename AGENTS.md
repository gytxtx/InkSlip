# InkSlip v2 Agent Guidelines

Use [GLOSSARY.md](GLOSSARY.md) for domain terms, [the architecture blueprint](docs/architecture-v2.md) for subsystem boundaries, and [the ADRs](docs/adr/) for design decisions. Check the current code, tests, and build targets to determine what is implemented.

## Working in this repository

- Use a modern shell such as PowerShell 7+ (`pwsh`), Bash, or zsh. Never invoke Windows PowerShell 5.x (`powershell.exe`).
- Inspect Git status, the relevant diff, implementation, tests, and ADRs before editing. Preserve unfinished work, including staged and untracked changes. Do not discard work or rewrite history without explicit authorization.
- Keep changes focused and independently verifiable. Reuse existing mechanisms. Avoid unrelated formatting, dependency changes, and speculative infrastructure.
- Justify each new abstraction with a concrete requirement, measurable resource benefit, or demonstrated reduction in complexity. Prefer explicit ownership and composition. A small state machine is often enough for incremental work.
- Record hard-to-reverse, non-obvious trade-offs in `docs/adr/` before implementation. Update the blueprint when boundaries or invariants change. Keep milestone progress out of this file.
- Use canonical terms consistently across code, comments, schemas, and docs. Preserve distinctions such as Screen / Overlay / Book Page, RecordStore / PageIndex, Emergency Font / External Font, and Pairing PIN / AuthToken. Use BookState, TransferMode, StandbyScreen, and MemoSlip as defined in the glossary.

## Architecture and portability

- Keep ESP8266 a first-class target. Gate larger displays and optional features by Capability Profile. Avoid costs on the baseline target for features it cannot use.
- Keep dependencies acyclic. Keep `main.cpp` focused on wiring, initialization, and runtime entry. Pass dependencies explicitly. Keep hardware and network implementations in `firmware/src/`.
- Keep all of `firmware/lib/` pure C++17 with zero dynamic heap allocation, including indirect allocations. Exclude Arduino, ESP, Wi-Fi, web server, and board-specific headers and pin macros. Use the same AppRuntime on embedded targets and in native tests and simulation.
- Keep applications behind narrow interfaces. Route platform-specific storage, clock, panel, and sensor access through adapters. Keep machine-readable errors independent of UI strings.

## Memory and resource budgets

- Track Flash, static RAM, stack, and runtime heap separately by target. Use target build artifacts, linker maps, and device measurements. Host object sizes can differ from embedded sizes.
- On ESP8266, place read-only tables and assets in `PROGMEM`. Hide platform attributes and read primitives behind a portable boundary. Keep large static buffers (>128 B) zero-initialized in `.bss`. Separate nonzero metadata from bulk storage and verify placement in the linked image.
- On the ESP8266 4 KB stack, limit each local buffer to 256 B. Check cumulative stack use across nested calls, library calls, and interrupt overhead. Avoid input-dependent stack allocation and unbounded recursion. Stream ConfigStore input line by line.
- Define capacity and overflow behavior for every bounded queue, stack, and buffer. Use compile-time size and alignment checks where practical. Never silently lose a critical command or user state.
- Count shared WorkArena storage once, sized for the largest simultaneously live working set including alignment. Track permanent state separately.
- For significant changes, compare like-for-like builds and report resource deltas. Measure free heap, largest free block, and stack headroom on hardware where available, especially during reading, transfer, and OTA. Label estimates and unknowns explicitly.

## Runtime and ownership

- Define who owns each Screen, Overlay, buffer, and callback. Make the lifetime of borrowed objects clear. Keep durable BookState, screen-local state, and disposable caches separate.
- Define entry, suspension, resume, and exit behavior for push, pop, replacement, Home, and mode changes. Handle stack limits and failed transitions without leaving dangling layer bindings or an unusable UI.
- WorkArena has at most one active owner across Reader, Files, and TransferMode. Before reuse, stop work that borrows storage, retire outstanding references, and end object lifetimes correctly. Respect C++17 alignment and construction rules. Rebuild discarded caches on resume.
- Keep the underlying Screen's working set alive when opening an ordinary Overlay. Route input to the active modal Overlay first. Reject stale dialog results, queued events, and callbacks after their recipient is replaced.
- Persist required progress before releasing reading state for TransferMode or deep sleep. On failure, preserve recoverable state and surface the error. Define how to retry or abort the transition.
- Keep the event loop responsive. Bound work per iteration for scans, indexing, transfers, and other long operations. Support cancellation and progress where useful. Release resources on cancellation and service watchdog requirements through platform adapters.

## Display, input, and UI

- Use one framebuffer. Draw Screen, SystemBar, Overlay, and Toast in that order through Compositor. Route physical updates through RefreshScheduler and `core::IPanel`. Keep rendering free of navigation and persistence side effects.
- Draw relative to the viewport Rect. Never hardcode `296x128` in `lib/`. Screens and UI components consume semantic Action events from `input/`.
- Invalidate old and new bounds when content moves or disappears. Repaint intersecting layers under the clip. For identical state and time, incremental rendering must produce the same framebuffer as a full redraw. Avoid redundant physical refreshes.
- Distinguish drawing, refresh submission, and panel completion. Respect framebuffer ownership until transfer completes. Preserve or restore pending damage if submission fails.
- Implement MIT-licensed panel drivers in `firmware/src/panels/` without GxEPD2 or Adafruit_GFX. Keep rotation, physical alignment, border waveforms, and dual-RAM synchronization inside the driver.
- Source every UI icon from Lucide SVG. Use official SVG sources in `firmware/lib/gfx/` and `lucide-preact` in `web/`. Keep `web/src/components/Icons.tsx` a thin wrapper or re-export. Never hand-draw SVG paths, approximate icons with CSS, or generate custom icon images.
- Use ASCII separators in UI text. Use two spaces for clock/weather pairs, ` / ` for paired settings, and ` - ` for title-status headers. Avoid middle dots and bullets such as U+00B7, U+2022, and U+30FB. Preserve original book text.

## Hardware and recovery

- Route all HSPI (EPD/SD), Soft-I2C (RTC/SHT30), and ADC accesses through RAII `BusGuard` over `drivers::BusManager`. Return shared GPIO0, GPIO5, GPIO12, and GPIO13/14 to `kIdle` on release, including error exits. Preserve verified board timing and shared-pin arbitration.
- Bound hardware waits and retries, including panel BUSY. Propagate failures explicitly without heap allocation or exceptions in the core. Leave a usable recovery path after peripheral, storage, or resource failures.
- Before deep sleep, finish required writes, release handles, stop network activity, resolve pending panel operations with a timeout, and leave buses and peripherals in their required sleep states. Restore from durable state on wake. Do not depend on ordinary RAM surviving deep sleep.
- Store and exchange RTC, software clock, SNTP, and `/api/system/time` timestamps in UTC. Apply `utcOffsetMinutes` only when formatting display text.

## Storage, reading, and fonts

- Mount internal LittleFS at `/` and MicroSD partitions at `/mnt/mmcblk0pN`. Keep MicroSD strictly read-only during reading. Never touch stock EEPROM sectors.
- Keep configuration at `/etc/config.cfg`, system fonts in `/usr/fonts/`, durable records in `/var/state/`, and rebuildable caches in `/var/cache/`.
- Limit FileBrowser and generic `/api/fs` operations to `/books/`, `/fonts/`, and mounted `/mnt/mmcblk0pN/` partitions. Normalize and validate all paths, including both ends of moves. Keep `/etc`, `/usr`, and `/var` private. Handle SD removal during open operations.
- Preserve the last valid durable record on failed updates. Avoid rewriting unchanged data. Discard corrupt or stale PageIndex data independently of BookState.
- Verify book identity before reusing progress or indexes. Account for moves, replacements, and path-hash collisions. Resume at valid encoding boundaries. Invalidate indexes when content, layout inputs, pagination rules, or index format change.
- Embed only the approximately 14 KB Emergency Font for printable ASCII and UI strings. Load full CJK External Font files from `/usr/fonts/`, `/fonts/`, or `/mnt/sd/fonts/`.
- Keep menus, pairing, error messages, and recovery usable without SD or external fonts. Support offline recovery from a separately supplied resource image or upload. Validate resources before activation and preserve a working fallback on failure.

## Schema and Web Console

- Define config fields and API contracts in `schema/`. Regenerate C++ and TypeScript bindings through `tools/gen_schema.py`. Avoid hand-mirrored definitions in firmware, web, and mocks.
- Keep the SPA self-contained with `vite-plugin-singlefile`, under 60 KB gzipped, and usable offline in AP mode. Exclude external HTTP(S) scripts, stylesheets, CDN URLs, and full CJK font bundles.
- Generate `firmware/src/net/web_ui_html.h` with `npm run build:fw` from `web/`. Never edit the generated header by hand.
- Serialize all device requests through `enqueue()` in `web/src/api.ts`. Require `X-Reader: 1` on non-GET endpoints and `X-Reader-Token` on authenticated endpoints.

## Verification

Run each applicable suite once its milestone activates it, before declaring completion or committing. Include checks for affected generated consumers. Never weaken assertions, refresh golden files blindly, or relax resource limits to make checks pass.

| Change | Working directory | Command |
| --- | --- | --- |
| Schema | Repository root | `python tools/gen_schema.py --check` |
| Firmware | `firmware/` | `python -m platformio test -e native_test` |
| Firmware | `firmware/` | `python -m platformio run -e native_sim` |
| Simulator regression on Windows | `firmware/` | `python ../tools/check_sim.py .pio/build/native_sim/program.exe` |
| Simulator regression on Linux/macOS | `firmware/` | `python ../tools/check_sim.py .pio/build/native_sim/program` |
| Firmware or generated web header | `firmware/` | `python -m platformio run -e esp8266` |
| Cross-platform or HAL | `firmware/` | `python -m platformio run -e esp32 -e esp32c3 -e esp32s3` |
| Web | `web/` | `npm run typecheck`, `npm test`, then `npm run build:fw` |
| Web bundle | Repository root | `node tools/check_web.mjs` |

- For lifecycle changes, test Reader round trips through Files, Settings, TransferMode, and Overlay where implemented. Exercise repeated transitions, stale events, capacity limits, and failed saves.
- For rendering changes, compare partial and full redraws byte for byte in native tests. Cover both 296x128 and 400x300 simulator profiles, including modal dismissal and Toast expiry.
- For recovery changes, inject relevant failures such as removed SD, full storage, corrupt records, failed bus acquisition, and panel timeout. Check cleanup and the next successful operation.
- Report applicable checks as `PASS`, `FAIL`, `BLOCKED`, `NOT RUN`, or `PENDING HARDWARE VALIDATION`. Give reasons for gaps. Separate build, test, simulation, and device results. If hardware is unavailable, record the remaining steps and expected observations, then continue independent work.

## Commits

- Use Conventional Commits in the form `<type>(<scope>): <中文摘要>`. Keep the type and scope in lowercase English and use an ASCII colon followed by one space.
- Write the summary and any body in Simplified Chinese. Start the summary with an action verb. Preserve the original spelling and case of technical names and code identifiers. Limit the entire subject line to 72 characters and omit trailing punctuation.
- Example: `fix(firmware/compositor): 修复关闭弹窗后底层页面未重绘的问题`
- Types include `feat`, `fix`, `refactor`, `perf`, `test`, `docs`, `chore`, and `ci`. Use `firmware`, `web`, `schema`, `tools`, `docs`, or a narrow scope such as `firmware/compositor` or `firmware/vfs`.
- Keep commits atomic by concern. Include tracked generated artifacts with their source changes. Explain non-obvious rationale, hardware caveats, or trade-offs in a concise body.

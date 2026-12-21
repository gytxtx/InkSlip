# InkSlip v2 Agent Guidelines

> Canonical domain language lives in [GLOSSARY.md](GLOSSARY.md). Architectural blueprint and decisions live in [docs/architecture-v2.md](docs/architecture-v2.md) and [docs/adr/](docs/adr/).

## Shell

- Run shell commands with any modern shell (e.g., PowerShell 7+ `pwsh`, Bash, zsh); never invoke Windows PowerShell 5.x (`powershell.exe`).

## Icons

- Source every UI icon exclusively from **Lucide SVG** (`lucide-preact` in `web/`, official Lucide SVG sources in `firmware/lib/gfx/`).
- Keep `web/src/components/Icons.tsx` as a thin wrapper/re-export over `lucide-preact`.
- Never hand-draw `<svg>` icon paths, draw icon shapes with CSS gradients/borders, or generate custom icon images.

## Text Separators

- Choose ASCII separators by context (e.g., double spaces `  ` for clock/weather pairs, ` / ` for paired setting summaries, ` - ` for title-status headers); never use middle-dot characters (`U+00B7`, `U+2022`, `U+30FB`, etc.).

## Domain Language & ADRs

- Follow the canonical terms in [GLOSSARY.md](GLOSSARY.md) across code, comments, schemas, and docs (e.g., `Screen` / `Overlay` / `Book Page`, `RecordStore` vs `PageIndex`, `BookState`, `TransferMode`, `Pairing PIN`, `AuthToken`, `Emergency Font`, `External Font`, `StandbyScreen`, `MemoSlip`).
- Record any hard-to-reverse, non-obvious architectural trade-off in `docs/adr/` before implementing it.

## Firmware (`firmware/`)

- **Platform-free zero-heap core**: Keep `firmware/lib/` (`core`, `vfs`, `gfx`, `compositor`, `uikit`, `input`, `reader`, `services`, `runtime`, `apps`) pure C++17 with zero Arduino/ESP headers and zero dynamic heap allocation so `native_test` and `native_sim` run the exact same `AppRuntime` as embedded targets.
- **No GxEPD2 / Pure MIT panels**: Implement e-paper controller drivers in `firmware/src/panels/` behind `core::IPanel`; encapsulate panel rotation, border waveforms, and dual-RAM sync inside the panel driver.
- **Shared-pin bus safety**: Route all HSPI (EPD/SD), Soft-I2C (RTC/SHT30), and ADC accesses through RAII `BusGuard` over `drivers::BusManager` so shared `GPIO0`, `GPIO5`, `GPIO12`, and `GPIO13/14` always return to `kIdle` even on early returns.
- **Linux FHS VFS & storage isolation**: Mount internal LittleFS at `/` and MicroSD at `/mnt/sd` (strictly read-only during reading). Keep config in `/etc/config.cfg`, preinstalled system font in `/usr/fonts/`, durable state in `/var/state/`, rebuildable caches in `/var/cache/`, and user content in `/books/`, `/fonts/`, `/mnt/sd/`. Never expose `/etc`, `/usr`, or `/var` to `FileBrowser` or generic `/api/fs` writes. Never touch stock EEPROM sectors.
- **Emergency Font vs External Font**: Embed only the ~14 KB `Emergency Font` (printable ASCII + UI strings) in firmware; load full CJK `External Font` files from `/usr/fonts/`, `/fonts/`, or `/mnt/sd/fonts/`.
- **UTC-only timestamps**: Store and exchange all RTC, software clock, SNTP, and `/api/system/time` timestamps in UTC; apply `utcOffsetMinutes` only when formatting display text.
- **ESP8266 Flash, RAM & 4 KB stack invariants**:
  - Place read-only tables and assets in `PROGMEM`.
  - Never allocate > 256 B local buffers on the 4 KB stack (`ConfigStore` must stream line-by-line).
  - Keep all large (> 128 B) static buffers zero-initialized in `.bss` (no non-zero default members or unnecessary vptrs dragging buffers into `.data` Flash).
  - Share mutually exclusive mode caches (reader/files/transfer) via `WorkArena` lifecycle hooks.
- **Viewport-agnostic UI & semantic input**: Never hardcode `296x128` in `lib/`; draw all `uikit` components and `Screen`/`Overlay` layers relative to viewport `Rect` via `Compositor`, and consume only semantic `Action` events from `input/`.

## Schema & Web Console (`schema/`, `web/`)

- **Single-source Schema**: Define config fields and API contract in `schema/`; regenerate C++ and TypeScript bindings via `tools/gen_schema.py` rather than hand-mirroring fields across firmware, web, and mocks.
- **Offline-first single-file SPA**: Keep `web/` self-contained (`vite-plugin-singlefile`), under 60 KB gzipped, and free of external HTTP(S) scripts, stylesheets, or CDN URLs so AP mode works offline.
- **Generated header**: Regenerate `firmware/src/net/web_ui_html.h` via `npm run build:fw` in `web/` rather than editing it by hand.
- **Single-connection HTTP server**: Route all device requests in `web/src/api.ts` through the serialized `enqueue()` queue so ESP8266 does not stall on concurrent connections. Require `X-Reader: 1` on non-GET endpoints and `X-Reader-Token` on authenticated endpoints.

## Verification

Run the matching check suite before declaring a change complete or creating a commit (once each milestone activates its suite):

- **Schema changes**: `python tools/gen_schema.py --check`
- **Firmware changes** (from `firmware/`):
  - `python -m platformio test -e native_test`
  - `python -m platformio run -e native_sim` then `python ../tools/check_sim.py .pio/build/native_sim/program.exe` (`program` on Linux/macOS)
  - `python -m platformio run -e esp8266` (and `-e esp32 -e esp32c3 -e esp32s3` for cross-platform/HAL changes)
- **Web changes**:
  - From `web/`: `npm run typecheck`, `npm test`, and `npm run build:fw`
  - From repo root: `node tools/check_web.mjs`
  - From `firmware/`: `python -m platformio run -e esp8266` whenever `web_ui_html.h` changes

## Commits

- Use **Conventional Commits** in English: `<type>(<scope>): <imperative summary>` (lowercase, no trailing period, <= 72 chars).
  - **Types**: `feat`, `fix`, `refactor`, `perf`, `test`, `docs`, `chore`, `ci`.
  - **Scopes**: `firmware`, `web`, `schema`, `tools`, `docs` (or narrow sub-scopes like `firmware/compositor`, `firmware/vfs`).
- Keep commits atomic by concern and commit generated tracked artifacts alongside their source edits so every commit stays green in CI.
- Add a concise body explaining **why** when the rationale, hardware caveat, or trade-off is non-obvious.

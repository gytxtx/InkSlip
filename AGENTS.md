# InkSlip Agent Guidelines

## Shell

- Run shell commands with any modern shell (e.g., PowerShell 7+ `pwsh`, Bash, zsh); never invoke Windows PowerShell 5.x (`powershell.exe`).

## Icons

- Source every UI icon exclusively from **Lucide SVG** (`lucide-preact` in `web/`, official Lucide SVG sources in `firmware/lib/ui/icons.h`).
- Keep `web/src/components/Icons.tsx` as a thin wrapper/re-export over `lucide-preact`.
- Never hand-draw `<svg>` icon paths, draw icon shapes with CSS gradients/borders, or generate custom icon images.

## Text Separators

- Choose ASCII separators by context (e.g., double spaces `  ` for clock/weather pairs, ` / ` for paired setting summaries, ` - ` for title-status headers); never use middle-dot characters (`U+00B7`, `U+2022`, `U+30FB`, etc.).

## Firmware (`firmware/`)

- **Platform-free core**: Keep `firmware/lib/` pure C++17 with zero Arduino/ESP8266 headers so `native_test` and `native_sim` build cleanly; isolate hardware, Wi-Fi, and filesystem drivers in `firmware/src/drivers/` behind `firmware/lib/hal_if/`.
- **Shared-pin bus safety**: Route all HSPI (EPD/SD), Soft-I2C (RTC/SHT30), and ADC accesses through `drivers::BusManager` (`firmware/src/drivers/bus_manager.h`) and release back to `kIdle` promptly so shared `GPIO0`, `GPIO5`, `GPIO12`, and `GPIO13/14` stay safe across V2.3x and V2.41+ boards.
- **Storage & config isolation**: Keep MicroSD strictly read-only during reading (store indexes/bookmarks in LittleFS `/idx/`). Keep settings in LittleFS `/config/reader.cfg` and never touch stock EEPROM sectors. Define persisted fields in the `ConfigField` table and bump `ReaderConfig::kCurrentVersion` for incompatible format changes.
- **UTC-only timestamps**: Store and exchange all RTC, software clock, SNTP, and `/api/time` timestamps in UTC; apply `utcOffsetMinutes` only when formatting display text.
- **ESP8266 RAM budget (~80 KB, ~76.5% static RAM used)**: Place read-only tables and assets in `PROGMEM` and avoid adding extra full-frame buffers or heap churn.
- **Embedded Fusion Pixel font**: The UI and reader share one embedded 12 px font from `tools/fonts/fusion-pixel/`. Its generated data (`firmware/lib/gfx/builtin_ui_cjk_font_data.inc`, `firmware/lib/gfx/builtin_full_cjk_font_data.inc`) is gitignored and produced at build time by `tools/gen_builtin_fonts.py` via `firmware/scripts/gen_fonts_pre.py` (requires Pillow). Set `INKSLIP_FULL_FONT=0` for UI-only builds. Other reading fonts are external `.rfnt` files made with `tools/gen_rfnt.py`; extra characters for its `--charset full` go in `tools/full_font_extra.txt`.

## Web Console (`web/`)

- **Offline-first single-file SPA**: Keep the bundle self-contained (`vite-plugin-singlefile`), well under 80 KB gzipped, and free of external HTTP(S) scripts, stylesheets, or CDN URLs so AP mode works completely offline.
- **Generated header**: Regenerate `firmware/src/drivers/web_ui_html.h` via `npm run build:fw` in `web/` rather than editing it by hand.
- **Single-connection HTTP server**: Route all device requests in `web/src/api.ts` through the serialized `enqueue()` queue so ESP8266WebServer does not stall on concurrent connections.
- **API contract sync**: Keep `firmware/src/drivers/web_service.cpp`, `web/src/api.ts`, the dev mock in `web/vite.config.ts`, and `requiredTokens` in `tools/check_web.mjs` aligned whenever changing `/api/*` endpoints. Require `X-Reader: 1` on non-GET endpoints and `X-Reader-Token` on authenticated endpoints.

## Verification

Run the full matching check suite before declaring a change complete or creating a commit:

- **`firmware/` changes** (from `firmware/`):
  - `pio test -e native_test`
  - `pio run -e native_sim` then `python ../tools/check_sim.py .pio/build/native_sim/program.exe` (`program` on Linux/macOS)
  - `pio run -e esp8266`
- **`web/` changes**:
  - From `web/`: `npm run typecheck` and `npm run build:fw`
  - From repo root: `node tools/check_web.mjs`
  - From `firmware/`: `pio run -e esp8266` whenever `firmware/src/drivers/web_ui_html.h` changes

## Commits

- Use **Conventional Commits** in English: `<type>(<scope>): <imperative summary>` (lowercase, no trailing period, <= 72 chars).
  - **Types**: `feat`, `fix`, `refactor`, `perf`, `test`, `docs`, `chore`, `ci`.
  - **Scopes**: `firmware`, `web`, `tools` (or omit for repo-wide changes; narrow sub-scopes like `firmware/reader` are fine when helpful).
- Keep commits atomic by concern; bundle coupled changes together (e.g., an `/api/*` contract change with its web/mock/check updates) and commit regenerated tracked artifacts (`firmware/src/drivers/web_ui_html.h`) alongside their source edits so every commit stays green in CI.
- Add a concise body explaining **why** when the rationale, hardware caveat, or migration impact is non-obvious.

## Reference Docs

- **Hardware probing, RTC/timezone rules, sleep policies, or real-device acceptance checks**: read `firmware/README.md`.
- **Web mock dev server or real-device `ESP_HOST` proxying**: read `web/README.md`.

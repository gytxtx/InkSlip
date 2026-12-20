import { createHash } from 'node:crypto';
import { readFileSync, writeFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { gzipSync } from 'node:zlib';

const distHtmlPath = resolve(import.meta.dirname, '../dist/index.html');
const headerPath = resolve(import.meta.dirname, '../../firmware/src/drivers/web_ui_html.h');

const raw = readFileSync(distHtmlPath);
const gz = gzipSync(raw, { level: 9 });
const hash = createHash('sha256').update(gz).digest('hex').slice(0, 12);
const etag = `"${hash}"`;

const cols = 16;
const lines = [];
for (let i = 0; i < gz.length; i += cols) {
  const slice = gz.subarray(i, Math.min(i + cols, gz.length));
  const row = Array.from(slice, (b) => `0x${b.toString(16).padStart(2, '0')}`).join(', ');
  lines.push(`    ${row},`);
}

const header = `// AUTO-GENERATED FILE — DO NOT EDIT DIRECTLY.
// Source: web/ (Preact + Vite single-file build)
// Regenerate via: cd web && npm run build:fw
// Raw HTML: ${raw.length} bytes | Gzip: ${gz.length} bytes (${((gz.length / raw.length) * 100).toFixed(1)}%)
#pragma once

#if defined(FIRMWARE_TARGET_ESP8266)
#include <cstddef>
#include <cstdint>
#include <pgmspace.h>

namespace drivers {

static constexpr char kWebUiEtag[] = ${JSON.stringify(etag)};
static constexpr size_t kWebUiHtmlGzLen = ${gz.length}u;
static const uint8_t kWebUiHtmlGz[${gz.length}] PROGMEM = {
${lines.join('\n')}
};

}  // namespace drivers
#endif
`;

writeFileSync(headerPath, header, 'utf8');
console.log(
  `[export-header] Wrote ${headerPath}\n` +
    `  raw=${raw.length} B, gzip=${gz.length} B (${((gz.length / raw.length) * 100).toFixed(1)}%), etag=${etag}`,
);

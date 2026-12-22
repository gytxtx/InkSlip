import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import zlib from 'node:zlib';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(__dirname, '..');
const distHtml = path.join(repoRoot, 'web', 'dist', 'index.html');
const fwHeader = path.join(repoRoot, 'firmware', 'src', 'net', 'web_ui_html.h');
const webSrcDir = path.join(repoRoot, 'web', 'src');
const MAX_GZIP_BYTES = 60 * 1024;

const failures = [];

if (!fs.existsSync(distHtml)) {
  failures.push(`Missing single-file bundle: ${path.relative(repoRoot, distHtml)}`);
} else {
  const html = fs.readFileSync(distHtml, 'utf8');
  const gz = zlib.gzipSync(Buffer.from(html, 'utf8'), { level: 9 });

  if (gz.length >= MAX_GZIP_BYTES) {
    failures.push(`Gzip bundle too large: ${gz.length} B (limit < ${MAX_GZIP_BYTES} B)`);
  }

  if (/<script[^>]+src=/i.test(html)) {
    failures.push('Bundle contains external <script src=...> tag');
  }
  if (/<link[^>]+rel=["']?stylesheet["']?/i.test(html)) {
    failures.push('Bundle contains external stylesheet <link>');
  }
  const allowedXmlNs = new Set([
    'http://www.w3.org/2000/svg',
    'http://www.w3.org/1998/Math/MathML',
    'http://www.w3.org/1999/xhtml',
    'http://www.w3.org/1999/xlink',
  ]);
  const externalUrls = (html.match(/https?:\/\/[a-z0-9-]+(?:\.[a-z0-9-]+)+[^\s"'<>)]*/gi) ?? []).filter(
    (u) => !allowedXmlNs.has(u),
  );
  if (externalUrls.length > 0) {
    failures.push(`Bundle contains external HTTP(S) URLs: ${externalUrls.slice(0, 3).join(', ')}`);
  }

  if (!fs.existsSync(fwHeader)) {
    failures.push(`Missing generated firmware header: ${path.relative(repoRoot, fwHeader)}`);
  } else {
    const headerText = fs.readFileSync(fwHeader, 'utf8');
    const lenMatch = headerText.match(/kWebUiHtmlGzipLen\s*=\s*(\d+)u;/);
    if (!lenMatch || Number(lenMatch[1]) !== gz.length) {
      failures.push(
        `Firmware header length mismatch: header=${lenMatch ? lenMatch[1] : 'missing'}, dist gzip=${gz.length}`,
      );
    }
  }

  if (failures.length === 0) {
    console.log(
      `PASS web bundle check: ${Buffer.byteLength(html, 'utf8')} B raw, ${gz.length} B gzip (< ${MAX_GZIP_BYTES} B), offline singlefile OK`,
    );
  }
}

function walkFiles(dir) {
  const out = [];
  for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
    if (entry.name === 'generated') continue;
    const full = path.join(dir, entry.name);
    if (entry.isDirectory()) out.push(...walkFiles(full));
    else if (/\.(ts|tsx|css)$/.test(entry.name)) out.push(full);
  }
  return out;
}

if (fs.existsSync(webSrcDir)) {
  const forbiddenSep = /[\u00B7\u2022\u30FB]/;
  for (const file of walkFiles(webSrcDir)) {
    const content = fs.readFileSync(file, 'utf8');
    if (forbiddenSep.test(content)) {
      failures.push(`Forbidden middle-dot/bullet separator in ${path.relative(repoRoot, file)}`);
    }
  }
}

if (failures.length > 0) {
  for (const msg of failures) console.error(`FAIL: ${msg}`);
  process.exit(1);
}

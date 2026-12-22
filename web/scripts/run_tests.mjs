import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { build } from 'esbuild';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const webDir = path.resolve(__dirname, '..');
const testsDir = path.join(webDir, 'tests');
const outDir = fs.mkdtempSync(path.join(os.tmpdir(), 'inkslip-web-test-'));

try {
  const entryPoints = fs
    .readdirSync(testsDir)
    .filter((f) => f.endsWith('.test.ts'))
    .map((f) => path.join(testsDir, f));

  await build({
    entryPoints,
    outdir: outDir,
    bundle: true,
    format: 'esm',
    platform: 'node',
    target: 'node20',
    outExtension: { '.js': '.mjs' },
  });

  const built = fs
    .readdirSync(outDir)
    .filter((f) => f.endsWith('.mjs'))
    .map((f) => path.join(outDir, f));

  const res = spawnSync(process.execPath, ['--test', ...built], { stdio: 'inherit' });
  process.exitCode = res.status ?? 1;
} finally {
  fs.rmSync(outDir, { recursive: true, force: true });
}

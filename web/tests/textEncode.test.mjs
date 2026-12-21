import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import test from 'node:test';
import ts from 'typescript';

// Load the two standalone browser utilities on Node 20 without a TS runtime dependency.
async function utility(name) {
  const src = await readFile(new URL('../src/utils/' + name + '.ts', import.meta.url), 'utf8');
  const js = ts.transpile(src, { target: ts.ScriptTarget.ES2022, module: ts.ModuleKind.ESNext });
  return import('data:text/javascript;base64,' + Buffer.from(js).toString('base64'));
}
const { inspectText, decodeSample, convertText } = await utility('textEncode');
const { uploadFilesSequential } = await utility('browser');
const bytes = hex => Buffer.from(hex, 'hex');
const txt = (...parts) => new File(parts, 'book.TXT', { lastModified: 12345 });

async function expectOutput(file, encoding, value) {
  const out = await convertText(file, encoding);
  assert.equal(out.name, file.name);
  assert.equal(out.lastModified, file.lastModified);
  assert.deepEqual(Buffer.from(await out.arrayBuffer()), Buffer.from(value));
}

test('BOM, byte order, newlines and empty input', async () => {
  for (const [hex, source] of [
    ['efbbbfe4b8ad0d0a', 'UTF-8'], ['fffe2d4e0d000a00', 'UTF-16LE'], ['feff4e2d000d000a', 'UTF-16BE'],
  ]) {
    const file = txt(bytes(hex));
    const sample = await inspectText(file);
    assert.equal(sample.evidence, 'bom');
    assert.equal(sample.encoding, source);
    assert.equal(decodeSample(sample, source), '中\n');
    await expectOutput(file, source, '中\n');
  }
  assert.equal((await inspectText(txt(Buffer.from('Hello', 'utf16le')))).encoding, 'UTF-16LE');
  await expectOutput(txt(), 'UTF-8', '');
  await expectOutput(txt('a\rb\r\nc\nd\r'), 'UTF-8', 'a\nb\nc\nd\n');
});

test('legacy detection is tentative and manually overridable', async () => {
  const file = txt(bytes('d6d0cec495328236'));
  const sample = await inspectText(file);
  assert.equal(sample.evidence, 'guess');
  assert.equal(sample.encoding, 'GB18030');
  assert.equal(decodeSample(sample, 'UTF-8'), null);
  await expectOutput(file, sample.encoding, '中文𠀀');
  await expectOutput(txt(bytes('d6d0cec4')), 'GBK', '中文');
  await expectOutput(txt(bytes('c163c5e9a4a4a4e5')), 'Big5', '繁體中文');
  await expectOutput(txt(bytes('82a0')), 'Shift_JIS', 'あ');
  await expectOutput(txt(bytes('80')), 'windows-1252', '€');
});

test('bounded reads preserve split scalars, surrogate pairs and CRLF', async () => {
  const prefix = 'a'.repeat(65535);
  for (const [file, encoding, expected] of [
    [txt(prefix, '😀'), 'UTF-8', prefix + '😀'],
    [txt(prefix, bytes('95328236')), 'GB18030', prefix + '𠀀'],
    [txt(prefix, '\r\nx'), 'UTF-8', prefix + '\nx'],
    [txt(Buffer.from(prefix.slice(0, 32767) + '😀', 'utf16le')), 'UTF-16LE', prefix.slice(0, 32767) + '😀'],
  ]) {
    file.arrayBuffer = () => assert.fail('whole file read');
    const sample = await inspectText(file);
    assert.equal(sample.partial, true);
    assert.equal(sample.bytes.length, 65536);
    assert.doesNotMatch(decodeSample(sample, encoding), /�/);
    await expectOutput(file, encoding, expected);
  }
});

test('binary, unsupported signatures, invalid tails and cancellation', async () => {
  assert.equal((await inspectText(txt(bytes('000001020300')))).evidence, 'binary');
  assert.equal((await inspectText(txt(bytes('fffe0000')))).evidence, 'unsupported');
  for (const [hex, encoding] of [['ff', 'UTF-8'], ['f09f', 'UTF-8'], ['00d8', 'UTF-16LE'],
    ['d8', 'UTF-16BE'], ['953282', 'GB18030'], ['00', 'UTF-8']]) {
    const file = txt('x'.repeat(65536), bytes(hex));
    assert.ok(decodeSample(await inspectText(file), encoding));
    await assert.rejects(convertText(file, encoding));
  }
  await assert.rejects(convertText(txt('a'), 'UTF-8', AbortSignal.abort()), { name: 'AbortError' });
});

test('review precedes every upload and cancellation discards the batch', async () => {
  const font = new File(['font'], 'font.rfnt');
  const batch = [font, txt('a'), txt('b')];
  const seen = [];
  const result = await uploadFilesSequential(batch, () => assert.fail('unexpected request'), {
    prepare: async (file, index, count) => {
      seen.push([index, count]);
      return index === 1 ? { file, source: 'GBK' } : null;
    },
  });
  assert.equal(result.cancelled, true);
  assert.deepEqual(seen, [[1, 2], [2, 2]]);
  const sent = [];
  const ok = await uploadFilesSequential(batch, async file => {
    sent.push(file);
    return { ok: true, status: 200 };
  }, { prepare: async file => ({ file, source: 'UTF-8' }) });
  assert.deepEqual(sent, batch);
  assert.equal(ok.transcodedEnc, 'UTF-8');
});

test('opt-out keeps original bytes and stops on authentication or conflicts', async () => {
  for (const status of [401, 409]) {
    const raw = txt(bytes('ff'));
    let calls = 0;
    const result = await uploadFilesSequential([raw, txt('skip')], async file => {
      calls++;
      assert.equal(file, raw);
      return { ok: false, status };
    });
    assert.equal(calls, 1);
    assert.equal(result.unauthorized, status === 401);
    assert.equal(result.conflict, status === 409);
  }
});

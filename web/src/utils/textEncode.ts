export const encodings = ['UTF-8', 'UTF-16LE', 'UTF-16BE', 'GB18030', 'GBK', 'Big5', 'Shift_JIS', 'windows-1252'] as const;
export type SourceEncoding = typeof encodings[number];
export interface TextSample {
  bytes: Uint8Array;
  partial: boolean;
  encoding?: SourceEncoding;
  evidence: 'bom' | 'guess' | 'binary' | 'unknown' | 'unsupported';
}

const chunkSize = 64 * 1024;

function binary(text: string): boolean {
  if (text.includes('\0')) return true;
  let controls = 0;
  for (let i = 0; i < text.length; i++) {
    const c = text.charCodeAt(i);
    if (c === 127 || (c < 32 && c !== 9 && c !== 10 && c !== 12 && c !== 13)) controls++;
  }
  return controls * 10 > text.length;
}

// Leave an incomplete final character buffered only if more bytes are known to follow.
export function decodeSample(sample: TextSample, encoding: SourceEncoding): string | null {
  try {
    const text = new TextDecoder(encoding, { fatal: true }).decode(sample.bytes, { stream: sample.partial });
    return binary(text) ? null : text.replace(/\r\n?/g, '\n');
  } catch {
    return null;
  }
}

export async function inspectText(file: File): Promise<TextSample> {
  const bytes = new Uint8Array(await file.slice(0, chunkSize).arrayBuffer());
  const sample: TextSample = { bytes, partial: bytes.length < file.size, evidence: 'unknown' };
  const [a, b, c, d] = bytes;
  if ((a === 255 && b === 254 && c === 0 && d === 0) || (a === 0 && b === 0 && c === 254 && d === 255))
    return { ...sample, evidence: 'unsupported' };
  if (a === 239 && b === 187 && c === 191) return { ...sample, encoding: 'UTF-8', evidence: 'bom' };
  if (a === 255 && b === 254) return { ...sample, encoding: 'UTF-16LE', evidence: 'bom' };
  if (a === 254 && b === 255) return { ...sample, encoding: 'UTF-16BE', evidence: 'bom' };

  if (bytes.includes(0)) {
    // ASCII-heavy UTF-16 without a signature has a dominant zero-byte lane.
    let even = 0, odd = 0;
    for (let i = 0; i < bytes.length; i++) {
      if (bytes[i] === 0) {
        if (i % 2) odd++;
        else even++;
      }
    }
    const encoding = odd > even ? 'UTF-16LE' : 'UTF-16BE';
    if (Math.max(even, odd) >= Math.max(4, bytes.length / 6) &&
        Math.max(even, odd) > Math.min(even, odd) * 8 && decodeSample(sample, encoding) !== null)
      return { ...sample, encoding, evidence: 'guess' };
    return { ...sample, evidence: 'binary' };
  }
  for (const encoding of ['UTF-8', 'GB18030'] as const) {
    if (decodeSample(sample, encoding) !== null) return { ...sample, encoding, evidence: 'guess' };
  }
  return sample;
}

// File parts are immutable Blobs. Only the current chunk is held as decoded JS text.
export async function convertText(file: File, encoding: SourceEncoding, signal?: AbortSignal): Promise<File> {
  const decoder = new TextDecoder(encoding, { fatal: true });
  const parts: Blob[] = [];
  let pendingCR = false;
  for (let offset = 0; offset < file.size; offset += chunkSize) {
    signal?.throwIfAborted();
    const end = Math.min(offset + chunkSize, file.size);
    const bytes = await file.slice(offset, end).arrayBuffer();
    signal?.throwIfAborted();
    const more = end < file.size;
    let text = decoder.decode(bytes, { stream: more });
    if (binary(text)) throw new Error('Non-text input');
    if (pendingCR) text = '\r' + text;
    pendingCR = more && text.endsWith('\r');
    if (pendingCR) text = text.slice(0, -1);
    parts.push(new Blob([text.replace(/\r\n?/g, '\n')]));
  }
  return new File(parts, file.name, { type: 'text/plain;charset=utf-8', lastModified: file.lastModified });
}

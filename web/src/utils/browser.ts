import { maybeConvertTxtToUtf8 } from './textEncode';

const encoder = new TextEncoder();

export function utf8ByteLength(str: string): number {
  return encoder.encode(str).length;
}

// Truncate a string cleanly on UTF-16 code-point boundaries so its UTF-8 encoding fits within maxBytes.
export function truncateUtf8Bytes(str: string, maxBytes: number): string {
  if (maxBytes <= 0 || !str) return '';
  if (utf8ByteLength(str) <= maxBytes) return str;
  let out = '';
  let used = 0;
  for (const ch of str) {
    const n = encoder.encode(ch).length;
    if (used + n > maxBytes) break;
    out += ch;
    used += n;
  }
  return out;
}

export function triggerBrowserDownload(source: Blob | string, filename: string): void {
  const isBlob = typeof source !== 'string';
  const url = isBlob ? URL.createObjectURL(source) : source;
  const a = document.createElement('a');
  a.href = url;
  a.download = filename || 'download';
  document.body.appendChild(a);
  a.click();
  a.remove();
  if (isBlob) window.setTimeout(() => URL.revokeObjectURL(url), 1000);
}

export interface SequentialUploadResult {
  ok: boolean;
  conflict: boolean;
  unauthorized: boolean;
  transcodedEnc: string;
}

export async function uploadFilesSequential(
  files: File[],
  uploader: (file: File, onProgress: (pct: number) => void) => Promise<{ ok: boolean; status: number }>,
  opts: {
    autoUtf8?: boolean;
    onProgress?: (cur: number, total: number, pct: number) => void;
  } = {},
): Promise<SequentialUploadResult> {
  let transcodedEnc = '';
  for (let i = 0; i < files.length; i++) {
    let target = files[i];
    if (opts.autoUtf8 && target.name.toLowerCase().endsWith('.txt')) {
      const conv = await maybeConvertTxtToUtf8(target);
      target = conv.file;
      if (conv.converted) transcodedEnc = conv.sourceEncoding;
    }
    opts.onProgress?.(i + 1, files.length, 0);
    const res = await uploader(target, (pct) => opts.onProgress?.(i + 1, files.length, pct));
    if (!res.ok) {
      return {
        ok: false,
        conflict: res.status === 409,
        unauthorized: res.status === 401,
        transcodedEnc,
      };
    }
  }
  return { ok: true, conflict: false, unauthorized: false, transcodedEnc };
}

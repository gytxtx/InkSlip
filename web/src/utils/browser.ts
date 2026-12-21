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

export interface PreparedFile {
  file: File;
  source: string;
}

export interface SequentialUploadResult {
  cancelled?: boolean;
  ok: boolean;
  conflict: boolean;
  unauthorized: boolean;
  transcodedEnc: string;
}

export async function uploadFilesSequential(
  files: File[],
  uploader: (file: File, onProgress: (pct: number) => void) => Promise<{ ok: boolean; status: number }>,
  opts: {
    prepare?: (file: File, index: number, total: number) => Promise<PreparedFile | null>;
    onProgress?: (cur: number, total: number, pct: number) => void;
  } = {},
): Promise<SequentialUploadResult> {
  const queue = files.slice();
  const sources = new Set<string>();
  if (opts.prepare) {
    const texts = queue.filter((file) => /\.txt$/i.test(file.name));
    let index = 0;
    // Review the entire batch before sending anything, including non-TXT files.
    for (let i = 0; i < queue.length; i++) {
      if (!/\.txt$/i.test(queue[i].name)) continue;
      const prepared = await opts.prepare(queue[i], ++index, texts.length);
      if (!prepared) {
        return { cancelled: true, ok: false, conflict: false, unauthorized: false, transcodedEnc: '' };
      }
      queue[i] = prepared.file;
      if (prepared.source) sources.add(prepared.source);
    }
  }
  const transcodedEnc = Array.from(sources).join(' / ');
  for (let i = 0; i < queue.length; i++) {
    const target = queue[i];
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

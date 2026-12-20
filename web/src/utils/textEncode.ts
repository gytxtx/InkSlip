export interface TranscodeResult {
  file: File;
  converted: boolean;
  sourceEncoding: string;
}

// Detect non-UTF-8 Chinese/Unicode TXT files (GB18030/GBK, UTF-16LE/BE) in browser
// and convert to clean UTF-8 before uploading to the ESP8266 reader (zero firmware RAM cost).
export async function maybeConvertTxtToUtf8(file: File): Promise<TranscodeResult> {
  if (!file.name.toLowerCase().endsWith('.txt')) {
    return { file, converted: false, sourceEncoding: 'binary' };
  }
  const buf = await file.arrayBuffer();
  const bytes = new Uint8Array(buf);
  if (bytes.length === 0) {
    return { file, converted: false, sourceEncoding: 'UTF-8' };
  }

  // UTF-8 BOM
  if (bytes.length >= 3 && bytes[0] === 0xef && bytes[1] === 0xbb && bytes[2] === 0xbf) {
    return { file, converted: false, sourceEncoding: 'UTF-8' };
  }

  // UTF-16 LE / BE BOM
  if (bytes.length >= 2 && ((bytes[0] === 0xff && bytes[1] === 0xfe) || (bytes[0] === 0xfe && bytes[1] === 0xff))) {
    const enc = bytes[0] === 0xff ? 'utf-16le' : 'utf-16be';
    try {
      const text = new TextDecoder(enc).decode(bytes.subarray(2));
      const out = new File([new TextEncoder().encode(text)], file.name, { type: 'text/plain;charset=utf-8' });
      return { file: out, converted: true, sourceEncoding: enc.toUpperCase() };
    } catch {
      return { file, converted: false, sourceEncoding: 'UTF-8' };
    }
  }

  // Strict UTF-8 check: if valid UTF-8, keep untouched
  try {
    new TextDecoder('utf-8', { fatal: true }).decode(bytes);
    return { file, converted: false, sourceEncoding: 'UTF-8' };
  } catch {
    // Fallback to GB18030 (superset of GBK & GB2312)
    try {
      const text = new TextDecoder('gb18030').decode(bytes);
      const out = new File([new TextEncoder().encode(text)], file.name, { type: 'text/plain;charset=utf-8' });
      return { file: out, converted: true, sourceEncoding: 'GB18030' };
    } catch {
      return { file, converted: false, sourceEncoding: 'unknown' };
    }
  }
}

export interface PbmImage {
  width: number;
  height: number;
  data: Uint8Array;
}

export type DitherAlgo = 'atkinson' | 'floyd' | 'bayer';

const UTF8_DECODER = new TextDecoder();

export function parsePbmP4(buffer: ArrayBuffer): PbmImage {
  const bytes = new Uint8Array(buffer);
  let pos = 0;

  function readToken(): string {
    while (pos < bytes.length) {
      const c = bytes[pos];
      if (c === 35) {
        while (pos < bytes.length && bytes[pos] !== 10) pos++;
      } else if (c === 32 || c === 9 || c === 10 || c === 13) {
        pos++;
      } else {
        break;
      }
    }
    const start = pos;
    while (pos < bytes.length) {
      const c = bytes[pos];
      if (c === 32 || c === 9 || c === 10 || c === 13 || c === 35) break;
      pos++;
    }
    return UTF8_DECODER.decode(bytes.subarray(start, pos));
  }

  const magic = readToken();
  if (magic !== 'P4') throw new Error('Invalid PBM P4 header');
  const width = Number(readToken());
  const height = Number(readToken());
  if (!Number.isInteger(width) || !Number.isInteger(height) || width <= 0 || height <= 0) {
    throw new Error('Invalid PBM dimensions');
  }
  if (pos < bytes.length && (bytes[pos] === 10 || bytes[pos] === 13 || bytes[pos] === 32 || bytes[pos] === 9)) {
    pos++;
  }
  const expected = Math.ceil(width / 8) * height;
  const data = bytes.subarray(pos, pos + expected);
  if (data.length < expected) throw new Error('Truncated PBM payload');
  return { width, height, data };
}

export function drawPbmToCanvas(pbm: PbmImage, canvas: HTMLCanvasElement): void {
  canvas.width = pbm.width;
  canvas.height = pbm.height;
  const ctx = canvas.getContext('2d');
  if (!ctx) return;
  const img = ctx.createImageData(pbm.width, pbm.height);
  const stride = Math.ceil(pbm.width / 8);
  for (let y = 0; y < pbm.height; y++) {
    for (let x = 0; x < pbm.width; x++) {
      const byte = pbm.data[y * stride + (x >> 3)];
      const isBlack = ((byte >> (7 - (x & 7))) & 1) !== 0;
      const v = isBlack ? 24 : 247;
      const idx = (y * pbm.width + x) * 4;
      img.data[idx] = v;
      img.data[idx + 1] = v;
      img.data[idx + 2] = v;
      img.data[idx + 3] = 255;
    }
  }
  ctx.putImageData(img, 0, 0);
}

const BAYER_4X4 = [
  0, 8, 2, 10,
  12, 4, 14, 6,
  3, 11, 1, 9,
  15, 7, 13, 5,
];

/**
 * Packs RGBA pixels into raw 1-bit row-major framebuffer bytes
 * (1 = black, 0 = white) matching firmware wallpaper storage.
 */
export function ditherTo1Bit(
  rgba: Uint8ClampedArray,
  width: number,
  height: number,
  algo: DitherAlgo,
  threshold: number,
  invert: boolean,
): Uint8Array {
  const gray = new Float32Array(width * height);
  for (let i = 0; i < width * height; i++) {
    const r = rgba[i * 4];
    const g = rgba[i * 4 + 1];
    const b = rgba[i * 4 + 2];
    const lum = 0.299 * r + 0.587 * g + 0.114 * b;
    gray[i] = invert ? 255 - lum : lum;
  }

  const stride = Math.ceil(width / 8);
  const packed = new Uint8Array(stride * height);

  for (let y = 0; y < height; y++) {
    for (let x = 0; x < width; x++) {
      const i = y * width + x;
      let val = gray[i];
      let cut = threshold;
      if (algo === 'bayer') {
        const b = BAYER_4X4[(y & 3) * 4 + (x & 3)];
        cut = threshold + ((b / 15) - 0.5) * 128;
      }
      const white = val >= cut;
      const out = white ? 255 : 0;
      if (!white) {
        packed[y * stride + (x >> 3)] |= 1 << (7 - (x & 7));
      }
      if (algo === 'bayer') continue;
      const err = val - out;
      if (algo === 'floyd') {
        if (x + 1 < width) gray[i + 1] += (err * 7) / 16;
        if (y + 1 < height) {
          if (x > 0) gray[i + width - 1] += (err * 3) / 16;
          gray[i + width] += (err * 5) / 16;
          if (x + 1 < width) gray[i + width + 1] += (err * 1) / 16;
        }
      } else {
        const e = err / 8;
        if (x + 1 < width) gray[i + 1] += e;
        if (x + 2 < width) gray[i + 2] += e;
        if (y + 1 < height) {
          if (x > 0) gray[i + width - 1] += e;
          gray[i + width] += e;
          if (x + 1 < width) gray[i + width + 1] += e;
        }
        if (y + 2 < height) gray[i + width * 2] += e;
      }
    }
  }
  return packed;
}

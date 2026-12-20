export type DitherMode = 'atkinson' | 'floyd' | 'bayer';

export const EPD_W = 296;
export const EPD_H = 128;
export const EPD_ROW_BYTES = (EPD_W + 7) >> 3;  // 37
export const EPD_BUF_SIZE = EPD_ROW_BYTES * EPD_H;  // 4736

const BAYER_4X4 = [
  [0, 8, 2, 10],
  [12, 4, 14, 6],
  [3, 11, 1, 9],
  [15, 7, 13, 5],
];

// Scale & center-cover crop an image once into a reusable 296x128 luminance buffer.
export function extractEpdLuminance(img: HTMLImageElement): Float32Array {
  const lum = new Float32Array(EPD_W * EPD_H);
  lum.fill(255);
  const cvs = document.createElement('canvas');
  cvs.width = EPD_W;
  cvs.height = EPD_H;
  const ctx = cvs.getContext('2d');
  if (!ctx) return lum;

  ctx.fillStyle = '#ffffff';
  ctx.fillRect(0, 0, EPD_W, EPD_H);
  const sw = img.naturalWidth || img.width || EPD_W;
  const sh = img.naturalHeight || img.height || EPD_H;
  const scale = Math.max(EPD_W / sw, EPD_H / sh);
  const dw = sw * scale;
  const dh = sh * scale;
  ctx.drawImage(img, (EPD_W - dw) / 2, (EPD_H - dh) / 2, dw, dh);

  const rgba = ctx.getImageData(0, 0, EPD_W, EPD_H).data;
  for (let i = 0, p = 0; i < lum.length; i++, p += 4) {
    lum[i] = 0.299 * rgba[p] + 0.587 * rgba[p + 1] + 0.114 * rgba[p + 2];
  }
  return lum;
}

// Dither a cached 296x128 luminance buffer into InkSlip's 1-bit buffer (bit 1 = paper white, bit 0 = ink).
export function ditherLuminanceToEpd1Bit(
  srcLum: Float32Array,
  mode: DitherMode,
  threshold: number,
  invert: boolean,
): Uint8Array {
  const out = new Uint8Array(EPD_BUF_SIZE);
  out.fill(0xff);
  const lum = mode === 'bayer' ? srcLum : new Float32Array(srcLum);

  const addErr = (x: number, y: number, err: number) => {
    if (x >= 0 && x < EPD_W && y >= 0 && y < EPD_H) {
      lum[y * EPD_W + x] += err;
    }
  };

  for (let y = 0; y < EPD_H; y++) {
    const rowOff = y * EPD_ROW_BYTES;
    for (let x = 0; x < EPD_W; x++) {
      const idx = y * EPD_W + x;
      const oldVal = lum[idx];
      let white: boolean;
      if (mode === 'bayer') {
        const bias = ((BAYER_4X4[y & 3][x & 3] + 0.5) / 16 - 0.5) * 160;
        white = oldVal + bias >= threshold;
      } else {
        white = oldVal >= threshold;
        const err = oldVal - (white ? 255 : 0);
        if (mode === 'atkinson') {
          const q = err / 8;
          addErr(x + 1, y, q);
          addErr(x + 2, y, q);
          addErr(x - 1, y + 1, q);
          addErr(x, y + 1, q);
          addErr(x + 1, y + 1, q);
          addErr(x, y + 2, q);
        } else {
          addErr(x + 1, y, (err * 7) / 16);
          addErr(x - 1, y + 1, (err * 3) / 16);
          addErr(x, y + 1, (err * 5) / 16);
          addErr(x + 1, y + 1, err / 16);
        }
      }
      if (invert) white = !white;
      if (!white) {
        out[rowOff + (x >> 3)] &= ~(0x80 >> (x & 7));
      }
    }
  }
  return out;
}

export function ditherImageToEpd1Bit(
  img: HTMLImageElement,
  mode: DitherMode,
  threshold: number,
  invert: boolean,
): Uint8Array {
  return ditherLuminanceToEpd1Bit(extractEpdLuminance(img), mode, threshold, invert);
}

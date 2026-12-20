import { useEffect, useRef } from 'preact/hooks';
import type { ScreenSnapshot } from '../types';

interface EinkScreenCanvasProps {
  snapshot: ScreenSnapshot | null;
  emptyText: string;
  onCanvasReady?: (canvas: HTMLCanvasElement | null) => void;
}

// Little-endian ABGR packed constants for #F2F1EC paper vs #121212 ink.
const PAPER_RGBA = 0xffecf1f2;
const INK_RGBA = 0xff121212;

// Render InkSlip's 1-bit monochrome framebuffer (bit 1 = paper white, bit 0 = ink black).
export function EinkScreenCanvas({ snapshot, emptyText, onCanvasReady }: EinkScreenCanvasProps) {
  const canvasRef = useRef<HTMLCanvasElement>(null);
  const imgRef = useRef<ImageData | null>(null);

  useEffect(() => {
    onCanvasReady?.(canvasRef.current);
    return () => onCanvasReady?.(null);
  }, [onCanvasReady]);

  useEffect(() => {
    const cvs = canvasRef.current;
    if (!cvs || !snapshot) return;
    const { width, height, bytes, inverted } = snapshot;
    if (cvs.width !== width) cvs.width = width;
    if (cvs.height !== height) cvs.height = height;
    const ctx = cvs.getContext('2d');
    if (!ctx) return;

    let img = imgRef.current;
    if (!img || img.width !== width || img.height !== height) {
      img = ctx.createImageData(width, height);
      imgRef.current = img;
    }
    const px32 = new Uint32Array(img.data.buffer);
    const rowBytes = (width + 7) >> 3;
    const bytesLen = bytes.length;
    const onColor = inverted ? INK_RGBA : PAPER_RGBA;
    const offColor = inverted ? PAPER_RGBA : INK_RGBA;

    for (let y = 0; y < height; y++) {
      const rowStart = y * rowBytes;
      const dstRow = y * width;
      for (let x = 0; x < width; x++) {
        const byteIdx = rowStart + (x >> 3);
        const bitOn = byteIdx >= bytesLen || (bytes[byteIdx] & (0x80 >> (x & 7))) !== 0;
        px32[dstRow + x] = bitOn ? onColor : offColor;
      }
    }
    ctx.putImageData(img, 0, 0);
  }, [snapshot]);

  return (
    <div class="epd-bezel">
      {snapshot ? (
        <canvas
          ref={canvasRef}
          class={`epd-canvas${snapshot.portrait ? ' portrait' : ''}`}
          width={snapshot.width}
          height={snapshot.height}
        />
      ) : (
        <div class="epd-placeholder mono muted">{emptyText}</div>
      )}
    </div>
  );
}

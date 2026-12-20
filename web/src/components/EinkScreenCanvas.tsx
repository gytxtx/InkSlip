import { useEffect, useRef } from 'preact/hooks';
import type { ScreenSnapshot } from '../types';

interface EinkScreenCanvasProps {
  snapshot: ScreenSnapshot | null;
  emptyText: string;
  onCanvasReady?: (canvas: HTMLCanvasElement | null) => void;
}

// Render InkSlip's 1-bit monochrome framebuffer (bit 1 = paper white, bit 0 = ink black).
export function EinkScreenCanvas({ snapshot, emptyText, onCanvasReady }: EinkScreenCanvasProps) {
  const canvasRef = useRef<HTMLCanvasElement>(null);

  useEffect(() => {
    onCanvasReady?.(canvasRef.current);
    return () => onCanvasReady?.(null);
  }, [onCanvasReady]);

  useEffect(() => {
    const cvs = canvasRef.current;
    if (!cvs || !snapshot) return;
    const { width, height, bytes } = snapshot;
    cvs.width = width;
    cvs.height = height;
    const ctx = cvs.getContext('2d');
    if (!ctx) return;

    const img = ctx.createImageData(width, height);
    const data = img.data;
    const rowBytes = (width + 7) >> 3;

    for (let y = 0; y < height; y++) {
      const rowStart = y * rowBytes;
      for (let x = 0; x < width; x++) {
        const byteIdx = rowStart + (x >> 3);
        const bitMask = 0x80 >> (x & 7);
        const isPaper = byteIdx < bytes.length ? (bytes[byteIdx] & bitMask) !== 0 : true;
        const p = (y * width + x) * 4;
        // Authentic e-ink paper off-white (#F2F1EC) vs deep ink (#121212)
        if (isPaper) {
          data[p] = 242;
          data[p + 1] = 241;
          data[p + 2] = 236;
        } else {
          data[p] = 18;
          data[p + 1] = 18;
          data[p + 2] = 18;
        }
        data[p + 3] = 255;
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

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
    const { width, height, bytes, inverted } = snapshot;
    if (cvs.width !== width) cvs.width = width;
    if (cvs.height !== height) cvs.height = height;
    const ctx = cvs.getContext('2d');
    if (!ctx) return;

    const img = ctx.createImageData(width, height);
    const data = img.data;
    const rowBytes = (width + 7) >> 3;
    const bytesLen = bytes.length;
    const bitMasks = [0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01];

    for (let y = 0; y < height; y++) {
      const rowStart = y * rowBytes;
      const fullRow = rowStart + rowBytes <= bytesLen;
      let p = y * width * 4;
      for (let x = 0; x < width; x++, p += 4) {
        const byteIdx = rowStart + (x >> 3);
        const rawPaper =
          (!fullRow && byteIdx >= bytesLen) || (bytes[byteIdx] & bitMasks[x & 7]) !== 0;
        const isPaper = inverted ? !rawPaper : rawPaper;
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

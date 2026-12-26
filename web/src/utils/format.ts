export function formatBytes(bytes: number): string {
  if (!Number.isFinite(bytes) || bytes < 0) return '0 B';
  if (bytes < 1024) return `${Math.round(bytes)} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
  if (bytes < 1024 * 1024 * 1024) return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
  return `${(bytes / (1024 * 1024 * 1024)).toFixed(2)} GB`;
}

export function formatUptime(ms: number): string {
  const totalMinutes = Math.max(0, Math.floor(ms / 60000));
  const hours = Math.floor(totalMinutes / 60);
  const minutes = totalMinutes % 60;
  return hours > 0 ? `${hours}h ${minutes}m` : `${minutes}m`;
}

export function formatUtcTime(utcSeconds: number, offsetMinutes = 0): string {
  if (!utcSeconds) return '--:--';
  const d = new Date((utcSeconds + offsetMinutes * 60) * 1000);
  const hh = String(d.getUTCHours()).padStart(2, '0');
  const mm = String(d.getUTCMinutes()).padStart(2, '0');
  return `${hh}:${mm}`;
}

export function formatUtcDateTime(utcSeconds: number, offsetMinutes = 0): string {
  if (!utcSeconds) return '--';
  const d = new Date((utcSeconds + offsetMinutes * 60) * 1000);
  const yyyy = d.getUTCFullYear();
  const mon = String(d.getUTCMonth() + 1).padStart(2, '0');
  const day = String(d.getUTCDate()).padStart(2, '0');
  const hh = String(d.getUTCHours()).padStart(2, '0');
  const mm = String(d.getUTCMinutes()).padStart(2, '0');
  return `${yyyy}-${mon}-${day} ${hh}:${mm}`;
}

const UTF8_ENCODER = new TextEncoder();

export function utf8ByteLength(text: string): number {
  return UTF8_ENCODER.encode(text).length;
}

export function joinVfsPath(dir: string, name: string): string {
  const cleanDir = dir.endsWith('/') ? dir.slice(0, -1) : dir;
  const cleanName = name.replace(/^\/+/, '');
  return `${cleanDir}/${cleanName}`;
}

export function parentVfsPath(path: string): string {
  const trimmed = path.replace(/\/+$/, '');
  if (!trimmed || trimmed === '/books' || trimmed === '/fonts' || /^\/mnt\/mmcblk0p[1-9]\d*$/.test(trimmed)) {
    return trimmed || '/books';
  }
  const idx = trimmed.lastIndexOf('/');
  if (idx <= 0) return '/books';
  return trimmed.slice(0, idx);
}

export function isSdPartitionPath(path: string): boolean {
  return /^\/mnt\/mmcblk0p[1-9]\d*(\/|$)/.test(path);
}

export function fileBaseName(path: string): string {
  const idx = path.lastIndexOf('/');
  return idx >= 0 ? path.slice(idx + 1) : path;
}

export function hasLargeDisplay(caps: number): boolean {
  return (caps & (1 << 4)) !== 0;
}

export function formatUtcOffset(offsetMinutes: number): string {
  if (!Number.isFinite(offsetMinutes)) return 'UTC+00:00';
  const sign = offsetMinutes < 0 ? '-' : '+';
  const abs = Math.abs(Math.round(offsetMinutes));
  const hh = String(Math.floor(abs / 60)).padStart(2, '0');
  const mm = String(abs % 60).padStart(2, '0');
  return `UTC${sign}${hh}:${mm}`;
}

export function displayResolution(caps: number): { width: number; height: number } {
  return hasLargeDisplay(caps) ? { width: 400, height: 300 } : { width: 296, height: 128 };
}

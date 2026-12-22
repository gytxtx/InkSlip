import { useCallback, useEffect, useState } from 'preact/hooks';
import { getConfig, getSystemInfo } from '../api';
import type { SystemInfo } from '../generated/schema';

/**
 * Owns the device status snapshot shared by the shell header, the aside
 * summary, and the panels. All requests are serialized by `api.ts`.
 */
export function useDeviceStatus() {
  const [system, setSystem] = useState<SystemInfo | null>(null);
  const [utcOffset, setUtcOffset] = useState(0);
  const [online, setOnline] = useState(true);
  const [busy, setBusy] = useState(false);

  const load = useCallback(async () => {
    setBusy(true);
    try {
      const [info, cfg] = await Promise.all([getSystemInfo(), getConfig()]);
      setSystem(info);
      setUtcOffset(cfg.utcOffsetMinutes);
      setOnline(true);
    } catch {
      setOnline(false);
    } finally {
      setBusy(false);
    }
  }, []);

  const refresh = useCallback(async () => {
    setBusy(true);
    try {
      const info = await getSystemInfo();
      setSystem(info);
      setOnline(true);
    } catch {
      setOnline(false);
    } finally {
      setBusy(false);
    }
  }, []);

  useEffect(() => {
    void load();
  }, [load]);

  return { system, utcOffset, setUtcOffset, online, setOnline, busy, refresh, load };
}

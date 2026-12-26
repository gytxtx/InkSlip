import { useRef, useState } from 'preact/hooks';
import { getSystemScreen, uploadOta } from '../api';
import { apiErrorText } from '../utils/errors';
import { wifiModeLabel } from '../components/DeviceAside';
import { Download, Monitor, RefreshCw, Upload, ICON_SIZE } from '../components/Icons';
import { Button, FileButton } from '../components/ui/Button';
import { Card, CardHead } from '../components/ui/Card';
import { EmptyState, ProgressBar, StatGrid, type StatItem } from '../components/ui/Feedback';
import type { SystemInfo } from '../generated/schema';
import type { Messages } from '../i18n';
import type { ConfirmState, ToastTone } from '../types';
import { displayResolution, formatBytes, formatUtcDateTime } from '../utils/format';
import { drawPbmToCanvas, parsePbmP4 } from '../utils/pbm';

interface DevicePanelProps {
  t: Messages;
  system: SystemInfo | null;
  utcOffsetMinutes: number;
  onToast: (text: string, tone?: ToastTone) => void;
  onConfirm: (dialog: ConfirmState) => void;
}

export function DevicePanel({
  t,
  system,
  utcOffsetMinutes,
  onToast,
  onConfirm,
}: DevicePanelProps) {
  const canvasRef = useRef<HTMLCanvasElement>(null);
  const [hasScreen, setHasScreen] = useState(false);
  const [screenBusy, setScreenBusy] = useState(false);

  const [otaFile, setOtaFile] = useState<File | null>(null);
  const [otaPct, setOtaPct] = useState<number | null>(null);
  const [otaLabel, setOtaLabel] = useState('');

  const res = displayResolution(system?.caps ?? 0);
  const isEsp8266 = (system?.board ?? '').toLowerCase().includes('esp8266');

  function formatLocalizedUptime(ms: number): string {
    const totalMin = Math.max(0, Math.floor(ms / 60000));
    const h = Math.floor(totalMin / 60);
    const m = totalMin % 60;
    return h > 0 ? t.overview.uptimeHm(h, m) : t.overview.uptimeM(m);
  }

  async function refreshScreen() {
    setScreenBusy(true);
    try {
      const buf = await getSystemScreen();
      const pbm = parsePbmP4(buf);
      if (canvasRef.current) {
        drawPbmToCanvas(pbm, canvasRef.current);
      }
      setHasScreen(true);
    } catch (err) {
      onToast(apiErrorText(t, err, t.screen.unavailable), 'err');
    } finally {
      setScreenBusy(false);
    }
  }

  function exportPng() {
    if (!canvasRef.current || !hasScreen) return;
    const a = document.createElement('a');
    a.href = canvasRef.current.toDataURL('image/png');
    a.download = `inkslip-screen-${Date.now()}.png`;
    a.click();
    onToast(t.screen.savedPng, 'ok');
  }

  function startOta() {
    if (!otaFile || isEsp8266) return;
    const target = otaFile;
    onConfirm({
      title: t.ota.cfmTitle,
      message: t.ota.cfm(target.name, formatBytes(target.size)),
      danger: true,
      busyLabel: t.ota.uploading(target.name),
      onConfirm: async () => {
        setOtaPct(0);
        setOtaLabel(t.ota.uploading(target.name));
        try {
          await uploadOta(target, (pct) => {
            setOtaPct(pct);
            if (pct >= 100) setOtaLabel(t.ota.verifying);
          });
          onToast(t.ota.ok, 'ok');
          setOtaFile(null);
        } catch (err) {
          onToast(t.ota.fail(apiErrorText(t, err, t.common.actionFail)), 'err');
        } finally {
          setOtaPct(null);
          setOtaLabel('');
        }
      },
    });
  }

  const stats: StatItem[] = [
    { label: t.overview.board, value: system?.board || '--' },
    { label: t.overview.display, value: `${res.width} x ${res.height}` },
    { label: t.overview.wifiMode, value: wifiModeLabel(system, t) },
    { label: t.overview.freeHeap, value: system ? formatBytes(system.freeHeap) : '--' },
    { label: t.overview.maxFreeBlock, value: system ? formatBytes(system.maxFreeBlock) : '--' },
    { label: t.overview.uptime, value: system ? formatLocalizedUptime(system.uptimeMs) : '--' },
    { label: t.overview.battery, value: system?.batteryValid ? `${system.batteryPct}%` : '--' },
    {
      label: t.overview.sdCard,
      value: system ? (system.sdMounted ? t.overview.sdMounted : t.overview.sdNone) : '--',
    },
    ...(system?.partitions ?? [])
      .filter((p) => p.state === 'mounted')
      .map((p) => ({
        label: p.label ? `SD p${p.number} - ${p.label}` : `SD p${p.number}`,
        value: `${formatBytes(p.freeBytes ?? 0)} / ${formatBytes(p.totalBytes ?? 0)}`,
      })),
    {
      label: t.overview.clock,
      value: system?.timeValid ? formatUtcDateTime(system.utcSeconds, utcOffsetMinutes) : '--',
    },
  ];

  return (
    <>
      <Card>
        <StatGrid items={stats} />
      </Card>

      <Card>
        <CardHead
          title={t.screen.title}
          description={t.screen.hint}
          icon={<Monitor size={ICON_SIZE.md} />}
          actions={
            <>
              <Button disabled={screenBusy} onClick={() => void refreshScreen()}>
                <RefreshCw size={ICON_SIZE.sm} />
                {screenBusy ? t.screen.refreshing : t.screen.refresh}
              </Button>
              <Button disabled={!hasScreen} onClick={exportPng}>
                <Download size={ICON_SIZE.sm} />
                {t.screen.exportPng}
              </Button>
            </>
          }
        />
        <div class="canvas-frame">
          <canvas ref={canvasRef} style={{ display: hasScreen ? 'block' : 'none' }} />
          {!hasScreen && (
            <EmptyState
              icon={<Monitor size={ICON_SIZE.lg} />}
              title={screenBusy ? t.screen.refreshing : t.screen.empty}
            />
          )}
        </div>
      </Card>

      <Card>
        <CardHead
          title={t.ota.title}
          description={isEsp8266 ? t.ota.unsupportedEsp8266 : t.ota.desc}
          actions={
            !isEsp8266 ? (
              <>
                <FileButton
                  label={otaFile ? otaFile.name : t.ota.pickBtn}
                  accept=".bin"
                  onFiles={(files) => setOtaFile(files[0] ?? null)}
                >
                  <Upload size={ICON_SIZE.sm} />
                </FileButton>
                <Button
                  variant="primary"
                  disabled={!otaFile || otaPct !== null}
                  onClick={startOta}
                >
                  {otaPct !== null ? t.ota.startBusy : t.ota.startBtn}
                </Button>
              </>
            ) : undefined
          }
        />
        {otaPct !== null && (
          <div class="upload-panel" role="status">
            <ProgressBar value={otaPct} label={otaLabel || t.ota.verifying} />
          </div>
        )}
      </Card>
    </>
  );
}

import { useRef, useState } from 'preact/hooks';
import { ApiError, getSystemScreen, uploadOta } from '../api';
import { Download, Monitor, RefreshCw, Upload } from '../components/Icons';
import { ProgressBar } from '../components/Ui';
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
    } catch {
      onToast(t.screen.unavailable, 'err');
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
      onConfirm: async () => {
        setOtaPct(0);
        try {
          await uploadOta(target, (pct) => setOtaPct(pct));
          onToast(t.ota.ok, 'ok');
          setOtaFile(null);
        } catch (err) {
          const code = err instanceof ApiError ? err.code : 'failed';
          onToast(t.ota.fail(code), 'err');
        } finally {
          setOtaPct(null);
        }
      },
    });
  }

  const wifiLabel = system
    ? system.wifiMode === 'ap'
      ? t.overview.modeAp
      : t.overview.modeLan
    : '--';

  return (
    <>
      <div className="card">
        <div className="detail-grid">
          <div>
            <span>{t.overview.board}</span>
            <strong>{system?.board || '--'}</strong>
          </div>
          <div>
            <span>{t.overview.display}</span>
            <strong>
              {res.width} x {res.height}
            </strong>
          </div>
          <div>
            <span>{t.overview.wifiMode}</span>
            <strong>{wifiLabel}</strong>
          </div>
          <div>
            <span>{t.overview.freeHeap}</span>
            <strong>{system ? formatBytes(system.freeHeap) : '--'}</strong>
          </div>
          <div>
            <span>{t.overview.maxFreeBlock}</span>
            <strong>{system ? formatBytes(system.maxFreeBlock) : '--'}</strong>
          </div>
          <div>
            <span>{t.overview.uptime}</span>
            <strong>{system ? formatLocalizedUptime(system.uptimeMs) : '--'}</strong>
          </div>
          <div>
            <span>{t.overview.battery}</span>
            <strong>{system?.batteryValid ? `${system.batteryPct}%` : '--'}</strong>
          </div>
          <div>
            <span>{t.overview.sdCard}</span>
            <strong>
              {system ? (system.sdMounted ? t.overview.sdMounted : t.overview.sdNone) : '--'}
            </strong>
          </div>
          <div>
            <span>{t.overview.clock}</span>
            <strong>
              {system?.timeValid ? formatUtcDateTime(system.utcSeconds, utcOffsetMinutes) : '--'}
            </strong>
          </div>
        </div>
      </div>

      <div className="card">
        <div className="card-head">
          <div className="section-bar-actions">
            <Monitor size={15} />
            <h3>{t.screen.title}</h3>
          </div>
          <div className="section-bar-actions">
            <button
              type="button"
              className="button secondary"
              disabled={screenBusy}
              onClick={() => void refreshScreen()}
            >
              <RefreshCw size={14} />
              {t.screen.refresh}
            </button>
            <button
              type="button"
              className="button secondary"
              disabled={!hasScreen}
              onClick={exportPng}
            >
              <Download size={14} />
              {t.screen.exportPng}
            </button>
          </div>
        </div>
        <div className="hint-bar">{t.screen.hint}</div>
        <div className="canvas-frame">
          <canvas ref={canvasRef} style={{ display: hasScreen ? 'block' : 'none' }} />
          {!hasScreen && <div className="empty-state">{t.screen.empty}</div>}
        </div>
      </div>

      <div className="card">
        <div className="card-head">
          <h3>{t.ota.title}</h3>
          {!isEsp8266 && (
            <div className="section-bar-actions">
              <label className="button secondary" style={{ cursor: 'pointer' }}>
                <Upload size={14} />
                {otaFile ? otaFile.name : t.ota.pickBtn}
                <input
                  type="file"
                  accept=".bin"
                  hidden
                  onChange={(e) => setOtaFile(e.currentTarget.files?.[0] ?? null)}
                />
              </label>
              <button
                type="button"
                className="button primary"
                disabled={!otaFile || otaPct !== null}
                onClick={startOta}
              >
                {t.ota.startBtn}
              </button>
            </div>
          )}
        </div>
        <div className="hint-bar">
          {isEsp8266 ? t.ota.unsupportedEsp8266 : t.ota.desc}
        </div>
        {otaPct !== null && (
          <div className="card-pad">
            <div className="section-bar" style={{ marginBottom: '8px', fontSize: '12px' }}>
              <span>{t.ota.uploading(otaPct)}</span>
            </div>
            <ProgressBar value={otaPct} />
          </div>
        )}
      </div>
    </>
  );
}

#!/usr/bin/env python3
"""
Lightweight browser-based interactive simulator for InkSlip (ESP8266 2.9" E-Ink Reader).
Reuses the exact C++ firmware rendering binary (firmware/.pio/build/native_sim/program[.exe])
with zero external Python dependencies (stdlib only).

Usage:
    python tools/sim_server.py [--port 8765]
"""

import argparse
import http.server
import json
import os
import pathlib
import subprocess
import sys
import threading

ROOT = pathlib.Path(__file__).resolve().parent.parent
SIM_BIN_WIN = ROOT / "firmware" / ".pio" / "build" / "native_sim" / "program.exe"
SIM_BIN_POSIX = ROOT / "firmware" / ".pio" / "build" / "native_sim" / "program"

HTML_PAGE = r"""<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8" />
<title>InkSlip Simulator</title>
<style>
  :root { --bg: #f4f4f2; --panel: #ffffff; --ink: #111111; --muted: #555; --border: #111; }
  * { box-sizing: border-box; }
  body { margin: 0; padding: 24px; font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace;
         background: var(--bg); color: var(--ink); display: flex; flex-direction: column; align-items: center; gap: 16px; }
  .frame { background: var(--panel); border: 2px solid var(--border); padding: 16px; display: flex; flex-direction: column; gap: 12px; }
  .bezel { background: #1e1e1e; padding: 14px; display: inline-block; }
  canvas { display: block; image-rendering: pixelated; background: #fff; }
  .meta { display: flex; justify-content: space-between; font-size: 12px; gap: 16px; border-top: 1px solid #ddd; padding-top: 8px; }
  .controls { display: grid; grid-template-columns: repeat(3, 1fr); gap: 8px; }
  button { background: #fff; color: #111; border: 2px solid #111; padding: 10px 8px; font: inherit; font-size: 13px; cursor: pointer; }
  button:hover { background: #111; color: #fff; }
  button:active { opacity: 0.85; }
  .row { display: flex; gap: 8px; flex-wrap: wrap; align-items: center; font-size: 12px; }
  .badge { border: 1px solid #111; padding: 2px 6px; font-weight: bold; }
</style>
</head>
<body>
  <div class="frame">
    <div class="row" style="justify-content: space-between;">
      <strong>InkSlip Simulator (296 &times; 128)</strong>
      <div class="row">
        <label><input type="checkbox" id="chkDirty" checked /> Show Dirty Rect</label>
        <label>Scale:
          <select id="selScale">
            <option value="1">1x</option>
            <option value="2" selected>2x</option>
            <option value="3">3x</option>
          </select>
        </label>
        <button id="btnPng" style="padding:4px 8px;">Export PNG</button>
      </div>
    </div>

    <div class="bezel">
      <canvas id="epd" width="296" height="128"></canvas>
    </div>

    <div class="meta">
      <div>Refresh: <span id="lblRefresh" class="badge">-</span></div>
      <div>Dirty: <span id="lblDirty">-</span></div>
      <div>Page/Focus: <span id="lblPage">-</span></div>
    </div>

    <div class="controls">
      <button onclick="sendCmd('RESET')">LEFT (Reset)</button>
      <button id="btnMid">MID (Hold / Click)</button>
      <button id="btnRight">RIGHT (Hold / Click)</button>
    </div>

    <div class="row">
      <span>Quick triggers:</span>
      <button style="padding:4px 8px;" onclick="sendCmd('MID_SHORT')">MID &lt;0.5s</button>
      <button style="padding:4px 8px;" onclick="sendCmd('MID_LONG')">MID 0.5-2s</button>
      <button style="padding:4px 8px;" onclick="sendCmd('MID_HOLD2S')">MID &ge;2s</button>
      <button style="padding:4px 8px;" onclick="sendCmd('RIGHT_SHORT')">RIGHT &lt;0.5s</button>
      <button style="padding:4px 8px;" onclick="sendCmd('RIGHT_LONG')">RIGHT 0.5-2s</button>
      <button style="padding:4px 8px;" onclick="sendCmd('RIGHT_HOLD2S')">RIGHT &ge;2s</button>
    </div>
    <div class="row" style="color:var(--muted);">
      Keys: [A]=MID short, [Shift+A]=MID long, [M]=MID 2s, [D]=RIGHT short, [Shift+D]=RIGHT long, [S]=RIGHT 2s, [R]=Reset
    </div>
  </div>

<script>
const canvas = document.getElementById('epd');
const ctx = canvas.getContext('2d');
let lastFrame = null;

function applyScale() {
  const s = Number(document.getElementById('selScale').value);
  canvas.style.width = (canvas.width * s) + 'px';
  canvas.style.height = (canvas.height * s) + 'px';
}
document.getElementById('selScale').addEventListener('change', applyScale);
document.getElementById('chkDirty').addEventListener('change', () => { if (lastFrame) renderFrame(lastFrame); });
applyScale();

function renderFrame(data) {
  lastFrame = data;
  if (canvas.width !== data.w || canvas.height !== data.h) {
    canvas.width = data.w;
    canvas.height = data.h;
    applyScale();
  }
  const img = ctx.createImageData(data.w, data.h);
  const hex = data.fb;
  const rowBytes = (data.w + 7) >> 3;
  const px = img.data;
  for (let y = 0; y < data.h; y++) {
    const rowOff = y * rowBytes;
    let p = y * data.w * 4;
    for (let bx = 0; bx < rowBytes; bx++) {
      const byteVal = parseInt(hex.slice((rowOff + bx) * 2, (rowOff + bx) * 2 + 2), 16);
      const maxBit = Math.min(8, data.w - (bx << 3));
      for (let bit = 0; bit < maxBit; bit++, p += 4) {
        const isWhite = (byteVal & (0x80 >> bit)) !== 0;
        if (isWhite) {
          px[p] = 242; px[p + 1] = 241; px[p + 2] = 236;
        } else {
          px[p] = 18; px[p + 1] = 18; px[p + 2] = 18;
        }
        px[p + 3] = 255;
      }
    }
  }
  ctx.putImageData(img, 0, 0);

  const [dx, dy, dw, dh] = data.dirty;
  if (document.getElementById('chkDirty').checked && dw > 0 && dh > 0) {
    ctx.save();
    ctx.strokeStyle = data.refresh === 'FULL_CLEAN' ? '#0066cc' : '#e02424';
    ctx.lineWidth = 1;
    ctx.strokeRect(dx + 0.5, dy + 0.5, Math.max(0, dw - 1), Math.max(0, dh - 1));
    ctx.restore();
  }
  document.getElementById('lblRefresh').textContent = data.refresh;
  document.getElementById('lblDirty').textContent = `${dx},${dy} ${dw}x${dh}`;
  document.getElementById('lblPage').textContent = `page=${data.page} focus=${data.focus}`;
}

async function sendCmd(cmd) {
  const res = await fetch('/api/cmd', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ cmd })
  });
  const data = await res.json();
  renderFrame(data);
}

function bindHoldButton(el, prefix) {
  let start = 0, timer = null, fired2s = false;
  const down = () => {
    start = Date.now(); fired2s = false;
    timer = setTimeout(() => { fired2s = true; sendCmd(prefix + '_HOLD2S'); }, 2000);
  };
  const up = () => {
    if (!start) return;
    clearTimeout(timer);
    const dt = Date.now() - start;
    start = 0;
    if (fired2s) return;
    sendCmd(dt >= 500 ? (prefix + '_LONG') : (prefix + '_SHORT'));
  };
  el.addEventListener('mousedown', down);
  el.addEventListener('mouseup', up);
  el.addEventListener('mouseleave', () => { clearTimeout(timer); start = 0; });
}
bindHoldButton(document.getElementById('btnMid'), 'MID');
bindHoldButton(document.getElementById('btnRight'), 'RIGHT');

window.addEventListener('keydown', (e) => {
  if (e.key === 'a') sendCmd('MID_SHORT');
  else if (e.key === 'A') sendCmd('MID_LONG');
  else if (e.key === 'm' || e.key === 'M') sendCmd('MID_HOLD2S');
  else if (e.key === 'd') sendCmd('RIGHT_SHORT');
  else if (e.key === 'D') sendCmd('RIGHT_LONG');
  else if (e.key === 's' || e.key === 'S') sendCmd('RIGHT_HOLD2S');
  else if (e.key === 'r' || e.key === 'R') sendCmd('RESET');
});

document.getElementById('btnPng').addEventListener('click', () => {
  const a = document.createElement('a');
  a.download = 'eink-preview.png';
  a.href = canvas.toDataURL('image/png');
  a.click();
});

sendCmd('STATE');
</script>
</body>
</html>
"""


class SimProcess:
    def __init__(self, bin_path: pathlib.Path, book_path: str | None = None, font_path: str | None = None):
        self.lock = threading.Lock()
        cmd = [str(bin_path), "--interactive"]
        if book_path:
            cmd.extend(["--book", book_path])
        if font_path:
            cmd.extend(["--font", font_path])
        self.proc = subprocess.Popen(
            cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            text=True,
            bufsize=1,
        )
        # Consume initial boot frame
        self.last_json = self.proc.stdout.readline().strip()

    def send(self, cmd: str) -> str:
        with self.lock:
            if cmd == "STATE" and self.last_json:
                return self.last_json
            assert self.proc.stdin and self.proc.stdout
            self.proc.stdin.write(cmd + "\n")
            self.proc.stdin.flush()
            line = self.proc.stdout.readline().strip()
            if line:
                self.last_json = line
            return self.last_json

    def close(self):
        if self.proc.poll() is None:
            try:
                assert self.proc.stdin
                self.proc.stdin.write("QUIT\n")
                self.proc.stdin.flush()
            except OSError:
                pass
            self.proc.terminate()


def make_handler(sim: SimProcess):
    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path == "/" or self.path.startswith("/?"):
                body = HTML_PAGE.encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
            else:
                self.send_error(404)

        def do_POST(self):
            if self.path == "/api/cmd":
                length = int(self.headers.get("Content-Length", "0"))
                payload = json.loads(self.rfile.read(length).decode("utf-8"))
                cmd = str(payload.get("cmd", "STATE"))
                out = sim.send(cmd).encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(out)))
                self.end_headers()
                self.wfile.write(out)
            else:
                self.send_error(404)

        def log_message(self, fmt, *args):
            pass

    return Handler


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--book", type=str, default=None, help="Optional UTF-8 .txt file to preview")
    parser.add_argument("--font", type=str, default=None, help="Optional external .rfnt bitmap font")
    args = parser.parse_args()

    bin_path = SIM_BIN_WIN if os.name == "nt" else SIM_BIN_POSIX
    if not bin_path.exists():
        print(f"Simulator binary not found: {bin_path}", file=sys.stderr)
        print("Run: python -m platformio run -d firmware -e native_sim", file=sys.stderr)
        sys.exit(1)

    sim = SimProcess(bin_path, args.book, args.font)
    server = http.server.ThreadingHTTPServer(("127.0.0.1", args.port), make_handler(sim))
    print(f"E-Ink Browser Simulator running at http://127.0.0.1:{args.port}")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
        sim.close()


if __name__ == "__main__":
    main()

import { defaultDeviceConfig, parseConfigParams } from './src/deviceConfig';
import { version } from './package.json';
import { defineConfig, type Plugin } from 'vite';
import preact from '@preact/preset-vite';
import { viteSingleFile } from 'vite-plugin-singlefile';
import type { IncomingMessage } from 'node:http';

function readBody(req: IncomingMessage): Promise<string> {
  return new Promise((resolve) => {
    const chunks: Buffer[] = [];
    req.on('data', (c: Buffer) => chunks.push(c));
    req.on('end', () => resolve(Buffer.concat(chunks).toString('utf8')));
  });
}

// Synthesize a crisp 296x128 1-bit monochrome framebuffer (bit 1 = paper white, bit 0 = ink black)
// mimicking InkSlip's Transfer/Clock layout so local previews show a realistic e-ink screen.
function buildMockScreenBuffer(): Buffer {
  const W = 296;
  const H = 128;
  const rowBytes = (W + 7) >> 3;
  const buf = Buffer.alloc(rowBytes * H, 0xff);

  const setBlack = (x: number, y: number) => {
    if (x < 0 || x >= W || y < 0 || y >= H) return;
    buf[y * rowBytes + (x >> 3)] &= ~(0x80 >> (x & 7));
  };
  const fillRect = (x: number, y: number, w: number, h: number) => {
    for (let yy = y; yy < y + h; yy++) {
      for (let xx = x; xx < x + w; xx++) setBlack(xx, yy);
    }
  };
  const drawRect = (x: number, y: number, w: number, h: number) => {
    fillRect(x, y, w, 1);
    fillRect(x, y + h - 1, w, 1);
    fillRect(x, y, 1, h);
    fillRect(x + w - 1, y, 1, h);
  };

  // Top header inverted bar + divider
  fillRect(0, 0, W, 18);
  // Knock out crisp white pixel brand marks inside top bar
  for (let i = 0; i < 6; i++) {
    for (let y = 5; y < 13; y++) {
      for (let x = 8 + i * 7; x < 12 + i * 7; x++) {
        buf[y * rowBytes + (x >> 3)] |= 0x80 >> (x & 7);
      }
    }
  }
  // Vertical split + bottom status line
  fillRect(184, 18, 1, 86);
  fillRect(0, 104, W, 1);

  // Left: large 7-segment style "18:24"
  const segs: Record<string, number[]> = {
    '1': [2, 5],
    '8': [0, 1, 2, 3, 4, 5, 6],
    '2': [0, 2, 3, 4, 6],
    '4': [1, 2, 3, 5],
  };
  const drawDigit = (ch: string, ox: number, oy: number) => {
    const s = segs[ch] || [];
    if (s.includes(0)) fillRect(ox + 3, oy, 18, 4);
    if (s.includes(1)) fillRect(ox, oy + 3, 4, 18);
    if (s.includes(2)) fillRect(ox + 20, oy + 3, 4, 18);
    if (s.includes(3)) fillRect(ox + 3, oy + 20, 18, 4);
    if (s.includes(4)) fillRect(ox, oy + 23, 4, 18);
    if (s.includes(5)) fillRect(ox + 20, oy + 23, 4, 18);
    if (s.includes(6)) fillRect(ox + 3, oy + 40, 18, 4);
  };
  drawDigit('1', 14, 30);
  drawDigit('8', 46, 30);
  fillRect(78, 42, 4, 4);
  fillRect(78, 58, 4, 4);
  drawDigit('2', 90, 30);
  drawDigit('4', 122, 30);

  // Decorative date & indoor bars
  fillRect(14, 84, 110, 3);
  fillRect(14, 92, 74, 3);

  // Right: fake QR pattern (Transfer screen feel)
  drawRect(202, 26, 72, 72);
  const drawFinder = (fx: number, fy: number) => {
    drawRect(fx, fy, 16, 16);
    fillRect(fx + 4, fy + 4, 8, 8);
  };
  drawFinder(206, 30);
  drawFinder(254, 30);
  drawFinder(206, 78);
  for (let y = 32; y < 92; y += 4) {
    for (let x = 208; x < 268; x += 4) {
      if ((x < 224 && y < 48) || (x > 250 && y < 48) || (x < 224 && y > 74)) continue;
      if (((x * 7 + y * 13) & 3) === 0) fillRect(x, y, 3, 3);
    }
  }

  // Bottom bar progress meter + battery glyph
  drawRect(10, 111, 160, 8);
  fillRect(12, 113, 102, 4);
  drawRect(256, 111, 26, 9);
  fillRect(282, 113, 3, 5);
  fillRect(258, 113, 18, 5);

  return buf;
}

function mockDeviceApi(): Plugin {
  const screenBuf = buildMockScreenBuffer();
  const state = {
    ip: '192.168.1.36',
    ap: false,
    bat: 82,
    sd: true,
    sdDiag: 'SDHC 16GB',
    fsTotal: 2_097_152,
    fsUsed: 421_888,
    sdTotal: 15_931_539_456,
    sdUsed: 3_482_210_304,
    heap: 21504,
    maxBlock: 16384,
    uptimeSec: 1842,
    fullRefreshes: 6,
    partialRefreshes: 34,
    sessionMin: 32,
    indoorTemp: '23.4C',
    indoorHumi: '48%',
    weather: '晴 18C',
    font: '',
    builtinFontPx: 12,
    builtinFontGlyphs: 26753,
    config: { ...defaultDeviceConfig, wifiSsid: 'HomeWiFi' },
    timeValid: true,
    rtcVerified: true,
    version,
    chip: 'ESP8266',
    board: 'esp8266_gdem029a01',
    psramFree: 0,
    timeText: '18:24',
    dateText: '2026-12-20 周日',
    lunarText: '冬月十二',
    hasSleepNote: true,
    hasSleepWallpaper: false,
    weatherData: {
      hasData: true,
      city: '上海',
      cond: '晴',
      condCode: 1,
      temp: '18',
      min: '10',
      max: '22',
      humi: '48',
      forecast: [
        { label: '今天', cond: '晴', low: '10', high: '22', labelSlot: 1, condCode: 1 },
        { label: '明天', cond: '多云', low: '11', high: '20', labelSlot: 2, condCode: 2 },
        { label: '后天', cond: '小雨', low: '9', high: '17', labelSlot: 3, condCode: 6 },
      ],
    },
  };

  interface MockBook {
    name: string;
    path: string;
    size: number;
    sd: boolean;
    active: boolean;
    deleted: boolean;
    resumeOffset: number;
    bookmarks: number[];
    content: string;
  }

  let books: MockBook[] = [
    {
      name: '山间来信.txt',
      path: '/books/山间来信.txt',
      size: 245760,
      sd: true,
      active: true,
      deleted: false,
      resumeOffset: 157286,
      bookmarks: [18432, 86016, 157286],
      content:
        '第一章 冬夜来信\n\n窗外落着细雪，松林在夜风里发出低沉的沙沙声。桌上的墨水屏阅读器安静地亮着微弱的环境反光，字迹像刚印在宣纸上一样锐利……\n',
    },
    {
      name: '瓦尔登湖.txt',
      path: '/books/瓦尔登湖.txt',
      size: 512000,
      sd: true,
      active: false,
      deleted: false,
      resumeOffset: 138240,
      bookmarks: [42100],
      content: '我步入丛林，因为我希望生活得有意义，我希望活得深刻，并汲取生命中所有的精华……\n',
    },
    {
      name: '海底两万里.txt',
      path: '/books/海底两万里.txt',
      size: 688128,
      sd: true,
      active: false,
      deleted: false,
      resumeOffset: 0,
      bookmarks: [],
      content: '一八六六年，整个海上发生了一件离奇的、神秘的、无法解释的事件……\n',
    },
    {
      name: '小王子.txt',
      path: '/小王子.txt',
      size: 86016,
      sd: false,
      active: false,
      deleted: false,
      resumeOffset: 73113,
      bookmarks: [24500, 61200],
      content: '六岁那年，我在一本描写原始森林的书里看到了一幅极其精彩的插画……\n',
    },
    {
      name: '旧笔记.txt.del',
      path: '/books/旧笔记.txt.del',
      size: 32768,
      sd: true,
      active: false,
      deleted: true,
      resumeOffset: 12000,
      bookmarks: [4096],
      content: '这是一份已移入回收站的旧读书笔记，随时可以一键恢复。\n',
    },
  ];

  let fonts = [
    { name: 'noto_16.rfnt', path: '/fonts/noto_16.rfnt', size: 524288, sd: true, pixelSize: 16, glyphCount: 6821 },
    { name: 'noto_18.rfnt', path: '/fonts/noto_18.rfnt', size: 642048, sd: true, pixelSize: 18, glyphCount: 6821 },
    { name: 'song_16.rfnt', path: '/fonts/song_16.rfnt', size: 498112, sd: false, pixelSize: 16, glyphCount: 6763 },
  ];

  const extraDirs = new Set<string>(['1:/books', '1:/fonts', '0:/fonts']);
  let sleepNote = {
    title: '今日备忘',
    body: '1. 完成墨水屏局刷优化\n2. 晚上读完《山间来信》',
    qr: 'https://github.com/gytxtx/InkSlip',
  };

  const pctOf = (off: number, sz: number) => (sz > 0 ? Math.min(100, Math.round((off * 100) / sz)) : 0);

  return {
    name: 'mock-esp8266-api',
    configureServer(server) {
      server.middlewares.use(async (req, res, next) => {
        if (req.url === '/favicon.ico') {
          res.statusCode = 204;
          res.end();
          return;
        }
        if (!req.url?.startsWith('/api/')) return next();

        const method = req.method || 'GET';
        const readerHdr = String(req.headers['x-reader'] || '').trim();
        if (method !== 'GET' && readerHdr !== '1') {
          res.statusCode = 403;
          res.end('missing request header');
          return;
        }

        const url = new URL(req.url, 'http://localhost');
        res.setHeader('Cache-Control', 'no-store');

        const mockPin = process.env.MOCK_PIN || '482916';
        const mockToken = 'MOCKTOKEN24CHARSABCDEFGH';

        if (url.pathname === '/api/auth' && method === 'POST') {
          const params = new URLSearchParams(await readBody(req));
          const pin = (params.get('pin') || '').replace(/\D+/g, '');
          res.setHeader('Content-Type', 'application/json');
          if (pin === mockPin) {
            res.end(JSON.stringify({ ok: true, token: mockToken }));
          } else {
            res.statusCode = 401;
            res.end(JSON.stringify({ ok: false, retryAfter: 0 }));
          }
          return;
        }

        const tokenHdr = String(req.headers['x-reader-token'] || '').trim();
        if (process.env.MOCK_AUTH === '1' && tokenHdr !== mockToken) {
          res.statusCode = 401;
          res.setHeader('Content-Type', 'application/json');
          res.end(JSON.stringify({ error: 'pin_required' }));
          return;
        }

        if (url.pathname === '/api/status' && method === 'GET') {
          const act = books.find((b) => b.active && !b.deleted);
          const payload = {
            ...state,
            activeBook: act
              ? {
                  name: act.name,
                  path: act.path,
                  sd: act.sd,
                  size: act.size,
                  resumeOffset: act.resumeOffset,
                  progressPct: pctOf(act.resumeOffset, act.size),
                  bookmarkCount: act.bookmarks.length,
                }
              : null,
          };
          res.setHeader('Content-Type', 'application/json');
          res.end(JSON.stringify(payload));
          return;
        }

        if (url.pathname === '/api/screen' && method === 'GET') {
          const portrait = state.config.readerOrientation === 'portrait';
          res.setHeader('Content-Type', 'application/octet-stream');
          res.setHeader('X-Width', portrait ? '128' : '296');
          res.setHeader('X-Height', portrait ? '296' : '128');
          res.setHeader('X-Portrait', portrait ? '1' : '0');
          res.setHeader('X-Inverted', state.config.invertDisplay ? '1' : '0');
          res.end(screenBuf);
          return;
        }

        if (url.pathname === '/api/device/action' && method === 'POST') {
          const params = new URLSearchParams(await readBody(req));
          const action = params.get('action') || '';
          const allowed = new Set(['full_refresh', 'exit_transfer', 'sleep', 'storage_clear', 'reboot']);
          res.setHeader('Content-Type', 'application/json');
          if (!allowed.has(action)) {
            res.statusCode = 400;
            res.end(JSON.stringify({ ok: false, error: 'invalid_action' }));
            return;
          }
          if (action === 'full_refresh') state.fullRefreshes += 1;
          res.end(JSON.stringify({ ok: true, action }));
          return;
        }

        if (url.pathname === '/api/sleep/note') {
          if (method === 'GET') {
            res.setHeader('Content-Type', 'application/json');
            res.end(JSON.stringify(sleepNote));
            return;
          }
          if (method === 'POST') {
            const params = new URLSearchParams(await readBody(req));
            const title = params.get('title') || '';
            const body = params.get('body') || '';
            const qr = params.get('qr') || '';
            if (
              Buffer.byteLength(title, 'utf8') >= 40 ||
              Buffer.byteLength(body, 'utf8') >= 240 ||
              Buffer.byteLength(qr, 'utf8') >= 96
            ) {
              res.statusCode = 400;
              res.end('note too long');
              return;
            }
            sleepNote = { title, body, qr };
            state.hasSleepNote = Boolean(title || body || qr);
            res.end('ok');
            return;
          }
        }

        if (url.pathname === '/api/sleep/wallpaper') {
          if (method === 'POST') {
            await readBody(req);
            state.hasSleepWallpaper = true;
            res.end('ok');
            return;
          }
          if (method === 'DELETE') {
            state.hasSleepWallpaper = false;
            res.end('ok');
            return;
          }
        }

        if (url.pathname === '/api/books' && method === 'GET') {
          res.setHeader('Content-Type', 'application/json');
          res.end(
            JSON.stringify(
              books.map((b) => ({
                name: b.name,
                path: b.path,
                size: b.size,
                sd: b.sd,
                active: b.active,
                deleted: b.deleted,
                resumeOffset: b.resumeOffset,
                progressPct: pctOf(b.resumeOffset, b.size),
                bookmarkCount: b.bookmarks.length,
              })),
            ),
          );
          return;
        }

        if (url.pathname === '/api/book/bookmarks') {
          const p = url.searchParams.get('path') || '';
          const sd = url.searchParams.get('sd') === '1';
          const target = books.find((b) => b.path === p && b.sd === sd);
          if (!target) {
            res.statusCode = 404;
            res.end('book not found');
            return;
          }
          if (method === 'GET') {
            res.setHeader('Content-Type', 'application/json');
            res.end(
              JSON.stringify({
                path: target.path,
                sd: target.sd,
                size: target.size,
                resumeOffset: target.resumeOffset,
                progressPct: pctOf(target.resumeOffset, target.size),
                bookmarks: target.bookmarks.map((off) => ({ offset: off, pct: pctOf(off, target.size) })),
              }),
            );
            return;
          }
          if (method === 'DELETE') {
            const offParam = url.searchParams.get('offset');
            if (offParam !== null && offParam !== '') {
              const off = Number(offParam);
              target.bookmarks = target.bookmarks.filter((x) => x !== off);
            } else {
              target.bookmarks = [];
            }
            res.end('ok');
            return;
          }
        }

        if (url.pathname === '/api/book/reset-progress' && method === 'POST') {
          const params = new URLSearchParams(await readBody(req));
          const p = params.get('path') || '';
          const sd = params.get('sd') === '1';
          const target = books.find((b) => b.path === p && b.sd === sd);
          if (!target) {
            res.statusCode = 404;
            res.end('book not found');
            return;
          }
          target.resumeOffset = 0;
          res.end('ok');
          return;
        }

        if (url.pathname === '/api/fonts' && method === 'GET') {
          res.setHeader('Content-Type', 'application/json');
          res.end(
            JSON.stringify([
              {
                name: 'builtin',
                path: '',
                size: 427978,
                builtin: true,
                pixelSize: state.builtinFontPx,
                glyphCount: state.builtinFontGlyphs,
              },
              ...fonts,
            ]),
          );
          return;
        }

        if (url.pathname === '/api/font' && method === 'POST') {
          const p = url.searchParams.get('path') ?? '';
          if (p !== '' && !fonts.some((f) => f.path === p)) {
            res.statusCode = 404;
            res.end('font not found');
            return;
          }
          state.font = p;
          res.end('ok');
          return;
        }

        if (url.pathname === '/api/book' && method === 'DELETE') {
          const p = url.searchParams.get('path') || '';
          const sd = url.searchParams.get('sd') === '1';
          const target = books.find((b) => b.path === p && b.sd === sd && !b.deleted && !b.active);
          if (!target) {
            res.statusCode = 409;
            res.end('fail');
            return;
          }
          target.deleted = true;
          target.name = `${target.name}.del`;
          target.path = `${target.path}.del`;
          res.end('ok');
          return;
        }

        if (url.pathname === '/api/book/restore' && method === 'POST') {
          const p = url.searchParams.get('path') || '';
          const sd = url.searchParams.get('sd') === '1';
          const target = books.find((b) => b.path === p && b.sd === sd && b.deleted);
          if (!target) {
            res.statusCode = 404;
            res.end('fail');
            return;
          }
          target.deleted = false;
          target.name = target.name.replace(/\.del$/i, '');
          target.path = target.path.replace(/\.del$/i, '');
          res.end('ok');
          return;
        }

        if (url.pathname === '/api/upload' && method === 'POST') {
          const raw = await readBody(req);
          const match = raw.match(/filename="([^"]+)"/);
          const name = match ? match[1] : `book_${Date.now()}.txt`;
          const sd = url.searchParams.has('sd') ? url.searchParams.get('sd') === '1' : state.sd;
          if (sd && !state.sd) {
            res.statusCode = 503;
            res.end('storage unavailable');
            return;
          }
          if (name.toLowerCase().endsWith('.rfnt')) {
            const p = `/fonts/${name}`;
            if (fonts.some((f) => f.path === p)) {
              res.statusCode = 409;
              res.end('already exists');
              return;
            }
            fonts.push({ name, path: p, size: Math.max(4096, raw.length), sd, pixelSize: 16, glyphCount: 6800 });
            res.end('ok');
            return;
          }
          const p = sd ? `/books/${name}` : `/${name}`;
          if (books.some((b) => b.path === p && b.sd === sd)) {
            res.statusCode = 409;
            res.end('already exists');
            return;
          }
          books.unshift({
            name,
            path: p,
            size: Math.max(1024, raw.length),
            sd,
            active: false,
            deleted: false,
            resumeOffset: 0,
            bookmarks: [],
            content: '新上传的书籍示例内容。\n',
          });
          res.end('ok');
          return;
        }

        // --- Full File Manager Mock APIs ---
        if (url.pathname === '/api/fs/list' && method === 'GET') {
          const sd = url.searchParams.get('sd') === '1';
          const dir = url.searchParams.get('dir') || '/';
          const entries: Array<{
            name: string;
            path: string;
            dir: boolean;
            size: number;
            active: boolean;
            font: boolean;
            deleted: boolean;
          }> = [];
          const prefix = dir === '/' ? '/' : `${dir}/`;
          const seen = new Set<string>();

          for (const d of extraDirs) {
            const [sdFlag, dp] = d.split(':');
            if ((sdFlag === '1') !== sd) continue;
            if (!dp.startsWith(prefix) || dp === dir) continue;
            const rest = dp.slice(prefix.length);
            if (!rest.includes('/') && !seen.has(dp)) {
              seen.add(dp);
              entries.push({ name: rest, path: dp, dir: true, size: 0, active: false, font: false, deleted: false });
            }
          }
          for (const b of books) {
            if (b.sd !== sd) continue;
            if (!b.path.startsWith(prefix)) continue;
            const rest = b.path.slice(prefix.length);
            if (!rest.includes('/')) {
              entries.push({
                name: b.name,
                path: b.path,
                dir: false,
                size: b.size,
                active: b.active,
                font: false,
                deleted: b.deleted,
              });
            }
          }
          for (const f of fonts) {
            if (Boolean(f.sd) !== sd) continue;
            if (!f.path.startsWith(prefix)) continue;
            const rest = f.path.slice(prefix.length);
            if (!rest.includes('/')) {
              entries.push({
                name: f.name,
                path: f.path,
                dir: false,
                size: f.size,
                active: f.path === state.font,
                font: true,
                deleted: false,
              });
            }
          }
          res.setHeader('Content-Type', 'application/json');
          res.end(
            JSON.stringify({
              sd,
              dir,
              totalBytes: sd ? state.sdTotal : state.fsTotal,
              usedBytes: sd ? state.sdUsed : state.fsUsed,
              entries,
            }),
          );
          return;
        }

        if (url.pathname === '/api/fs/upload' && method === 'POST') {
          const sd = url.searchParams.get('sd') === '1';
          const dir = url.searchParams.get('dir') || '/';
          const raw = await readBody(req);
          const match = raw.match(/filename="([^"]+)"/);
          const name = match ? match[1] : `file_${Date.now()}.txt`;
          const p = dir === '/' ? `/${name}` : `${dir}/${name}`;
          if (name.toLowerCase().endsWith('.rfnt')) {
            fonts.push({ name, path: p, size: Math.max(4096, raw.length), sd, pixelSize: 16, glyphCount: 6800 });
          } else {
            books.unshift({
              name,
              path: p,
              size: Math.max(1024, raw.length),
              sd,
              active: false,
              deleted: false,
              resumeOffset: 0,
              bookmarks: [],
              content: '通过文件管理器上传的文本。\n',
            });
          }
          res.end('ok');
          return;
        }

        if (url.pathname === '/api/fs/preview' && method === 'GET') {
          const sd = url.searchParams.get('sd') === '1';
          const p = url.searchParams.get('path') || '';
          const b = books.find((x) => x.path === p && x.sd === sd);
          const text = b?.content || `Preview of ${p}\n\nInkSlip 2.9" E-Paper Reader.\n`;
          res.setHeader('Content-Type', 'text/plain; charset=utf-8');
          res.setHeader('X-File-Size', String(b?.size ?? text.length));
          res.setHeader('X-Truncated', (b?.size ?? 0) > 4096 ? '1' : '0');
          res.end(text);
          return;
        }

        if (url.pathname === '/api/fs/download' && method === 'GET') {
          const p = url.searchParams.get('path') || '/file.txt';
          res.setHeader('Content-Type', 'application/octet-stream');
          res.end(`Mock download content for ${p}\n`);
          return;
        }

        if (url.pathname === '/api/fs/mkdir' && method === 'POST') {
          const params = new URLSearchParams(await readBody(req));
          const key = `${params.get('sd') === '1' ? '1' : '0'}:${params.get('path') || ''}`;
          if (extraDirs.has(key)) {
            res.statusCode = 409;
            res.end('already exists');
            return;
          }
          extraDirs.add(key);
          res.end('ok');
          return;
        }

        if (url.pathname === '/api/fs/rename' && method === 'POST') {
          const params = new URLSearchParams(await readBody(req));
          const sd = params.get('sd') === '1';
          const from = params.get('from') || '';
          const to = params.get('to') || '';
          const b = books.find((x) => x.path === from && x.sd === sd);
          if (b) {
            b.path = to;
            b.name = to.split('/').pop() || b.name;
            res.end('ok');
            return;
          }
          const f = fonts.find((x) => x.path === from && Boolean(x.sd) === sd);
          if (f) {
            f.path = to;
            f.name = to.split('/').pop() || f.name;
            res.end('ok');
            return;
          }
          res.statusCode = 404;
          res.end('not found');
          return;
        }

        if (url.pathname === '/api/fs/item' && method === 'DELETE') {
          const sd = url.searchParams.get('sd') === '1';
          const p = url.searchParams.get('path') || '';
          const permanent = url.searchParams.get('permanent') === '1';
          const dirKey = `${sd ? '1' : '0'}:${p}`;
          if (extraDirs.has(dirKey)) {
            extraDirs.delete(dirKey);
            res.end('ok');
            return;
          }
          const b = books.find((x) => x.path === p && x.sd === sd);
          if (b) {
            if (b.active) {
              res.statusCode = 409;
              res.end('file in use');
              return;
            }
            if (!permanent && !b.deleted && p.toLowerCase().endsWith('.txt')) {
              b.deleted = true;
              b.name = `${b.name}.del`;
              b.path = `${b.path}.del`;
            } else {
              books = books.filter((x) => x !== b);
            }
            res.end('ok');
            return;
          }
          const beforeFonts = fonts.length;
          fonts = fonts.filter((x) => !(x.path === p && Boolean(x.sd) === sd && x.path !== state.font));
          res.statusCode = fonts.length < beforeFonts ? 200 : 404;
          res.end(fonts.length < beforeFonts ? 'ok' : 'not found');
          return;
        }

        if (url.pathname === '/api/fs/restore' && method === 'POST') {
          const params = new URLSearchParams(await readBody(req));
          const sd = params.get('sd') === '1';
          const p = params.get('path') || '';
          const b = books.find((x) => x.path === p && x.sd === sd && x.deleted);
          if (!b) {
            res.statusCode = 404;
            res.end('not found');
            return;
          }
          b.deleted = false;
          b.name = b.name.replace(/\.del$/i, '');
          b.path = b.path.replace(/\.del$/i, '');
          res.end('ok');
          return;
        }

        if (url.pathname === '/api/wifi/scan' && method === 'GET') {
          res.setHeader('Content-Type', 'application/json');
          res.end(
            JSON.stringify([
              { ssid: 'HomeWiFi', rssi: -46, enc: true },
              { ssid: 'Studio-5G', rssi: -62, enc: true },
              { ssid: 'CoffeeGuest', rssi: -78, enc: false },
            ]),
          );
          return;
        }

        if (url.pathname === '/api/ota' && method === 'POST') {
          await readBody(req);
          res.setHeader('Content-Type', 'application/json');
          res.end(JSON.stringify({ ok: true, rebooting: true }));
          return;
        }

        if (url.pathname === '/api/weather' && method === 'POST') {
          const params = new URLSearchParams(await readBody(req));
          const city = params.get('city') || '';
          const cond = params.get('cond') || '';
          const condCode = Number(params.get('condCode') || 0) || 0;
          const temp = params.get('temp') || '';
          if ((!cond && !condCode) || !temp) {
            res.statusCode = 400;
            res.end('invalid weather');
            return;
          }
          const forecast: Array<{
            label: string;
            cond: string;
            low: string;
            high: string;
            labelSlot: number;
            condCode: number;
          }> = [];
          for (let i = 0; i < 3; i++) {
            const row = params.get(`f${i}`);
            if (!row) continue;
            const [label, fcCond, low, high, slotStr, codeStr] = row.split('|');
            if (label && fcCond && low && high) {
              forecast.push({
                label,
                cond: fcCond,
                low,
                high,
                labelSlot: Number(slotStr || 0) || 0,
                condCode: Number(codeStr || 0) || 0,
              });
            }
          }
          state.weather = `${cond} ${temp}C`;
          state.weatherData = {
            hasData: true,
            city,
            cond,
            condCode,
            temp,
            min: params.get('min') || '',
            max: params.get('max') || '',
            humi: params.get('humi') || '',
            forecast,
          };
          res.end('ok');
          return;
        }

        if (url.pathname === '/api/config' && method === 'POST') {
          const params = new URLSearchParams(url.search);
          for (const [key, value] of new URLSearchParams(await readBody(req))) params.append(key, value);
          const patch = parseConfigParams(params);
          if (!patch) {
            res.statusCode = 400;
            res.end('invalid settings');
            return;
          }
          Object.assign(state.config, patch);
          const isEnglish = state.config.locale === 'en';
          state.dateText = isEnglish ? '2026-12-20 Sun' : '2026-12-20 周日';
          state.lunarText = isEnglish ? '' : '冬月十二';
          res.end('ok');
          return;
        }

        if (url.pathname === '/api/config/reset' && method === 'POST') {
          const { locale, wifiSsid, ntpServer } = state.config;
          state.config = { ...defaultDeviceConfig, locale, wifiSsid, ntpServer };
          state.font = '';
          res.end('ok');
          return;
        }

        if (url.pathname === '/api/time' && method === 'POST') {
          await readBody(req);
          state.timeValid = true;
          state.rtcVerified = true;
          res.setHeader('Content-Type', 'application/json');
          res.end(JSON.stringify({ ok: true, rtc: true }));
          return;
        }

        next();
      });
    },
  };
}

export default defineConfig(() => {
  const espHost = process.env.ESP_HOST;

  return {
    plugins: [preact(), viteSingleFile(), ...(espHost ? [] : [mockDeviceApi()])],
    server: espHost
      ? {
          proxy: {
            '/api': {
              target: espHost,
              changeOrigin: true,
            },
          },
        }
      : undefined,
    esbuild: {
      legalComments: 'none',
    },
    build: {
      target: 'es2020',
      modulePreload: false,
      assetsInlineLimit: 100_000_000,
      cssCodeSplit: false,
      minify: 'esbuild',
      reportCompressedSize: true,
    },
  };
});

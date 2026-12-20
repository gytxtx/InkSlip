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

function mockDeviceApi(): Plugin {
  const state = {
    ip: '192.168.1.36',
    ap: false,
    bat: 82,
    sd: true,
    sdDiag: 'SDHC 16GB',
    heap: 21504,
    maxBlock: 16384,
    uptimeSec: 1842,
    fullRefreshes: 6,
    partialRefreshes: 34,
    sessionMin: 32,
    indoorTemp: '23.4C',
    indoorHumi: '48%',
    weather: '晴 18C',
    font: '/fonts/noto_16.rfnt',
    fontSize: 16,
    portrait: 0,
    fullClean: 10,
    autoSleep: 10,
    right2s: 0,
    layout: 0,
    statusBar: 1,
    kinsoku: 1,
    wordWrap: 1,
    bootPage: 0,
    rtcChip: 0,
    rightKeyPin: 0,
    batCalMv: 0,
    lang: 0,
    timeValid: true,
    utcOffsetMinutes: 480,
    rtcVerified: true,
    ssid: 'HomeWiFi',
  };

  let books = [
    { name: '山间来信.txt', path: '/books/山间来信.txt', size: 245760, sd: true },
    { name: '瓦尔登湖.txt', path: '/books/瓦尔登湖.txt', size: 512000, sd: true },
    { name: '海底两万里.txt', path: '/books/海底两万里.txt', size: 688128, sd: true },
    { name: '小王子.txt', path: '/小王子.txt', size: 86016, sd: false },
  ];

  const fonts = [
    { name: 'noto_16.rfnt', path: '/fonts/noto_16.rfnt', size: 524288 },
    { name: 'noto_18.rfnt', path: '/fonts/noto_18.rfnt', size: 642048 },
    { name: 'song_16.rfnt', path: '/fonts/song_16.rfnt', size: 498112 },
  ];

  return {
    name: 'mock-esp8266-api',
    configureServer(server) {
      server.middlewares.use(async (req, res, next) => {
        if (!req.url?.startsWith('/api/')) return next();

        const method = req.method || 'GET';
        if (method !== 'GET' && req.headers['x-reader'] !== '1') {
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

        if (process.env.MOCK_AUTH === '1' && req.headers['x-reader-token'] !== mockToken) {
          res.statusCode = 401;
          res.setHeader('Content-Type', 'application/json');
          res.end(JSON.stringify({ error: 'pin_required' }));
          return;
        }

        if (url.pathname === '/api/status' && method === 'GET') {
          res.setHeader('Content-Type', 'application/json');
          res.end(JSON.stringify(state));
          return;
        }

        if (url.pathname === '/api/books' && method === 'GET') {
          res.setHeader('Content-Type', 'application/json');
          res.end(JSON.stringify(books));
          return;
        }

        if (url.pathname === '/api/fonts' && method === 'GET') {
          res.setHeader('Content-Type', 'application/json');
          res.end(JSON.stringify(fonts));
          return;
        }

        if (url.pathname === '/api/font' && method === 'POST') {
          const path = url.searchParams.get('path') || '';
          if (!fonts.some((f) => f.path === path)) {
            res.statusCode = 404;
            res.end('font not found');
            return;
          }
          state.font = path;
          res.end('ok');
          return;
        }

        if (url.pathname === '/api/book' && method === 'DELETE') {
          const path = url.searchParams.get('path') || '';
          const sd = url.searchParams.get('sd') === '1';
          const before = books.length;
          books = books.filter((b) => !(b.path === path && b.sd === sd));
          res.statusCode = books.length < before ? 200 : 500;
          res.end(books.length < before ? 'ok' : 'fail');
          return;
        }

        if (url.pathname === '/api/upload' && method === 'POST') {
          const raw = await readBody(req);
          const match = raw.match(/filename="([^"]+)"/);
          const name = match ? match[1] : `book_${Date.now()}.txt`;
          const path = state.sd ? `/books/${name}` : `/${name}`;
          if (books.some((b) => b.path === path)) {
            res.statusCode = 409;
            res.end('already exists');
            return;
          }
          books.unshift({ name, path, size: Math.max(1024, raw.length), sd: state.sd });
          res.end('ok');
          return;
        }

        if (url.pathname === '/api/weather' && method === 'POST') {
          const params = new URLSearchParams(await readBody(req));
          const cond = params.get('cond') || '';
          const temp = params.get('temp') || '';
          if (!cond || !temp) {
            res.statusCode = 400;
            res.end('invalid weather');
            return;
          }
          state.weather = `${cond} ${temp}C`;
          res.end('ok');
          return;
        }

        if (url.pathname === '/api/config' && method === 'POST') {
          const params = new URLSearchParams(await readBody(req));
          const numKeys = [
            'utcOffsetMinutes', 'fontSize', 'portrait', 'fullClean', 'autoSleep',
            'right2s', 'layout', 'statusBar', 'kinsoku', 'wordWrap', 'bootPage',
            'rtcChip', 'rightKeyPin', 'batCalMv', 'lang',
          ] as const;
          for (const k of numKeys) {
            if (params.has(k)) {
              const v = Number(params.get(k));
              if (!Number.isNaN(v)) (state as Record<string, unknown>)[k] = v;
            }
          }
          if (params.has('ssid')) state.ssid = params.get('ssid') || '';
          res.end('ok');
          return;
        }

        if (url.pathname === '/api/config/reset' && method === 'POST') {
          Object.assign(state, {
            fontSize: 16,
            portrait: 0,
            fullClean: 10,
            autoSleep: 10,
            right2s: 0,
            layout: 0,
            statusBar: 1,
            kinsoku: 1,
            wordWrap: 1,
            bootPage: 0,
            rtcChip: 0,
            rightKeyPin: 0,
            batCalMv: 0,
          });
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
    plugins: [
      preact(),
      viteSingleFile(),
      ...(espHost ? [] : [mockDeviceApi()]),
    ],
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
    build: {
      target: 'es2020',
      assetsInlineLimit: 100_000_000,
      cssCodeSplit: false,
      minify: 'esbuild',
      reportCompressedSize: true,
    },
  };
});

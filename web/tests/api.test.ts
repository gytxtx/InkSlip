import assert from 'node:assert/strict';
import test from 'node:test';
import {
  ApiError,
  authenticate,
  clearAuthToken,
  enqueue,
  getAuthToken,
  getSystemInfo,
  onUnauthorized,
  patchConfig,
  setActiveFont,
  setAuthToken,
} from '../src/api';

test('enqueue serializes concurrent tasks and recovers after failure', async () => {
  const events: string[] = [];
  const p1 = enqueue(async () => {
    events.push('1:start');
    await new Promise((r) => setTimeout(r, 25));
    events.push('1:end');
    return 'one';
  });
  const p2 = enqueue(async () => {
    events.push('2:start');
    throw new Error('boom');
  });
  const p3 = enqueue(async () => {
    events.push('3:start');
    return 'three';
  });

  assert.equal(await p1, 'one');
  await assert.rejects(p2, /boom/);
  assert.equal(await p3, 'three');
  assert.deepEqual(events, ['1:start', '1:end', '2:start', '3:start']);
});

test('api attaches X-Reader on non-GET and X-Reader-Token on authenticated endpoints', async () => {
  const calls: { url: string; method?: string; headers: Record<string, string>; body?: string }[] = [];
  const origFetch = globalThis.fetch;

  globalThis.fetch = (async (input: RequestInfo | URL, init?: RequestInit) => {
    calls.push({
      url: String(input),
      method: init?.method,
      headers: (init?.headers as Record<string, string>) ?? {},
      body: typeof init?.body === 'string' ? init.body : undefined,
    });
    if (String(input) === '/api/auth') {
      return new Response(JSON.stringify({ token: 'tok-123' }), { status: 200 });
    }
    return new Response(JSON.stringify({ ok: true }), { status: 200 });
  }) as typeof fetch;

  try {
    clearAuthToken();
    await authenticate('012345');
    assert.equal(getAuthToken(), 'tok-123');
    assert.equal(calls[0].headers['X-Reader'], '1');
    assert.equal(calls[0].headers['X-Reader-Token'], undefined);

    await getSystemInfo();
    assert.equal(calls[1].headers['X-Reader'], undefined);
    assert.equal(calls[1].headers['X-Reader-Token'], 'tok-123');

    await patchConfig({ invertDisplayEnabled: true });
    assert.equal(calls[2].method, 'PATCH');
    assert.equal(calls[2].headers['X-Reader'], '1');
    assert.equal(calls[2].headers['X-Reader-Token'], 'tok-123');

    await setActiveFont('/fonts/ui.rfnt', 'ui');
    assert.equal(calls[3].url, '/api/fonts/active');
    assert.equal(calls[3].method, 'PUT');
    assert.equal(calls[3].headers['X-Reader'], '1');
    assert.equal(calls[3].headers['X-Reader-Token'], 'tok-123');
    assert.deepEqual(JSON.parse(calls[3].body ?? '{}'), {
      path: '/fonts/ui.rfnt',
      target: 'ui',
    });
  } finally {
    globalThis.fetch = origFetch;
    clearAuthToken();
  }
});

test('401 clears token and triggers unauthorized handler; 429 exposes retryAfterMs', async () => {
  const origFetch = globalThis.fetch;
  let unauthorizedCalls = 0;
  onUnauthorized(() => {
    unauthorizedCalls += 1;
  });

  try {
    setAuthToken('live-token');
    globalThis.fetch = (async () =>
      new Response(JSON.stringify({ error: 'unauthorized' }), { status: 401 })) as typeof fetch;

    await assert.rejects(getSystemInfo(), (err: unknown) => {
      assert(err instanceof ApiError);
      assert.equal(err.status, 401);
      return true;
    });
    assert.equal(getAuthToken(), '');
    assert.equal(unauthorizedCalls, 1);

    globalThis.fetch = (async () =>
      new Response(JSON.stringify({ error: 'rate_limited', retryAfterMs: 4500 }), {
        status: 429,
      })) as typeof fetch;

    await assert.rejects(authenticate('999999'), (err: unknown) => {
      assert(err instanceof ApiError);
      assert.equal(err.status, 429);
      assert.equal(err.retryAfterMs, 4500);
      return true;
    });
  } finally {
    globalThis.fetch = origFetch;
    onUnauthorized(null);
    clearAuthToken();
  }
});

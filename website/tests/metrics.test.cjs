const test = require('node:test');
const assert = require('node:assert/strict');
const handler = require('../api/metrics.js');

function response() {
  return {
    headers: {}, code: 0, body: null,
    setHeader(key, value) { this.headers[key] = value; },
    status(code) { this.code = code; return this; },
    json(body) { this.body = body; return this; }
  };
}

test('returns published app downloads and aggregate traffic without exposing credentials', async () => {
  const previousFetch = global.fetch;
  const previousToken = process.env.VERCEL_ANALYTICS_TOKEN;
  process.env.VERCEL_ANALYTICS_TOKEN = 'test-secret';
  global.fetch = async (url, options) => {
    if (url.startsWith('https://api.github.com/')) return { ok: true, json: async () => [
      { draft: false, assets: [{ name: 'setup.exe', download_count: 7 }, { name: 'plugin.zip', download_count: 3 }, { name: 'notes.txt', download_count: 5 }] },
      { draft: true, assets: [{ name: 'draft.exe', download_count: 100 }] }
    ] };
    assert.equal(options.headers.Authorization, 'Bearer test-secret');
    return { ok: true, json: async () => ({ data: { visitors: 12, pageviews: 19 } }) };
  };
  try {
    const res = response();
    await handler({ method: 'GET' }, res);
    assert.equal(res.code, 200);
    assert.deepEqual(res.body, { downloads: 10, visitors: 12, views: 19 });
    assert.ok(!JSON.stringify(res.body).includes('test-secret'));
  } finally {
    global.fetch = previousFetch;
    if (previousToken === undefined) delete process.env.VERCEL_ANALYTICS_TOKEN;
    else process.env.VERCEL_ANALYTICS_TOKEN = previousToken;
  }
});

test('hides unavailable data', async () => {
  const previousFetch = global.fetch;
  const previousToken = process.env.VERCEL_ANALYTICS_TOKEN;
  delete process.env.VERCEL_ANALYTICS_TOKEN;
  global.fetch = async () => { throw new Error('offline'); };
  try {
    const res = response();
    await handler({ method: 'GET' }, res);
    assert.equal(res.code, 503);
    assert.deepEqual(res.body, { downloads: null, visitors: null, views: null });
  } finally {
    global.fetch = previousFetch;
    if (previousToken === undefined) delete process.env.VERCEL_ANALYTICS_TOKEN;
    else process.env.VERCEL_ANALYTICS_TOKEN = previousToken;
  }
});

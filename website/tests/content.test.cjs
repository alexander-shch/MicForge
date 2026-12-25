const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const root = path.join(__dirname, '..');
const html = fs.readFileSync(path.join(root, 'index.html'), 'utf8');
const js = fs.readFileSync(path.join(root, 'app.js'), 'utf8');

test('all local image references and module tabs have matching assets', () => {
  for (const [, file] of html.matchAll(/(?:src|href)="(assets\/[^"#]+)"/g)) {
    assert.ok(fs.existsSync(path.join(root, file)), file);
  }
  const moduleSource = js.slice(0, js.indexOf('\n\nconst tabs'));
  const modules = vm.runInNewContext(`${moduleSource}\nmodules`);
  const keys = [...html.matchAll(/data-module="([^"]+)"/g)].map(match => match[1]);
  assert.deepEqual([...keys].sort(), Object.keys(modules).sort());
  for (const key of keys) {
    assert.ok(fs.existsSync(path.join(root, 'assets', `${key}.png`)), key);
    assert.ok(modules[key].alt && modules[key].description, key);
  }
});

test('Superstar documents the effects and links to its section', () => {
  assert.match(html, /href="#superstar"/);
  assert.match(html, /id="superstar"/);
  for (const effect of ['Pitch Correction', 'Voice FX', 'Reverb']) assert.ok(html.includes(effect), effect);
});

test('product captures have the expected dimensions', () => {
  const heights = { standalone: 640, superstar: 660, gate: 560, denoise: 560, eq: 560, compressor: 560, 'de-esser': 560, limiter: 560 };
  for (const [name, height] of Object.entries(heights)) {
    const png = fs.readFileSync(path.join(root, 'assets', `${name}.png`));
    assert.equal(png.subarray(0, 8).toString('hex'), '89504e470d0a1a0a', name);
    assert.equal(png.readUInt32BE(16), 880, name);
    assert.equal(png.readUInt32BE(20), height, name);
  }
});

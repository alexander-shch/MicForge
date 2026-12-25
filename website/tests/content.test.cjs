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
  const moduleSource = js.slice(0, js.indexOf('const tabs ='));
  const modules = vm.runInNewContext(`${moduleSource}\nmodules`);
  const keys = [...html.matchAll(/data-module="([^"]+)"/g)].map(match => match[1]);
  assert.deepEqual([...keys].sort(), Object.keys(modules).sort());
  for (const key of keys) {
    assert.ok(fs.existsSync(path.join(root, 'assets', `${key}.png`)), key);
    assert.ok(modules[key].title && modules[key].description, key);
  }
  const source = fs.readFileSync(path.join(root, '..', 'Source', 'ModuleOrder.h'), 'utf8');
  const names = source.match(/moduleNames\s*\{([\s\S]*?)\};/)[1];
  const appNames = [...names.matchAll(/"([^"]+)"/g)].map(match => match[1]);
  assert.deepEqual(Object.values(modules).map(module => module.title).sort(), appNames.sort());
});

test('Superstar documents the effects and links to its section', () => {
  assert.match(html, /href="#superstar"/);
  assert.match(html, /id="superstar"/);
  for (const effect of ['Pitch Correction', 'Voice FX', 'Reverb']) assert.ok(html.includes(effect), effect);
});

test('every processor tab opens its own capture and supports keyboard navigation', () => {
  const tabs = [...html.matchAll(/id="(tab-[^"]+)"[^>]*data-module="([^"]+)"/g)].map(([, id, key]) => ({
    id, dataset: { module: key }, attrs: {}, events: {},
    setAttribute(name, value) { this.attrs[name] = value; },
    addEventListener(name, fn) { this.events[name] = fn; },
    focus() { this.focused = true; }
  }));
  const elements = Object.fromEntries(['#chain-panel', '#module-number', '#module-title', '#module-description',
    '#module-context', '#module-image'].map(key => [key, { setAttribute(name, value) { this[name] = value; } }]));
  elements['#module-image'].parentElement = { classList: { toggle(name, value) { this[name] = value; } } };
  const document = { querySelectorAll: () => tabs, querySelector: key => elements[key] };
  vm.runInNewContext(js.slice(0, js.indexOf('const mobile =')), { document });
  for (const tab of tabs) {
    tab.events.click();
    assert.equal(elements['#module-image'].src, `assets/${tab.dataset.module}.png`);
    assert.equal(elements['#chain-panel']['aria-labelledby'], tab.id);
    assert.equal(tabs.filter(item => item.attrs['aria-selected'] === 'true').length, 1);
  }
  let prevented = false;
  tabs.at(-1).events.keydown({ key: 'Home', preventDefault() { prevented = true; } });
  assert.ok(prevented && tabs[0].focused);
  tabs[0].events.keydown({ key: 'ArrowUp', preventDefault() {} });
  assert.ok(tabs.at(-1).focused);
});

test('product captures have the expected dimensions', () => {
  const heights = { standalone: 640, superstar: 660, gate: 560, denoise: 560, plosive: 560, 'de-click': 560,
    eq: 560, 'dynamic-eq': 560, compressor: 560, 'de-esser': 560, 'gain-rider': 560, clarity: 560,
    'room-echo': 560, pitch: 500, 'voice-fx': 500, reverb: 500, limiter: 560 };
  for (const [name, height] of Object.entries(heights)) {
    const png = fs.readFileSync(path.join(root, 'assets', `${name}.png`));
    assert.equal(png.subarray(0, 8).toString('hex'), '89504e470d0a1a0a', name);
    assert.equal(png.readUInt32BE(16), ['pitch', 'voice-fx', 'reverb'].includes(name) ? 500 : 880, name);
    assert.equal(png.readUInt32BE(20), height, name);
  }
});

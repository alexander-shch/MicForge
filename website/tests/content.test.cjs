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
  const chain = html.slice(html.indexOf('id="features"'), html.indexOf('id="superstar"'));
  const superstar = html.slice(html.indexOf('id="superstar"'), html.indexOf('id="how-it-works"'));
  for (const key of ['pitch', 'voice-fx', 'reverb']) {
    assert.doesNotMatch(chain, new RegExp(`data-module="${key}"`));
    assert.match(superstar, new RegExp(`aria-controls="effect-panel"[^>]*data-module="${key}"`));
  }
  assert.match(chain, /data-module="limiter"/);
  assert.doesNotMatch(superstar, /data-module="limiter"/);
});

test('every processor tab opens its own capture and supports keyboard navigation', () => {
  const tabs = [...html.matchAll(/id="(tab-[^"]+)" aria-controls="([^"]+)"[^>]*data-module="([^"]+)"/g)].map(([, id, controls, key]) => ({
    id, dataset: { module: key }, attrs: { 'aria-controls': controls }, events: {},
    getAttribute(name) { return this.attrs[name]; },
    setAttribute(name, value) { this.attrs[name] = value; },
    addEventListener(name, fn) { this.events[name] = fn; },
    focus() { this.focused = true; }
  }));
  const elements = Object.fromEntries(['#chain-panel', '#mobile-module', '#module-number', '#module-title', '#module-description',
    '#module-context', '#module-image', '#effect-panel', '#effect-title', '#effect-description', '#effect-image']
    .map(key => [key, { setAttribute(name, value) { this[name] = value; } }]));
  const document = { querySelectorAll: () => tabs, querySelector: key => elements[key] };
  vm.runInNewContext(`const mobile = { matches: false };\n${js.slice(0, js.indexOf('const mobile ='))}`, { document });
  for (const tab of tabs) {
    const controls = tab.getAttribute('aria-controls');
    const group = tabs.filter(item => item.getAttribute('aria-controls') === controls);
    const otherSelection = tabs.filter(item => !group.includes(item)).map(item => item.attrs['aria-selected']);
    tab.events.click();
    const effect = controls === 'effect-panel';
    assert.equal(elements[effect ? '#effect-image' : '#module-image'].src, `assets/${tab.dataset.module}.png`);
    assert.equal(elements[`#${controls}`]['aria-labelledby'], tab.id);
    assert.equal(group.filter(item => item.attrs['aria-selected'] === 'true').length, 1);
    assert.deepEqual(tabs.filter(item => !group.includes(item)).map(item => item.attrs['aria-selected']), otherSelection);
  }
  let prevented = false;
  tabs.at(-1).events.keydown({ key: 'Home', preventDefault() { prevented = true; } });
  const effects = tabs.filter(tab => tab.getAttribute('aria-controls') === 'effect-panel');
  assert.ok(prevented && effects[0].focused);
  effects[0].events.keydown({ key: 'ArrowLeft', preventDefault() {} });
  assert.ok(effects.at(-1).focused);
  const chain = tabs.filter(tab => tab.getAttribute('aria-controls') === 'chain-panel');
  chain[0].events.keydown({ key: 'ArrowUp', preventDefault() {} });
  assert.ok(chain.at(-1).focused);
});

test('mobile processor picker covers the processing chain in groups', () => {
  const picker = html.match(/<select id="mobile-module"[^>]*>([\s\S]*?)<\/select>/)[1];
  const options = [...picker.matchAll(/<option value="([^"]+)"/g)].map(([, key]) => key);
  const chain = [...html.matchAll(/aria-controls="chain-panel"[^>]*data-module="([^"]+)"/g)].map(([, key]) => key);
  assert.deepEqual(options.sort(), chain.sort());
  assert.equal((picker.match(/<optgroup /g) || []).length, 4);
});

test('product captures have the expected dimensions', () => {
  const heights = { standalone: 700, superstar: 660, gate: 560, denoise: 560, plosive: 560, 'de-click': 560,
    eq: 560, 'dynamic-eq': 560, compressor: 560, 'de-esser': 560, 'gain-rider': 560, clarity: 560,
    'room-echo': 560, pitch: 500, 'voice-fx': 500, reverb: 500, limiter: 560 };
  for (const [name, height] of Object.entries(heights)) {
    const png = fs.readFileSync(path.join(root, 'assets', `${name}.png`));
    assert.equal(png.subarray(0, 8).toString('hex'), '89504e470d0a1a0a', name);
    assert.equal(png.readUInt32BE(16), ['pitch', 'voice-fx', 'reverb'].includes(name) ? 500 : 880, name);
    assert.equal(png.readUInt32BE(20), height, name);
  }
});

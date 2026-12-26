const modules = {
  gate: { number: '01', title: 'Gate', description: 'Control sound between phrases with threshold, hold, release and lookahead settings.' },
  denoise: { number: '02', title: 'Denoise', description: 'Reduce steady background noise automatically. A calibration profile can improve consistency.' },
  plosive: { number: '03', title: 'Plosive Filter', description: 'Reduce low-frequency bursts from P and B sounds. Adjust the amount to protect low notes.', optional: true },
  'de-click': { number: '04', title: 'De-Click', description: 'Suppress isolated sample spikes with adjustable sensitivity.', optional: true },
  eq: { number: '05', title: 'EQ', description: 'Shape the frequency balance with editable filter points and clearly labeled frequency zones.' },
  'dynamic-eq': { number: '06', title: 'Dynamic EQ', description: 'Reduce a frequency range when its level crosses the threshold.', optional: true },
  compressor: { number: '07', title: 'Compressor', description: 'Manage dynamic range and compare the input, compressed signal and final output.' },
  'de-esser': { number: '08', title: 'De-Esser', description: 'Tame harsh sibilance with adjustable frequency, threshold and maximum reduction.' },
  'gain-rider': { number: '09', title: 'Gain Rider', description: 'Adjust speech level toward a target while limiting gain and avoiding quiet background noise.', optional: true },
  clarity: { number: '10', title: 'Clarity', description: 'Add a gentle presence boost for speech intelligibility.', optional: true },
  'room-echo': { number: '11', title: 'Room Echo Reduction', description: 'Attenuate decaying room tails with a light, adjustable reduction.', optional: true },
  pitch: { title: 'Pitch Correction', description: 'Correct monophonic singing toward a selected key and scale. Adjust the correction strength.', effect: true },
  'voice-fx': { title: 'Voice FX', description: 'Blend Radio, Telephone, Robot or Cinematic character effects with the original voice.', effect: true },
  reverb: { title: 'Reverb', description: 'Add a short room sound with adjustable size and dry/wet mix.', effect: true },
  limiter: { number: '12', title: 'Limiter', description: 'Set an output ceiling to keep peaks under control at the end of the chain.' }
};

const tabs = [...document.querySelectorAll('[data-module]')];
function selectModule(tab, group, focus = false) {
  const key = tab.dataset.module;
  const module = modules[key];
  const isEffect = Boolean(module.effect);
  for (const item of group) {
    const active = item === tab;
    item.setAttribute('aria-selected', String(active));
    item.tabIndex = active ? 0 : -1;
  }
  document.querySelector(isEffect ? '#effect-panel' : '#chain-panel').setAttribute('aria-labelledby',
    !isEffect && mobile.matches ? 'mobile-module-label' : tab.id);
  document.querySelector(isEffect ? '#effect-title' : '#module-title').textContent = module.title;
  document.querySelector(isEffect ? '#effect-description' : '#module-description').textContent = module.description;
  if (!isEffect) {
    document.querySelector('#mobile-module').value = key;
    document.querySelector('#module-number').textContent = module.number;
    document.querySelector('#module-context').textContent = module.optional
      ? 'Shown after adding it to the processing chain with +.' : 'Shown in the default processing chain.';
  }
  const image = document.querySelector(isEffect ? '#effect-image' : '#module-image');
  image.src = `assets/${key}.png`;
  image.alt = `TurdPolish ${module.title} controls`;
  image.width = module.effect ? 500 : 880;
  image.height = module.effect ? 500 : 560;
  if (focus) tab.focus();
}
for (const tab of tabs) {
  const group = tabs.filter(item => item.getAttribute('aria-controls') === tab.getAttribute('aria-controls'));
  tab.addEventListener('click', () => selectModule(tab, group));
  tab.addEventListener('keydown', event => {
    const index = group.indexOf(tab);
    const directions = { ArrowRight: 1, ArrowDown: 1, ArrowLeft: -1, ArrowUp: -1 };
    let next;
    if (event.key in directions) next = (index + directions[event.key] + group.length) % group.length;
    else if (event.key === 'Home') next = 0;
    else if (event.key === 'End') next = group.length - 1;
    else return;
    event.preventDefault();
    selectModule(group[next], group, true);
  });
}

const mobile = window.matchMedia('(max-width: 700px)');
const tabList = document.querySelector('.chain-tabs');
function updateOrientation() {
  tabList.setAttribute('aria-orientation', 'vertical');
  document.querySelector('#chain-panel').setAttribute('role', mobile.matches ? 'region' : 'tabpanel');
  const selected = tabs.find(tab => tab.getAttribute('aria-controls') === 'chain-panel' && tab.getAttribute('aria-selected') === 'true');
  if (selected) document.querySelector('#chain-panel').setAttribute('aria-labelledby', mobile.matches ? 'mobile-module-label' : selected.id);
}
document.querySelector('#mobile-module').addEventListener('change', event => {
  const tab = tabs.find(item => item.dataset.module === event.target.value && item.getAttribute('aria-controls') === 'chain-panel');
  if (tab) selectModule(tab, tabs.filter(item => item.getAttribute('aria-controls') === 'chain-panel'));
});
mobile.addEventListener('change', updateOrientation);
updateOrientation();

const menuButton = document.querySelector('.menu-toggle');
const navigation = document.querySelector('#navigation');
function closeMenu() {
  navigation.classList.remove('open');
  menuButton.setAttribute('aria-expanded', 'false');
  menuButton.setAttribute('aria-label', 'Open navigation');
}
menuButton.addEventListener('click', () => {
  if (navigation.classList.contains('open')) closeMenu();
  else {
    navigation.classList.add('open');
    menuButton.setAttribute('aria-expanded', 'true');
    menuButton.setAttribute('aria-label', 'Close navigation');
  }
});
navigation.addEventListener('click', event => { if (event.target.closest('a')) closeMenu(); });
document.addEventListener('keydown', event => {
  if (event.key === 'Escape' && navigation.classList.contains('open')) { closeMenu(); menuButton.focus(); }
});
mobile.addEventListener('change', closeMenu);

async function showProjectMetrics() {
  try {
    const response = await fetch('/api/metrics');
    if (!response.ok) return;
    const data = await response.json();
    if (Number.isSafeInteger(data.downloads) && data.downloads >= 0) {
      const count = data.downloads.toLocaleString();
      for (const label of document.querySelectorAll('.download-count')) {
        label.textContent = `Join the community · ${count} ${data.downloads === 1 ? 'download' : 'downloads'}`;
        label.hidden = false;
      }
    }
    if (Number.isSafeInteger(data.visitors) && data.visitors >= 0) {
      const count = data.visitors.toLocaleString();
      document.querySelector('#hero-visitors-value').textContent = `${count} ${data.visitors === 1 ? 'visitor' : 'visitors'} · last 30 days`;
      document.querySelector('.hero-visitors').hidden = false;
    }
  } catch {
    // Keep unavailable metrics hidden rather than displaying a fabricated count.
  }
}
showProjectMetrics();

async function setReleaseLinks() {
  try {
    const response = await fetch('/api/releases');
    if (!response.ok) return;
    const downloads = await response.json();
    const keys = ['installer', 'vst3'];
    for (const key of keys) {
      if (typeof downloads[key] !== 'string') continue;
      for (const link of document.querySelectorAll(`[data-release="${key}"]`)) link.href = downloads[key];
    }
    if (keys.every(key => typeof downloads[key] === 'string'))
      document.querySelector('#download-hint').textContent = 'Direct downloads from the latest GitHub release.';
  } catch {
    // Keep the release-page links available when release information is offline.
  }
}
setReleaseLinks();

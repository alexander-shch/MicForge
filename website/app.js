const modules = {
  gate: { number: '01', title: 'Gate', description: 'Control sound between phrases with threshold, hold, release and lookahead settings.', alt: 'TurdPolish gate controls' },
  denoise: { number: '02', title: 'Denoise', description: 'Reduce steady background noise automatically. A calibration profile can improve consistency.', alt: 'TurdPolish denoise amount control' },
  eq: { number: '03', title: 'Visual EQ', description: 'Shape the frequency balance with editable filter points and clearly labeled frequency zones.', alt: 'TurdPolish visual EQ controls' },
  compressor: { number: '04', title: 'Compressor', description: 'Manage dynamic range and compare the input, compressed signal and final output.', alt: 'TurdPolish compressor controls and response graph' },
  'de-esser': { number: '05', title: 'De-esser', description: 'Tame harsh sibilance with adjustable frequency, threshold and maximum reduction.', alt: 'TurdPolish de-esser controls' },
  limiter: { number: '06', title: 'Limiter', description: 'Set an output ceiling to keep peaks under control at the end of the chain.', alt: 'TurdPolish limiter ceiling control' }
};

const tabs = [...document.querySelectorAll('[data-module]')];
const panel = document.querySelector('#chain-panel');
function selectModule(tab, focus = false) {
  const key = tab.dataset.module;
  const module = modules[key];
  for (const item of tabs) {
    const active = item === tab;
    item.setAttribute('aria-selected', String(active));
    item.tabIndex = active ? 0 : -1;
  }
  panel.setAttribute('aria-labelledby', tab.id);
  document.querySelector('#module-number').textContent = module.number;
  document.querySelector('#module-title').textContent = module.title;
  document.querySelector('#module-description').textContent = module.description;
  const image = document.querySelector('#module-image');
  image.src = `assets/${key}.png`;
  image.alt = module.alt;
  if (focus) tab.focus();
}
for (const tab of tabs) {
  tab.addEventListener('click', () => selectModule(tab));
  tab.addEventListener('keydown', event => {
    const index = tabs.indexOf(tab);
    const directions = { ArrowRight: 1, ArrowDown: 1, ArrowLeft: -1, ArrowUp: -1 };
    let next;
    if (event.key in directions) next = (index + directions[event.key] + tabs.length) % tabs.length;
    else if (event.key === 'Home') next = 0;
    else if (event.key === 'End') next = tabs.length - 1;
    else return;
    event.preventDefault();
    selectModule(tabs[next], true);
  });
}

const mobile = window.matchMedia('(max-width: 700px)');
const tabList = document.querySelector('.chain-tabs');
function updateOrientation() { tabList.setAttribute('aria-orientation', mobile.matches ? 'horizontal' : 'vertical'); }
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

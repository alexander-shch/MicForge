const latestUrl = 'https://api.github.com/repos/alexander-shch/TurdPolish/releases/latest';
const assetRoot = 'https://github.com/alexander-shch/TurdPolish/releases/download/';

function selectDownloads(release) {
  if (!release || release.draft || release.prerelease || !Array.isArray(release.assets)) return null;
  const downloads = {};
  for (const asset of release.assets) {
    if (!asset || typeof asset.name !== 'string' || typeof asset.browser_download_url !== 'string') continue;
    const match = /^TurdPolish-\d+\.\d+\.\d+(?:-[0-9A-Za-z.-]+)?-Windows-x64-(Setup\.exe|VST3\.zip)$/.exec(asset.name);
    if (!match || !asset.browser_download_url.startsWith(assetRoot)) continue;
    try {
      const url = new URL(asset.browser_download_url);
      const parts = url.pathname.split('/');
      if (url.search || url.hash || parts.length !== 7 || decodeURIComponent(parts.at(-1)) !== asset.name) continue;
      downloads[match[1] === 'Setup.exe' ? 'installer' : 'vst3'] = url.href;
    } catch { /* Ignore malformed asset URLs. */ }
  }
  return Object.keys(downloads).length ? downloads : null;
}

module.exports = async function handler(req, res) {
  if (req.method !== 'GET' && req.method !== 'HEAD') {
    res.setHeader('Allow', 'GET, HEAD');
    return res.status(405).json({ error: 'Method not allowed' });
  }
  try {
    const response = await fetch(latestUrl, {
      headers: { Accept: 'application/vnd.github+json', 'User-Agent': 'TurdPolish-Website' },
      signal: AbortSignal.timeout(8000)
    });
    if (!response.ok) throw new Error('Release unavailable');
    const downloads = selectDownloads(await response.json());
    if (!downloads) throw new Error('No matching downloads');
    res.setHeader('Cache-Control', 'no-store');
    res.setHeader('Vercel-CDN-Cache-Control', 'public, s-maxage=300, stale-while-revalidate=600');
    return res.status(200).json(downloads);
  } catch {
    res.setHeader('Cache-Control', 'no-store');
    return res.status(503).json({ error: 'Release information unavailable' });
  }
};

module.exports.selectDownloads = selectDownloads;

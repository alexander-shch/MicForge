const PROJECT_ID = 'prj_ZP59ZyLELwIMQnMOIgQU4c8edP7u';
const TEAM_ID = 'team_77c6VHZuSY3pkuvoja6ifUsW';
const RELEASES_URL = 'https://api.github.com/repos/alexander-shch/TurdPolish/releases';
const APP_FILE = /\.(exe|msi|zip|dmg|pkg|appimage|deb|rpm|tar\.gz)$/i;

async function releaseDownloads() {
  let total = 0;
  for (let page = 1; page <= 20; page++) {
    const response = await fetch(`${RELEASES_URL}?per_page=100&page=${page}`, {
      headers: { Accept: 'application/vnd.github+json', 'User-Agent': 'TurdPolish-Metrics' },
      signal: AbortSignal.timeout(8000)
    });
    if (!response.ok) throw new Error('Release data unavailable');
    const releases = await response.json();
    if (!Array.isArray(releases)) throw new Error('Invalid release data');
    for (const release of releases) {
      if (release.draft) continue;
      for (const asset of release.assets || []) {
        if (APP_FILE.test(asset.name) && Number.isSafeInteger(asset.download_count) && asset.download_count >= 0) {
          total += asset.download_count;
        }
      }
    }
    if (releases.length < 100) return total;
  }
  throw new Error('Release list exceeds report limit');
}

async function siteTraffic() {
  const token = process.env.VERCEL_ANALYTICS_TOKEN;
  if (!token) return null;
  const until = new Date();
  const since = new Date(until.getTime() - 30 * 24 * 60 * 60 * 1000);
  const query = new URLSearchParams({ projectId: PROJECT_ID, teamId: TEAM_ID, since: since.toISOString(), until: until.toISOString() });
  const response = await fetch(`https://api.vercel.com/v1/query/web-analytics/visits/count?${query}`, {
    headers: { Authorization: `Bearer ${token}` }, signal: AbortSignal.timeout(8000)
  });
  if (!response.ok) throw new Error('Traffic data unavailable');
  const result = await response.json();
  return { visitors: result.data?.visitors, views: result.data?.pageviews };
}

module.exports = async function handler(req, res) {
  if (req.method !== 'GET' && req.method !== 'HEAD') {
    res.setHeader('Allow', 'GET, HEAD');
    return res.status(405).json({ error: 'Method not allowed' });
  }
  const [downloads, traffic] = await Promise.allSettled([releaseDownloads(), siteTraffic()]);
  const data = {
    downloads: downloads.status === 'fulfilled' ? downloads.value : null,
    visitors: traffic.status === 'fulfilled' ? traffic.value?.visitors ?? null : null,
    views: traffic.status === 'fulfilled' ? traffic.value?.views ?? null : null
  };
  const available = Object.values(data).some(value => Number.isSafeInteger(value) && value >= 0);
  res.setHeader('Cache-Control', 'no-store');
  if (available) res.setHeader('Vercel-CDN-Cache-Control', 'public, s-maxage=300, stale-while-revalidate=600');
  return res.status(available ? 200 : 503).json(data);
};

# TurdPolish website

This is a static product site. Open `index.html` directly or serve this directory with any local HTTP server. The site has no build step or runtime dependencies.

## Deploy to Vercel

Create a separate Vercel project with the **Other** framework preset. Set the root directory to `website` if importing the TurdPolish repository. Leave the build command empty and serve the root directory. For a CLI deployment, run `vercel` from this directory, then `vercel --prod` when ready to publish.

The website uses a flat SVG mark in `assets/dial-mark.svg`. On Windows, run `tools/update-website-screenshots.ps1` from the repository after changing the interface. It rebuilds and runs the UI test, then copies the current captures into `assets/`. Processing captures show the default chain or the selected optional processor after adding it. Superstar effects show their separate control panels. The console capture uses synthetic test audio. The download API resolves the installer and VST3 ZIP from the latest published GitHub release. When release information is unavailable, the links lead to the release page.

## Public project metrics

Web Analytics must be enabled in the Vercel project. The HTML tracking script records production visits after deployment.

`/api/metrics` sums download counts for attached application files on published GitHub releases. These are file downloads, including repeat downloads and different files from the same person.

To show the last 30 days of visitors and page views, create a Vercel access token scoped as narrowly as possible to the owning team. Add it to the project's Production environment variables as `VERCEL_ANALYTICS_TOKEN`, then redeploy. Keep the token secret and never put it in client-side code. The function publishes only aggregate counts. Without the token, traffic metrics remain hidden.

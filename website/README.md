# TurdPolish website

This is a static product site. Open `index.html` directly or serve this directory with any local HTTP server. The site has no build step or runtime dependencies.

## Deploy to Vercel

Create a separate Vercel project with the **Other** framework preset. Set the root directory to `website` if importing the TurdPolish repository. Leave the build command empty and serve the root directory. For a CLI deployment, run `vercel` from this directory, then `vercel --prod` when ready to publish.

The website uses a flat SVG mark in `assets/dial-mark.svg`. Product screenshots come from the repository. Update `assets/` when the product interface changes. Download links point to the GitHub Releases page.

## Public project metrics

Web Analytics must be enabled in the Vercel project. The HTML tracking script records production visits after deployment.

`/api/metrics` sums download counts for attached application files on published GitHub releases. These are file downloads, including repeat downloads and different files from the same person.

To show the last 30 days of visitors and page views, create a Vercel access token scoped as narrowly as possible to the owning team. Add it to the project's Production environment variables as `VERCEL_ANALYTICS_TOKEN`, then redeploy. Keep the token secret and never put it in client-side code. The function publishes only aggregate counts. Without the token, traffic metrics remain hidden.

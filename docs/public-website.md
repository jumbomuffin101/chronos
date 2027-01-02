# Public Chronos website

The existing [Chronos Vercel project](https://chronos-eight-nu.vercel.app/) and local simulator share one Next.js application in `web`. The public build uses only `*.site.tsx` and `*.site.ts` routes. The root is prerendered. During the public production build, `research/generate-samples.ts` validates five synthetic strategy/benchmark pairs and writes their canonical bytes to the ignored `public/samples/` directory. These ten JSON files have no App Router handler. Keep this directory reserved for generated samples. The local build keeps the exchange adapter client and health endpoint. Never publish the local build.

## Preview and verify

In a fresh Linux or WSL checkout with Node 22.13+ (22.x), install the locked web dependencies and Playwright Chromium. Keep this checkout separate from any active Next build because both modes write `.next`.

```bash
cd web
npm ci
npx playwright install chromium
CHRONOS_PUBLIC_SITE=1 npm run build
node --test e2e/public-site.mjs
CHRONOS_PUBLIC_SITE=1 npm run start -- -p 3100
```

Open [the preview](http://127.0.0.1:3100/) and stop with Ctrl+C. The test launches its own temporary loopback server. It checks the ten HTTP bodies against SHA-256 values from the original 59ba2f0 route responses, runs the financial and benchmark validators and rejects any reintroduced sample handler. It checks three viewports, keyboard and touch interaction, order entry, cancellation, comparison and import, invalid CSV rejection and equality with a CLI-generated report digest. It rejects unexpected browser requests, sockets and persistent browser state.

## Data and simulation

- Source: ECB statistics. [Daily EXR extract](https://data-api.ecb.europa.eu/service/data/EXR/D.USD+GBP+JPY+CHF+CAD+AUD.EUR.SP00.A?startPeriod=2025-01-01&endPeriod=2025-12-31&format=csvdata) for 2025, 255 dates and six currencies per euro. `site/ecb-2025.json` preserves the source rate strings by date and currency. Keep the attribution and unmodified observations per the [ECB reuse policy](https://www.ecb.europa.eu/stats/ecb_statistics/governance_and_quality_framework/html/usage_policy.en.html). Period changes, ranges, charts and conversions are Chronos calculations. [Reference rates](https://www.ecb.europa.eu/stats/policy_and_exchange_rates/euro_reference_exchange_rates/html/index.en.html) are informational and never supply execution prices.
- [Alpaca prohibits API redistribution](https://alpaca.markets/support/redistribute-alpaca-api). No public IEX feed, credentials or personal data are needed. Adding another feed requires explicit display rights, a separate security review and bounded server-side access.
- Simulator orders use a synthetic bid/ask sequence and in-memory integer accounting. Each submission advances one observation. Limits check the slipped price. Only one order can wait. The model assumes full liquidity and resets on refresh.
- Research uses five synthetic presets and matched benchmarks, including valuation gaps and a bars-only case. For [permitted local tick CSV](v1.5-replay.md), choose the symbol, fast and slow windows and slot A or B. Files are bounded to 128 KiB and 1,200 rows, with regular-session execution under the 2026–2028 calendar. JSON reports are limited to 2 MiB each. Processing stays in the tab. Hashes establish internal consistency only. Imported data and results have no assurance of origin or future performance.

## Hosting decision

Keep the existing project and domain. Before an approved deployment, verify the project root is `web`, confirm Node 22.x matches the package requirement, and explicitly select `CHRONOS_PUBLIC_SITE=1` for the build. Vercel's `VERCEL=1` also selects the public routes. Use `npm run build` with webpack for the browser SHA-256 implementation. Keep secrets and private files outside the project. Check the output route list and test a protected preview before changing production traffic. Existing deployment controls remain in force.

[Vercel Hobby](https://vercel.com/docs/plans/hobby) is free for eligible personal, noncommercial use within [included limits](https://vercel.com/pricing). This design needs no paid database, streaming relay or function for orders. The browser allows same-origin resource requests and denies framing and form submission. Static Next hydration uses inline scripts, so imported content must stay data rendered as text.

[Vercel WebSocket support](https://vercel.com/changelog/websocket-support-is-now-generally-available) does not make a function a persistent TCP exchange or durable [SQLite host](https://vercel.com/docs/functions/runtimes). Keep the C++ gateway, TLS sessions, account database, paper execution worker and Alpaca connection on private loopback. Any future shared trading service needs separate hosting, durable storage, authenticated participant authorization, rate limits and operator approval.

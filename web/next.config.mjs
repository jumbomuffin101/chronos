import { dirname } from "node:path";
import { fileURLToPath } from "node:url";
const hosted =
  process.env.VERCEL === "1" || process.env.CHRONOS_PUBLIC_SITE === "1";

/** @type {import('next').NextConfig} */
const nextConfig = {
  ...(hosted
    ? {
        pageExtensions: ["site.tsx", "site.ts"],
        // The shared replay engine uses synchronous SHA-256. Resolve its
        // node: prefix to Next's browser crypto fallback only in this bundle.
        webpack(config, { isServer, webpack }) {
          if (!isServer)
            config.plugins.push(
              new webpack.NormalModuleReplacementPlugin(
                /^node:crypto$/,
                (resource) => {
                  if (/[\\/]adapter[\\/]research$/.test(resource.context))
                    resource.request = "crypto";
                },
              ),
            );
          return config;
        },
        poweredByHeader: false,
        async headers() {
          return [
            {
              source: "/:path*",
              headers: [
                {
                  key: "Content-Security-Policy",
                  value:
                    "default-src 'self'; connect-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; object-src 'none'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'",
                },
                { key: "Referrer-Policy", value: "no-referrer" },
                { key: "X-Content-Type-Options", value: "nosniff" },
              ],
            },
          ];
        },
      }
    : {}),
  devIndicators: false,
  turbopack: { root: dirname(fileURLToPath(import.meta.url)) },
};
export default nextConfig;

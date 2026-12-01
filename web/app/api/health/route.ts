// Keep launcher readiness independent of the trading page's first compilation.
export function GET() {
  return Response.json({ service: "chronos-dashboard", status: "ready" });
}

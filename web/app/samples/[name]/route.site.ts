import { demo } from "../../../research/demo";
export const dynamic = "force-static";
export const dynamicParams = false;
export function generateStaticParams() {
  return ["trend", "gaps", "bars", "swing", "slow"].flatMap((id) => [
    { name: id + ".json" },
    { name: id + "-hold.json" },
  ]);
}
export async function GET(
  _: Request,
  { params }: { params: Promise<{ name: string }> },
) {
  const { name } = await params;
  const match = /^(trend|gaps|bars|swing|slow)(-hold)?\.json$/.exec(name);
  if (!match) return new Response(null, { status: 404 });
  return new Response(demo(match[1])[match[2] ? 1 : 0], {
    headers: { "Content-Type": "application/json" },
  });
}

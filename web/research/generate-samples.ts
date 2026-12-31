import { mkdir, writeFile } from "node:fs/promises";
import { join } from "node:path";
import { demo } from "./demo";
import { pair, validate } from "./validate";

export async function generateSamples() {
  const dir = join(process.cwd(), "public", "samples");
  await mkdir(dir, { recursive: true });
  for (const id of ["trend", "swing", "slow", "bars", "gaps"]) {
    const [strategy, benchmark] = demo(id);
    pair(await validate(strategy), await validate(benchmark));
    // Preserve the canonical bytes, including the original fingerprints.
    await writeFile(join(dir, id + ".json"), strategy);
    await writeFile(join(dir, id + "-hold.json"), benchmark);
  }
}

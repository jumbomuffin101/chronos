import { createHash } from "node:crypto";
import {
  assertHistory,
  canonical,
  type History,
  type Observation,
} from "./history";

export type Frame = Readonly<{ now: string; observation: Observation }>;

// Keep the driver and its manifest on the experiment side of the boundary.
// Only the returned frame is input to a consumer.
export function replay(history: History) {
  assertHistory(history);
  const { manifest, events } = history;
  const trace = () =>
    createHash("sha256").update(
      canonical({ schema: "chronos.replay/1", dataset: manifest.sha256 }),
    );
  let hash = trace();
  let digest: string | undefined;
  let cursor = 0;
  let now: string | null = null;
  function step(): Frame | null {
    if (cursor === events.length) return null;
    const observation = events[cursor++];
    now = observation.at;
    const frame = Object.freeze({ now, observation });
    hash.update(canonical(frame));
    return frame;
  }
  function result() {
    if (cursor !== events.length) throw Error("incomplete replay");
    // A complete trace cannot advance. Finalize it once, including in
    // browsers where the SHA-256 implementation has no Hash.copy().
    digest ??= hash.digest("hex");
    return Object.freeze({
      processed: cursor,
      now,
      sha256: digest,
    });
  }
  function reset() {
    cursor = 0;
    now = null;
    hash = trace();
    digest = undefined;
  }
  return Object.freeze({
    step,
    result,
    reset,
    get now() {
      return now;
    },
  });
}

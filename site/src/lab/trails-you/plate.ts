// His run as one plate (the reference): one line per tick of KSCERATO's counter-strafe, x = how far he has moved
// since the first tick, height = speed. Built at build time from src/lib/trace.ts.
import { FIRST, LAST, LIMIT, MAX_SPEED, SPEED, TICK_MS, accurateSpeed, RED_FRACTION } from "../../lib/trace";

export const H = 100;
export const toneOf = (s: number) => (accurateSpeed(s) ? "ok" : s >= RED_FRACTION * MAX_SPEED ? "bad" : "warn");

export function plate() {
  let dist = 0;
  const lines: Record<string, string[]> = { ok: [], warn: [], bad: [] };
  let shotX = 0;
  for (let t = FIRST; t <= LAST; t++) {
    const s = SPEED[t - FIRST];
    if (t === 0) shotX = dist;
    lines[toneOf(s)].push(`M${dist.toFixed(2)} ${H}V${(H - (s / MAX_SPEED) * H).toFixed(1)}`);
    dist += (s * TICK_MS) / 1000;
  }
  const total = dist - (SPEED[LAST - FIRST] * TICK_MS) / 1000;
  return {
    width: total.toFixed(2),
    lines,
    shotX: shotX.toFixed(2),
    limitY: (H - (LIMIT / MAX_SPEED) * H).toFixed(1),
    ticks: LAST - FIRST + 1,
  };
}

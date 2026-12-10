// A moment of KSCERATO's counter-strafe (src/lib/trace.ts), as the "73 · Kinetic" page sets it: the tick, the
// speed, the keys, the panel's colour for it and the heading width that stands for it.
import timing from "./timing.json";
import { BUTTONS, FIRST, LAST, MAX_SPEED, RED_FRACTION, SPEED, accurateSpeed } from "../../lib/trace";

export const SHOT_TICK = 195303;

export interface Moment {
  tick: number;
  rel: number;
  speed: number;
  tone: "ok" | "warn" | "bad";
  /** The width class, in 3% steps from w-62 (standing) to w-125 (top speed). */
  w: string;
  keys: string;
}

export const toneOf = (s: number) => (accurateSpeed(s) ? "ok" : s >= RED_FRACTION * MAX_SPEED ? "bad" : "warn");
export const widthOf = (s: number) => 62 + (63 * Math.min(s, MAX_SPEED)) / MAX_SPEED;
const step = (s: number) => 62 + Math.round((widthOf(s) - 62) / 3) * 3;

export function keysAt(rel: number) {
  const b = BUTTONS[rel - FIRST];
  const k = [b & 8 && "W", b & 512 && "A", b & 16 && "S", b & 1024 && "D", b & 4 && "DUCK", b & 1 && "FIRE"];
  return k.filter(Boolean).join(" + ") || "NO KEYS";
}

export function moment(rel: number): Moment {
  const speed = SPEED[rel - FIRST];
  return { tick: SHOT_TICK + rel, rel, speed, tone: toneOf(speed), w: `w-${step(speed)}`, keys: keysAt(rel) };
}

/** The tick on screen at a share of the scroll: the top is the first tick, the shot band the shot, the bottom the
 *  last tick (keyframes.mjs maps it the same way). */
export function tickAt(p: number) {
  const f = timing.finale;
  return Math.round(p <= f ? FIRST + (-FIRST * p) / f : (LAST * (p - f)) / (1 - f));
}

export const bandAt = (name: keyof typeof timing.bands) => moment(tickAt(timing.bands[name]));

/** The whole clip as SVG points, x one unit per tick (0-102), y down from 0 (215 u/s) to `h` (0 u/s). */
export function tracePoints(h: number) {
  return SPEED.map((s, i) => [i, h - (s / MAX_SPEED) * h] as const);
}

/** The clip split into runs of one colour, for a trace drawn in the panel's colours. */
export function traceRuns(h: number) {
  const pts = tracePoints(h);
  const runs: { tone: string; d: string }[] = [];
  for (let i = 0; i < pts.length - 1; i++) {
    const t = toneOf(Math.max(SPEED[i], SPEED[i + 1]));
    const seg = `${pts[i][0]} ${pts[i][1].toFixed(1)}`;
    const last = runs[runs.length - 1];
    if (last && last.tone === t) last.d += ` L${pts[i + 1][0]} ${pts[i + 1][1].toFixed(1)}`;
    else runs.push({ tone: t, d: `M${seg} L${pts[i + 1][0]} ${pts[i + 1][1].toFixed(1)}` });
  }
  return runs;
}

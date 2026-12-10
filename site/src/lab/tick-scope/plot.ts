// The scope's screen maths: KSCERATO's real trace (src/lib/trace.ts) drawn into a graticule of 10 divisions across
// and `divsY` down, 100 SVG units per division. Times are ms from his shot; tick k is at k * TICK_MS.
import { BUTTONS, FIRST, LAST, LIMIT, SPEED, TICK_MS } from "../../lib/trace";

export const SHOT_TICK = 195303;
export { FIRST, LAST, LIMIT, SPEED, TICK_MS };

export interface Lane {
  name: string;
  bit: number;
  /** Top of the lane (the high level) in SVG units. */
  top: number;
  height: number;
}

export interface Screen {
  /** The window, in ms from the shot. */
  t0: number;
  t1: number;
  divsY: number;
  /** Where 0 u/s sits, in divisions up from the bottom. */
  base: number;
  /** CH1 scale. */
  perDiv: number;
  lanes: Lane[];
}

export const width = 1000;
export const heightOf = (s: Screen) => s.divsY * 100;
export const msPerDiv = (s: Screen) => (s.t1 - s.t0) / 10;

const r1 = (n: number) => Math.round(n * 10) / 10;
export const xAt = (s: Screen, ms: number) => r1(((ms - s.t0) / (s.t1 - s.t0)) * width);
export const xTick = (s: Screen, k: number) => xAt(s, k * TICK_MS);
export const yAt = (s: Screen, v: number) => r1(heightOf(s) - (s.base + v / s.perDiv) * 100);

export const speedAt = (k: number) => SPEED[k - FIRST];
export const held = (k: number, bit: number) => (BUTTONS[k - FIRST] & bit) !== 0;

/** The ticks the window shows, plus one either side so lines run to the edges (the SVG clips them). */
export function ticks(s: Screen) {
  const from = Math.max(FIRST, Math.floor(s.t0 / TICK_MS) - 1);
  const to = Math.min(LAST, Math.ceil(s.t1 / TICK_MS) + 1);
  return Array.from({ length: to - from + 1 }, (_, i) => from + i);
}

/** CH1: speed, one vector per tick. */
export const speedPath = (s: Screen) =>
  ticks(s)
    .map((k, i) => `${i ? "L" : "M"}${xTick(s, k)} ${yAt(s, speedAt(k))}`)
    .join(" ");

/** A logic lane: high while the key is held, each sample held until the next tick. */
export function lanePath(s: Screen, lane: Lane) {
  const ks = ticks(s);
  const hi = lane.top;
  const lo = lane.top + lane.height;
  let d = "";
  let level: number | null = null;
  for (const k of ks) {
    const x = xTick(s, k);
    const y = held(k, lane.bit) ? hi : lo;
    if (level === null) d += `M${x} ${y}`;
    else if (y !== level) d += ` L${x} ${level} L${x} ${y}`;
    level = y;
  }
  const last = ks[ks.length - 1];
  return `${d} L${xTick(s, last + 1)} ${level}`;
}

/** The record view: the whole trace in a strip `w` by `h`, for the bracket that shows where a section sits. */
export function recordPath(w: number, h: number, max = 220) {
  return SPEED.map((v, i) => `${i ? "L" : "M"}${r1((i / (SPEED.length - 1)) * w)} ${r1(h - (v / max) * h)}`).join(" ");
}
export const recordX = (k: number, w: number) => r1(((k - FIRST) / (SPEED.length - 1)) * w);

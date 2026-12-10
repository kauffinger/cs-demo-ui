// KSCERATO's run (src/lib/trace.ts) as the "Track · Scroll" page lays it out: down the page is distance. The page
// is split into legs, one per section; a leg is as tall as the distance he covers from its tick to the next
// section's. The rail beside each leg draws the ticks at their distance in `em`, and the rail's font-size is the
// scale (px per unit), so CSS sets the scale per screen and the SVG needs no style attributes.
import { BUTTONS, FIRST, LAST, LIMIT, MAX_SPEED, SPEED, TICK_MS } from "../../lib/trace.ts";
import { DIST, SHOT_TICK, keysAt, toneOf, unfiredStop, widthClass, type Tone } from "../kinetic-track/route.ts";

export { DIST, SHOT_TICK, keysAt, toneOf, widthClass };
export type { Tone };

const r3 = (n: number) => Number(n.toFixed(3));
const idx = (rel: number) => rel - FIRST;

/** Units covered in each tick, to the next one; the last tick at its own speed. */
export const STEP = SPEED.map((s, i) => (i + 1 < SPEED.length ? DIST[i + 1] - DIST[i] : (s * TICK_MS) / 1000));

/** Where he was under the limit before the shot and didn't fire. */
export const STOP = unfiredStop()!;

export type LegKey = "watch" | "read" | "controls" | "shots" | "rule" | "problems" | "shot";

/** Where each section starts. "Width = speed" starts where he first got under the limit without firing; the rest
 *  are chosen so each section's text fits in the distance to the next, on a phone too. */
export const LEGS: { key: LegKey; from: number }[] = [
  { key: "watch", from: FIRST },
  { key: "read", from: -74 },
  { key: "controls", from: -59 },
  { key: "shots", from: -44 },
  { key: "rule", from: STOP.from },
  { key: "problems", from: -8 },
  { key: "shot", from: 0 },
];

export interface Mark {
  rel: number;
  tick: number;
  speed: number;
  tone: Tone;
  w: string;
  /** From the top of the leg, and to the next tick, in units. */
  y: number;
  step: number;
  /** The mark's length, as a share of the speed scale. */
  len: number;
  label: boolean;
  after: boolean;
}

export interface Lane {
  key: string;
  bit: number;
  runs: { y: number; h: number }[];
}

export interface Leg {
  key: LegKey;
  from: number;
  to: number;
  /** The leg's height, in units: from its first tick to the next leg's. */
  height: number;
  marks: Mark[];
  lanes: Lane[];
}

const LANES: [string, number][] = [
  ["A", 512],
  ["S", 16],
  ["D", 1024],
  ["M1", 1],
];

/** The rail's columns, in % of its width: the key lanes, then the marks and numerals from m0, the mark scale mw
 *  wide at top speed, with the limit on it. */
const M0 = 15;
const MW = 80;
export const RAIL = {
  lanes: LANES,
  lane: 3,
  laneW: 2.4,
  m0: M0,
  mw: MW,
  limit: `${Number((M0 + (LIMIT / MAX_SPEED) * MW).toFixed(3))}%`,
};

function leg(key: LegKey, from: number, to: number): Leg {
  const top = DIST[idx(from)];
  const ticks = Array.from({ length: to - from + 1 }, (_, i) => from + i);
  const height = DIST[idx(to)] + STEP[idx(to)] * (to === LAST ? 1 : 0) - top;
  const marks = ticks
    .filter((t) => t < to || to === LAST)
    .map((t) => {
      const s = SPEED[idx(t)];
      return {
        rel: t,
        tick: SHOT_TICK + t,
        speed: s,
        tone: toneOf(s),
        w: widthClass(s),
        y: r3(DIST[idx(t)] - top),
        step: r3(STEP[idx(t)]),
        len: r3(Math.min(s, MAX_SPEED) / MAX_SPEED),
        label: t % 10 === 0,
        after: t > 0,
      };
    });
  const lanes = LANES.map(([k, bit]) => {
    const runs: { y: number; h: number }[] = [];
    for (const m of marks) {
      if (!(BUTTONS[idx(m.rel)] & bit)) continue;
      const last = runs[runs.length - 1];
      if (last && Math.abs(last.y + last.h - m.y) < 1e-6) last.h = r3(last.h + m.step);
      else runs.push({ y: m.y, h: m.step });
    }
    return { key: k, bit, runs };
  });
  return { key, from, to, height: r3(height), marks, lanes };
}

export const RUN: Leg[] = LEGS.map((l, i) => leg(l.key, l.from, i + 1 < LEGS.length ? LEGS[i + 1].from : LAST));
export const legOf = (key: LegKey) => RUN.find((l) => l.key === key)!;

/** One section's arrival: the tick its leg starts at. */
export function at(rel: number) {
  const s = SPEED[idx(rel)];
  return { rel, tick: SHOT_TICK + rel, speed: s, tone: toneOf(s), w: widthClass(s), keys: keysAt(rel), dist: DIST[idx(rel)] };
}
export type Arrival = ReturnType<typeof at>;

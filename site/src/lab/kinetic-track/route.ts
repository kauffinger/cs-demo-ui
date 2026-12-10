// KSCERATO's run (src/lib/trace.ts) as the "Kinetic · Track" page lays it out. Scroll is time; the track's position
// is the distance he has covered, so the page runs with him and brakes where he did. Used by the page and by
// keyframes.mjs, which writes the scroll keyframes into route.css.
import { BUTTONS, FIRST, LAST, LIMIT, MAX_SPEED, RED_FRACTION, SPEED, TICK_MS, accurateSpeed } from "../../lib/trace.ts";

export const SHOT_TICK = 195303;
const SHOT = -FIRST; // the shot's index

/** Units covered from the first tick to each tick, the speed taken as straight between ticks. */
export const DIST: number[] = SPEED.map(() => 0);
for (let i = 1; i < SPEED.length; i++) DIST[i] = DIST[i - 1] + ((SPEED[i - 1] + SPEED[i]) / 2) * (TICK_MS / 1000);

/** To the shot, and to the end of the clip. */
export const TO_SHOT = DIST[SHOT];
export const TO_END = DIST[DIST.length - 1];

export type Tone = "ok" | "warn" | "bad";
export const toneOf = (s: number): Tone => (accurateSpeed(s) ? "ok" : s >= RED_FRACTION * MAX_SPEED ? "bad" : "warn");
/** Archivo's width axis for a speed: 62% standing, 125% at the AK-47's top speed. */
export const widthOf = (s: number) => 62 + (63 * Math.min(s, MAX_SPEED)) / MAX_SPEED;
/** The width class, in 3% steps. */
export const widthClass = (s: number) => `w-${62 + Math.round((widthOf(s) - 62) / 3) * 3}`;

export function keysAt(rel: number) {
  const b = BUTTONS[rel - FIRST];
  const k = [b & 8 && "W", b & 512 && "A", b & 16 && "S", b & 1024 && "D", b & 4 && "DUCK", b & 1 && "FIRE"];
  return k.filter(Boolean).join(" + ") || "NO KEYS";
}

/** The sections on the track before the shot, each so many slots (a column and a gap) wide. Their order is chosen
 *  so that "Width = speed" reaches him while he is under the limit without firing. */
export const SECTIONS = [
  ["hero", 2],
  ["watch", 2],
  ["read", 2],
  ["controls", 2],
  ["shots", 3],
  ["rule", 2],
  ["problems", 1],
] as const;
export type SectionKey = (typeof SECTIONS)[number][0];
export const SLOTS = SECTIONS.reduce((n, [, w]) => n + w, 0);

export interface Arrival {
  rel: number;
  tick: number;
  speed: number;
  tone: Tone;
  w: string;
  keys: string;
  dist: number;
}

export function at(rel: number): Arrival {
  const speed = SPEED[rel - FIRST];
  return {
    rel,
    tick: SHOT_TICK + rel,
    speed,
    tone: toneOf(speed),
    w: widthClass(speed),
    keys: keysAt(rel),
    dist: DIST[rel - FIRST],
  };
}

/** The tick at which he has covered `d` units, to the nearest tick. */
export function tickAtDistance(d: number) {
  let i = DIST.findIndex((x) => x >= d);
  if (i < 0) i = DIST.length - 1;
  if (i > 0 && d - DIST[i - 1] < DIST[i] - d) i--;
  return i + FIRST;
}

/** Where a section's left edge reaches him: its share of the slots before the shot, as distance. */
export function arrival(key: SectionKey): Arrival {
  let before = 0;
  for (const [k, w] of SECTIONS) {
    if (k === key) break;
    before += w;
  }
  return at(tickAtDistance((before / SLOTS) * TO_SHOT));
}

/** The ticks in a row under the limit, without firing, before the shot: where he could have shot and didn't. */
export function unfiredStop() {
  let from = -1;
  for (let i = 0; i < SHOT; i++) {
    if (accurateSpeed(SPEED[i]) && !(BUTTONS[i] & 1)) {
      if (from < 0) from = i;
    } else if (from >= 0) return { from: from + FIRST, to: i - 1 + FIRST };
  }
  return null;
}

/** The ruler as SVG paths, x in units covered (0 to TO_END), y down from 0 (215 u/s) to `h` (0 u/s). */
export function ruler(h: number) {
  const y = (s: number) => (h - (s / MAX_SPEED) * h).toFixed(1);
  const x = (i: number) => DIST[i].toFixed(2);
  const runs: { tone: Tone; d: string }[] = [];
  for (let i = 0; i < SPEED.length - 1; i++) {
    const tone = toneOf(Math.max(SPEED[i], SPEED[i + 1]));
    const last = runs[runs.length - 1];
    if (last && last.tone === tone) last.d += ` L${x(i + 1)} ${y(SPEED[i + 1])}`;
    else runs.push({ tone, d: `M${x(i)} ${y(SPEED[i])} L${x(i + 1)} ${y(SPEED[i + 1])}` });
  }
  let ticks = "";
  let tens = "";
  for (let i = 0; i < SPEED.length; i++) {
    if ((i + FIRST) % 10 === 0) tens += `M${x(i)} 0V2`;
    else ticks += `M${x(i)} 0V1`;
  }
  return { runs, ticks, tens, limit: y(LIMIT), end: TO_END.toFixed(2) };
}

/** Every tenth tick, for the ruler's labels. */
export const LABELS = Array.from({ length: LAST - FIRST + 1 }, (_, i) => i + FIRST).filter((t) => t % 10 === 0);
export const labelClass = (t: number) => `kt-at-${t < 0 ? "n" : "p"}${Math.abs(t)}`;

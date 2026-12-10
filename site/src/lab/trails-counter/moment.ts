// A tick of KSCERATO's counter-strafe as "Trails · Counter" sets it, from states.json (keyframes.mjs writes it from
// src/lib/trace.ts): his speed, the keys, the way he is taken to be moving (-1 the A way, +1 the D way) and whether
// the other key is braking him. Each heading band sits at the tick bands.json gives it.
import bands from "./bands.json";
import data from "./states.json";
import { RED_FRACTION, MAX_SPEED, accurateSpeed } from "../../lib/trace";

export const SHOT_TICK = data.shotTick;
export const { ticks, brakes, stretches } = data;
export type Band = keyof typeof bands;
export type Tick = (typeof ticks)[number];

export const tick = (rel: number): Tick => ticks[rel - ticks[0].t];
export const toneOf = (s: number) => (accurateSpeed(s) ? "ok" : s >= RED_FRACTION * MAX_SPEED ? "bad" : "warn");

export function keysText(k: Tick["keys"]) {
  const names = [k.w && "W", k.a && "A", k.s && "S", k.d && "D", k.duck && "DUCK", k.fire && "FIRE"];
  return names.filter(Boolean).join(" + ") || "NO KEYS";
}

export function at(band: Band) {
  const rel = bands[band];
  const m = tick(rel);
  return { band, rel, tick: SHOT_TICK + rel, speed: m.s, dir: m.dir, pull: m.pull, tone: toneOf(m.s), keys: keysText(m.keys) };
}
export type Moment = ReturnType<typeof at>;

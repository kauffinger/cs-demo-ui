// A tick of KSCERATO's counter-strafe (src/lib/trace.ts) as "Trails · Register" prints it. Each heading sits at the
// tick bands.json gives it; keyframes.mjs writes the same ticks into the CSS.
import bands from "./bands.json";
import { BUTTONS, FIRST, MAX_SPEED, RED_FRACTION, SPEED, TICK_MS, accurateSpeed } from "../../lib/trace";

export const SHOT_TICK = 195303;
export type Band = keyof typeof bands;

export const toneOf = (s: number) => (accurateSpeed(s) ? "ok" : s >= RED_FRACTION * MAX_SPEED ? "bad" : "warn");

/** How far he moves in one tick at this speed, in units: the plates are this far out of register. */
export const perTick = (s: number) => (s * TICK_MS) / 1000;

export function keysAt(rel: number) {
  const b = BUTTONS[rel - FIRST];
  const k = [b & 8 && "W", b & 512 && "A", b & 16 && "S", b & 1024 && "D", b & 4 && "DUCK", b & 1 && "FIRE"];
  return k.filter(Boolean).join(" + ") || "NO KEYS";
}

export function at(band: Band) {
  const rel = bands[band];
  const speed = SPEED[rel - FIRST];
  return { band, rel, tick: SHOT_TICK + rel, speed, tone: toneOf(speed), keys: keysAt(rel), off: perTick(speed) };
}

export const bandNames = Object.keys(bands) as Band[];

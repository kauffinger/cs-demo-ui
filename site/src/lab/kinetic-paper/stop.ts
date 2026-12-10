// KSCERATO's stop (src/lib/trace.ts) as "Kinetic · Paper" sets it: width is speed, Archivo at 62% standing still
// to 125% at the AK-47's 215 u/s. The page's figure is the six ticks from his last tick on A to his shot.
import { BUTTONS, FIRST, MAX_SPEED, SPEED, TICK_MS, accurateSpeed } from "../../lib/trace";

export const SHOT_TICK = 195303;

/** Archivo's width for a speed. */
export const stretch = (speed: number) => 62 + (63 * Math.min(speed, MAX_SPEED)) / MAX_SPEED;

/** Every heading replays these ticks as it scrolls in: still on A, then D, then the shot. keyframes.mjs has a copy. */
export const BRAKE = { from: -12, to: 0 };

export interface Tick {
  rel: number;
  tick: number;
  speed: number;
  ms: number;
  keys: string;
  ok: boolean;
}

export function tickAt(rel: number): Tick {
  const b = BUTTONS[rel - FIRST];
  const keys = [b & 512 && "A", b & 1024 && "D", b & 1 && "M1"].filter(Boolean).join(" + ");
  const speed = SPEED[rel - FIRST];
  return { rel, tick: SHOT_TICK + rel, speed, ms: Math.round(rel * TICK_MS), keys, ok: accurateSpeed(speed) };
}

/** Fig. 0: his last tick on A to the shot. */
export const stop = Array.from({ length: 6 }, (_, i) => tickAt(i - 5));

/** A heading's font size is the most that fits its column at the widest it gets (116.5%, tick -5): its width there,
 *  in em, measured in Archivo 800 at -0.02em, rounded up with 2% to spare. The CSS has a class per value. */
const WIDE: Record<string, number> = {
  Guide: 3.6, // at 125%, for Fig. 0's axis
  "Watch a demo": 8.2,
  "Read the panel": 8.6,
  Controls: 4.9,
  Problems: 5.5,
  FAQ: 2.5,
  "How it's checked": 9.8,
};
export const fit = (text: string) => `kp-r-${Math.round((WIDE[text] ?? 10) * 10)}`;

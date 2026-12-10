// KSCERATO's run (src/lib/trace.ts) as a reel of film for the "Track · Film" lab page. Scroll is time; the film
// moves as far as he ran, so it runs fast through the strafe and stops at his shot. The guide is 14 frames before
// the shot, each the same share of the distance; the sound track along the film is his speed, one mark per tick.
// Used by the page, Frame.astro and keyframes.mjs (which writes reel.css).
import { BUTTONS, FIRST, LAST, LIMIT, MAX_SPEED, RED_FRACTION, SPEED, TICK_MS, accurateSpeed } from "../../lib/trace.ts";

export const SHOT_TICK = 195303;
const SHOT = -FIRST; // the shot's index

/** Units covered from the first tick to each tick, the speed taken as straight between ticks. */
export const DIST: number[] = SPEED.map(() => 0);
for (let i = 1; i < SPEED.length; i++) DIST[i] = DIST[i - 1] + ((SPEED[i - 1] + SPEED[i]) / 2) * (TICK_MS / 1000);

export const TO_SHOT = DIST[SHOT];
export const TO_END = DIST[DIST.length - 1];

/** Frames before the shot, and the distance each one is. */
export const FRAMES = 14;
export const U = TO_SHOT / FRAMES;

export type Tone = "ok" | "warn" | "bad";
export const toneOf = (s: number): Tone => (accurateSpeed(s) ? "ok" : s >= RED_FRACTION * MAX_SPEED ? "bad" : "warn");

export function keysAt(rel: number) {
  const b = BUTTONS[rel - FIRST];
  const k = [b & 8 && "W", b & 512 && "A", b & 16 && "S", b & 1024 && "D", b & 4 && "DUCK", b & 1 && "FIRE"];
  return k.filter(Boolean).join(" + ") || "NO KEYS";
}

export interface Arrival {
  rel: number;
  tick: number;
  speed: number;
  tone: Tone;
  keys: string;
  dist: number;
}

export function at(rel: number): Arrival {
  const speed = SPEED[rel - FIRST];
  return { rel, tick: SHOT_TICK + rel, speed, tone: toneOf(speed), keys: keysAt(rel), dist: DIST[rel - FIRST] };
}

/** The tick at which he has covered `d` units, to the nearest tick. */
export function tickAtDistance(d: number) {
  let i = DIST.findIndex((x) => x >= d);
  if (i < 0) i = DIST.length - 1;
  if (i > 0 && d - DIST[i - 1] < DIST[i] - d) i--;
  return i + FIRST;
}

/** When frame `k` reaches the gate: when he has covered k frames of distance. */
export const arrival = (k: number) => at(tickAtDistance(k * U));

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

/** The tick he switched from A to D: the counter-strafe. */
export function counterTick() {
  for (let i = SHOT; i > 0; i--) if (BUTTONS[i] & 1024 && !(BUTTONS[i - 1] & 1024)) return i + FIRST;
  return 0;
}

/** The sound track: his speed as a variable-area track, x in units covered, y 0 to 10 with the axis at 5; a run of
 *  ticks per colour. Each frame draws the whole track and shows its own stretch (its viewBox). */
export function soundTrack() {
  const half = (s: number) => (Math.min(s, MAX_SPEED) / MAX_SPEED) * 3.8;
  const x = (i: number) => DIST[i].toFixed(3);
  const runs: { tone: Tone; d: string }[] = [];
  let i = 0;
  while (i < SPEED.length - 1) {
    const tone = toneOf(Math.max(SPEED[i], SPEED[i + 1]));
    let j = i + 1;
    while (j < SPEED.length - 1 && toneOf(Math.max(SPEED[j], SPEED[j + 1])) === tone) j++;
    const top: string[] = [];
    const bottom: string[] = [];
    for (let n = i; n <= j; n++) {
      top.push(`${x(n)} ${(5 - half(SPEED[n])).toFixed(2)}`);
      bottom.unshift(`${x(n)} ${(5 + half(SPEED[n])).toFixed(2)}`);
    }
    runs.push({ tone, d: `M${top.join(" L")} L${bottom.join(" L")} Z` });
    i = j;
  }
  // One mark per tick at the track's edges, a longer one every tenth tick.
  let ticks = "";
  let tens = "";
  for (let n = 0; n < SPEED.length; n++) {
    if ((n + FIRST) % 10 === 0) tens += `M${x(n)} 0V2.2M${x(n)} 7.8V10`;
    else ticks += `M${x(n)} 0V1.2M${x(n)} 8.8V10`;
  }
  const limit = (5 - half(LIMIT)).toFixed(2);
  const limitLow = (5 + half(LIMIT)).toFixed(2);
  return { runs, ticks, tens, limit, limitLow, end: TO_END.toFixed(3) };
}

/** Every tenth tick, for the edge print: which frame it falls in and where, as a share of that frame. */
export const LABELS = Array.from({ length: LAST - FIRST + 1 }, (_, i) => i + FIRST)
  .filter((t) => t % 10 === 0)
  .map((t) => {
    const d = DIST[t - FIRST] / U;
    const frame = Math.floor(d + 1e-9);
    return { t, frame, share: d - frame };
  });
export const labelClass = (t: number) => `tf-at-${t < 0 ? "n" : "p"}${Math.abs(t)}`;

/** The sound track, once for every frame. */
export const SOUND = soundTrack();

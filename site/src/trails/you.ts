// "Trails · You": your scroll is the strafe. Measures how fast the page moves (px/s, from scrollY each frame), keeps
// your top speed this visit as 100%, and maps your speed onto his scale (your top = 215 u/s), so the panel's own rule
// applies unchanged: under 73.1 u/s is accurate, a shot is judged tick by tick (64 ticks a second) with judgeSpeeds.
// Until you scroll faster, a quick flick (3.6 screens a second) stands in for your top, so reading, a notch at a time,
// stays under your limit.
// Writes custom properties on <html> with CSSOM (the CSP allows that; it blocks style attributes): --t (how far over
// your limit, 0 to 1: the trails' colour), --r (its square root: how far the trails reach), --dir (1 down, -1 up) and
// --vf (your speed as a fraction of your top). Runs a frame loop only while something moves, settles or waits for a
// verdict.
import { LIMIT, MAX_SPEED, TICK_MS, judgeSpeeds, timingText, type Judgement } from "../lib/trace";
import { toneOf } from "./plate";

const LIMIT_FRACTION = LIMIT / MAX_SPEED; // 0.34
const CAP = 640; // ticks kept: 10 s
const RUN = 103; // ticks in a run plate, as many as his
const GRAPH = 128; // ticks in the HUD graph: 2 s
const REST_MS = 70; // no movement this long: you are at rest
const STRAFE_MS = 60; // over your limit this long: a strafe, not a twitch
const LOCK_MS = 140; // at rest this long after a strafe: the section locks
const floorTop = () => Math.max(3200, innerHeight * 3.6);

interface Tick {
  v: number; // px/s
  s: number; // on his scale, with your top at that moment
}
interface Shot {
  abs: number; // absolute tick
  v: number;
  j: Judgement | null;
  x: number;
  y: number;
}

export function start() {
  const root = document.documentElement;
  root.classList.add("tyo-js");

  const $ = <T extends Element>(sel: string) => document.querySelector<T>(sel);
  const hud = {
    state: $<HTMLElement>('[data-hud="state"]')!,
    num: $<HTMLElement>('[data-hud="num"]')!,
    diff: $<HTMLElement>('[data-hud="diff"]')!,
    graph: $<HTMLCanvasElement>('[data-hud="graph"]')!,
    shot: $<HTMLElement>('[data-hud="shot"]')!,
    top: $<HTMLElement>('[data-hud="top"]')!,
    tally: $<HTMLElement>('[data-hud="tally"]')!,
    fire: $<HTMLButtonElement>('[data-hud="fire"]')!,
  };
  // Your run's plate: only on a page that shows his run beside it.
  const plateCanvas = $<HTMLCanvasElement>("[data-you-plate]");
  const plateBox = plateCanvas?.parentElement;
  const plateCap = $<HTMLElement>("[data-you-cap]");
  const stamp = $<HTMLElement>(".tyo-stamp")!;
  const hit = $<HTMLElement>(".tyo-hit")!;

  const css = getComputedStyle(document.body);
  const colour = (name: string) => css.getPropertyValue(name).trim();
  const ink = { ok: colour("--ok"), warn: colour("--warn"), bad: colour("--bad"), paper: colour("--paper"), dim: colour("--off") };

  // ---- state ----
  let running = false;
  let lastT = 0;
  let lastY = scrollY;
  let restY = scrollY;
  let lastMove = performance.now();
  let v = 0;
  let top = floorTop();
  let dir = 1;
  let moved = false; // the HUD says "Scroll" until you do
  let shown = 0; // the trails' speed on his scale: follows yours quickly up and eases down, so a stop slides them home
  let nextTick = performance.now();
  let base = 0; // absolute index of ticks[0]
  const ticks: Tick[] = [];
  const shots: Shot[] = [];
  let wasUnder = true;
  let underSince = performance.now();
  let overMs = 0; // time over your limit since you last came to rest
  let peakAt = 0; // when you were fastest, this time over your limit
  let peak = 0;
  let wentOver = false; // a strafe since the last lock
  let locked: HTMLElement | null = null;
  let fired = 0;
  let hits = 0;
  let best: number | null = null; // fewest ticks from a stop to an accurate shot

  const push = (t: Tick) => {
    ticks.push(t);
    if (ticks.length > CAP) {
      ticks.shift();
      base++;
    }
  };
  // Ticks since the last one, at the speed you had (zero at rest).
  const catchUp = (now: number, speed: number, s: number) => {
    let n = 0;
    while (now >= nextTick && n < CAP) {
      push({ v: speed, s });
      nextTick += TICK_MS;
      n++;
    }
    if (n === CAP) nextTick = now + TICK_MS;
  };
  const scaled = (px: number) => (px / top) * MAX_SPEED;
  const limitPx = () => top * LIMIT_FRACTION;

  // ---- the band where you stopped ----
  // The heading on screen nearest the reading line, a third of the way down; none if no heading is in view, since a
  // lock you can't see says nothing. Looked up at each lock: the report page draws its band once a demo is read.
  const bandAt = () => {
    const line = innerHeight * 0.35;
    let found: HTMLElement | null = null;
    let nearest = Infinity;
    for (const band of document.querySelectorAll<HTMLElement>(".tyo-band")) {
      const r = band.querySelector(".tyo-h")!.getBoundingClientRect();
      if (r.bottom < 0 || r.top > innerHeight * 0.85) continue;
      const d = Math.abs((r.top + r.bottom) / 2 - line);
      if (d < nearest) {
        nearest = d;
        found = band;
      }
    }
    return found;
  };
  const say = (band: HTMLElement | null, text: string) => {
    const el = band?.querySelector<HTMLElement>(".tyo-you");
    if (el && el.textContent !== text) el.textContent = text;
  };

  // ---- HUD ----
  const written: Record<string, string> = {};
  const write = (name: string, value: string) => {
    if (written[name] === value) return;
    written[name] = value;
    root.style.setProperty(name, value);
  };
  let shownNum = -1;
  let shownTone = "";
  let shownDiff = "";
  const render = (s: number) => {
    const t = Math.max(0, Math.min(1, (shown - LIMIT) / (MAX_SPEED - LIMIT)));
    write("--t", t.toFixed(3));
    write("--r", Math.sqrt(t).toFixed(3));
    write("--dir", String(dir));
    write("--vf", Math.min(1, v / top).toFixed(3));
    drawGraph();
    if (!moved) return;
    const n = Math.round(v);
    if (n !== shownNum) {
      hud.num.textContent = String(n);
      shownNum = n;
    }
    // A little give round the limit, so the colours don't flicker while you hover there. Shots use the exact rule.
    let tone: string = toneOf(s);
    if (shownTone === "warn" && tone === "ok" && s > LIMIT - 4) tone = "warn";
    if (shownTone === "ok" && tone === "warn" && s < LIMIT + 4) tone = "ok";
    if (tone !== shownTone) {
      root.dataset.tyo = tone;
      hud.state.textContent = tone === "ok" ? "Accurate" : "Moving";
      shownTone = tone;
    }
    const d = Math.round(v - limitPx());
    const diff = d > 0 ? `${d} over your limit` : `${-d} under your limit`;
    if (diff !== shownDiff) {
      hud.diff.textContent = diff;
      shownDiff = diff;
    }
  };

  // ---- the frame loop ----
  const frame = (now: number) => {
    const y = scrollY;
    const dt = Math.max(1, now - lastT);
    let dy = y - lastY;
    if (Math.abs(dy) > innerHeight * 1.5) dy = 0; // a jump (anchor, Home, End), not a strafe
    if (dy !== 0) {
      lastMove = now;
      dir = dy > 0 ? 1 : -1;
      moved = true;
    }
    const inst = (Math.abs(dy) / dt) * 1000;
    v += (inst - v) * (1 - Math.exp(-dt / 45));
    if (now - lastMove > REST_MS) v = 0;
    top = Math.max(top, v);
    lastY = y;
    lastT = now;

    const s = scaled(v);
    shown += (s - shown) * (1 - Math.exp(-dt / (s > shown ? 35 : 140)));
    if (shown < LIMIT && s === 0) shown = 0;
    catchUp(now, v, s);
    const under = s < LIMIT;
    if (!under) {
      if (wasUnder) peak = 0;
      if (v >= peak) {
        peak = v;
        peakAt = now;
      }
      overMs += dt;
      if (overMs >= STRAFE_MS && !wentOver) {
        wentOver = true;
        unlock();
      }
    }
    if (under && !wasUnder) underSince = now;
    wasUnder = under;
    if (v === 0 && !wentOver) overMs = 0;

    render(s);
    judgeShots();
    // A fast scroll that came to rest: lock the section you stopped on.
    if (v === 0 && wentOver && now - lastMove >= REST_MS + LOCK_MS) lock();
    if (v === 0 && shown === 0 && !wentOver && !shots.some((x) => !x.j)) {
      running = false;
      restY = scrollY;
      return;
    }
    requestAnimationFrame(frame);
  };

  const go = () => {
    if (running) return;
    running = true;
    const now = performance.now();
    catchUp(now, 0, 0);
    lastY = restY;
    lastT = now - 16;
    requestAnimationFrame(frame);
  };

  const unlock = () => {
    if (!locked) return;
    locked.classList.remove("is-locked");
    say(locked, "");
    locked = null;
  };
  const lock = () => {
    wentOver = false;
    overMs = 0;
    drawRun();
    const band = bandAt();
    if (!band) return;
    const brake = Math.max(0, Math.round(underSince - peakAt));
    band.classList.add("is-locked");
    say(band, `Accurate · top to limit in ${brake < TICK_MS ? "under a tick" : `${brake} ms`}`);
    locked = band;
  };

  // ---- shots: the panel's rule, on your ticks ----
  const shoot = (x: number, y: number) => {
    const now = performance.now();
    if (!running) catchUp(now, 0, 0);
    if (!ticks.length) push({ v: 0, s: 0 });
    shots.push({ abs: base + ticks.length - 1, v, j: null, x, y });
    if (shots.length > 40) shots.shift();
    // The hit marker shows at once, where you clicked, as in the game. The verdict can take a moment: a shot on the
    // move waits to see when you stopped.
    hit.style.setProperty("--x", `${Math.round(x)}px`);
    hit.style.setProperty("--y", `${Math.round(y)}px`);
    replay(hit);
    judgeShots();
    if (!running && shots.some((s) => !s.j)) go();
  };
  const judgeShots = () => {
    let speeds: number[] | null = null;
    for (const shot of shots) {
      if (shot.j) continue;
      const i = shot.abs - base;
      if (i < 0) {
        shot.j = { accurate: false, ticks: -1, from: 0, to: 0 };
        continue;
      }
      speeds ??= ticks.map((t) => t.s);
      const j = judgeSpeeds(speeds, i, false);
      if (!j) continue;
      shot.j = j;
      verdict(shot, j);
    }
  };
  // Restarts a one-shot CSS animation.
  const replay = (el: HTMLElement) => {
    el.classList.remove("is-on");
    void el.offsetWidth;
    el.classList.add("is-on");
  };
  const verdict = (shot: Shot, j: Judgement) => {
    // A stretch that runs back past the ticks kept, or to the first tick you scrolled: you never moved, no stop to time.
    const still = j.accurate && j.from === 0;
    const text = still ? "standing still" : timingText(j);
    const word = j.accurate ? "Accurate" : "Moving";
    const tone = j.accurate ? "ok" : "warn";
    fired++;
    if (j.accurate) hits++;
    if (j.accurate && !still && (best === null || j.ticks < best)) best = j.ticks;
    hud.shot.textContent = `${word} · ${text}`;
    hud.shot.dataset.tone = tone;
    const bestText = best === null ? "" : ` · best: ${timingText({ accurate: true, ticks: best, from: 0, to: 0 })}`;
    hud.tally.textContent = `${hits} of ${fired} accurate${bestText}`;
    // The verdict under the shot, or over it near the bottom, kept on screen.
    stamp.textContent = `${word} · ${text}`;
    stamp.dataset.tone = tone;
    const half = stamp.offsetWidth / 2 + 12;
    const h = stamp.offsetHeight;
    const x = Math.max(half, Math.min(innerWidth - half, shot.x));
    const below = shot.y + 30;
    const y = below + h < innerHeight - 140 ? below : shot.y - 30 - h;
    stamp.style.setProperty("--x", `${Math.round(x)}px`);
    stamp.style.setProperty("--y", `${Math.round(Math.max(12, y))}px`);
    replay(stamp);
    if (!running) drawGraph();
  };

  // ---- drawing ----
  const fit = (c: HTMLCanvasElement) => {
    const r = devicePixelRatio || 1;
    const w = Math.round(c.clientWidth * r);
    const h = Math.round(c.clientHeight * r);
    if (c.width !== w || c.height !== h) {
      c.width = w;
      c.height = h;
    }
    const g = c.getContext("2d")!;
    g.setTransform(1, 0, 0, 1, 0, 0);
    g.clearRect(0, 0, w, h);
    return { g, w, h, r };
  };
  const mark = (g: CanvasRenderingContext2D, x: number, y: number, ok: boolean, r: number) => {
    g.lineWidth = 2 * r;
    if (ok) {
      g.fillStyle = ink.ok;
      g.beginPath();
      g.arc(x, y, 4 * r, 0, Math.PI * 2);
      g.fill();
    } else {
      g.strokeStyle = ink.warn;
      const d = 4 * r;
      g.beginPath();
      g.moveTo(x - d, y - d);
      g.lineTo(x + d, y + d);
      g.moveTo(x + d, y - d);
      g.lineTo(x - d, y + d);
      g.stroke();
    }
  };
  // The HUD graph: your last 2 s on his scale, the limit dashed, your shots as dot (accurate) or cross (moving).
  const drawGraph = () => {
    if (!hud.graph.clientWidth) return;
    const { g, w, h, r } = fit(hud.graph);
    const pad = 6 * r;
    const yOf = (s: number) => h - pad - (Math.min(s, MAX_SPEED) / MAX_SPEED) * (h - 2 * pad);
    const from = Math.max(0, ticks.length - GRAPH);
    const xOf = (i: number) => ((i - (ticks.length - GRAPH)) / (GRAPH - 1)) * w;
    g.setLineDash([4 * r, 4 * r]);
    g.strokeStyle = ink.dim;
    g.lineWidth = r;
    g.beginPath();
    g.moveTo(0, yOf(LIMIT));
    g.lineTo(w, yOf(LIMIT));
    g.stroke();
    g.setLineDash([]);
    g.lineWidth = 2 * r;
    for (let i = from + 1; i < ticks.length; i++) {
      const tone = toneOf(ticks[i].s) as "ok" | "warn" | "bad";
      g.strokeStyle = ink[tone];
      g.beginPath();
      g.moveTo(xOf(i - 1), yOf(ticks[i - 1].s));
      g.lineTo(xOf(i), yOf(ticks[i].s));
      g.stroke();
    }
    for (const shot of shots) {
      const i = shot.abs - base;
      if (i < from || i >= ticks.length || !shot.j) continue;
      mark(g, xOf(i), yOf(ticks[i].s), shot.j.accurate, r);
    }
  };
  // Your run, drawn as his is: one line per tick, spaced by how far you scrolled, as tall as your speed.
  const drawRun = () => {
    if (!plateCanvas || !plateBox || !plateCap) return showTop();
    let end = ticks.length - 1;
    while (end > 0 && ticks[end].v === 0) end--;
    if (end <= 0) return;
    let startI = Math.max(0, end - RUN + 1);
    while (startI < end && ticks[startI].v === 0) startI++;
    const run = ticks.slice(startI, end + 2);
    const dist: number[] = [];
    let d = 0;
    for (const t of run) {
      dist.push(d);
      d += (t.v * TICK_MS) / 1000;
    }
    const total = dist[dist.length - 1] || 1;
    plateBox.classList.add("has-run");
    const { g, w, h, r } = fit(plateCanvas);
    const yOf = (px: number) => h - (Math.min(px, top) / top) * h;
    g.setLineDash([5 * r, 5 * r]);
    g.strokeStyle = ink.paper;
    g.lineWidth = r;
    g.beginPath();
    g.moveTo(0, yOf(limitPx()));
    g.lineTo(w, yOf(limitPx()));
    g.stroke();
    g.setLineDash([]);
    g.lineWidth = 2 * r;
    let under = 0;
    run.forEach((t, i) => {
      const s = scaled(t.v);
      const tone = toneOf(s) as "ok" | "warn" | "bad";
      if (tone === "ok") under++;
      const x = Math.min(w - r, (dist[i] / total) * w);
      g.strokeStyle = ink[tone];
      g.beginPath();
      g.moveTo(x, h);
      g.lineTo(x, Math.min(h - 2 * r, yOf(t.v)));
      g.stroke();
    });
    g.strokeStyle = ink.ok;
    g.lineWidth = 3 * r;
    g.beginPath();
    g.moveTo(w - 1.5 * r, 0);
    g.lineTo(w - 1.5 * r, h);
    g.stroke();
    plateCap.textContent = `${run.length} ticks, ${under} under your limit.`;
    showTop();
  };
  const showTop = () => {
    hud.top.textContent = `Top ${Math.round(top)} px/s · limit ${Math.round(limitPx())} px/s`;
  };

  // ---- wiring ----
  addEventListener("scroll", go, { passive: true });
  addEventListener("resize", () => {
    top = Math.max(top, floorTop());
    drawGraph();
    if (plateBox?.classList.contains("has-run")) drawRun();
  });
  // Not a shot: a press on a control, the HUD or the game. Decided when the press begins, as a drag in the game ends
  // wherever the pointer is, and its click can land on the page.
  const notAShot = "a, button, input, select, textarea, label, summary, .tyo-hud, .tyo-try";
  let pressedOnControl = false;
  document.addEventListener("pointerdown", (e) => (pressedOnControl = !!(e.target as Element).closest(notAShot)), true);
  document.addEventListener("click", (e) => {
    if (e.button !== 0 || pressedOnControl) return;
    const t = e.target as Element;
    if (t.closest(notAShot)) return;
    if (!getSelection()?.isCollapsed) return;
    shoot(e.clientX, e.clientY);
  });
  hud.fire.addEventListener("click", () => {
    const r = hud.fire.getBoundingClientRect();
    shoot(r.left + r.width / 2, r.top - 60);
  });
  showTop();
  drawGraph();
}

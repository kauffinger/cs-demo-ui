// Measures what insane mode (/ and /?mode=round) holds on to: WebGL objects and bytes, three.js's counts, JS heap
// after GC, DOM nodes, listeners, Web Audio nodes, timers, animation frames, and the RSS and CPU time of Chromium's
// renderer and GPU processes. Each scenario repeats a cycle (20 by default) and samples after every one; a counter
// that doesn't return to its first sample is a leak. Runs against the built site (astro preview), not the dev server.
//
//   npm run check:memory                                  build, then every scenario
//   npm run check:memory -- --scenarios intro,soak --cycles 5 --size 640x360
//   node scripts/check-memory.mjs --url http://127.0.0.1:4321 --scenarios frames --out .memory/fix
//   node scripts/check-memory.mjs --compare .memory/main/frames .memory/fix/frames    pixel for pixel
//   node scripts/check-memory.mjs --table .memory/main .memory/fix                    before/after, Markdown
//   node scripts/check-memory.mjs --brief --table .memory/main .memory/fix            one row per scenario
//
// Scenarios: the cycles below, then bfcache (links between / and round mode, then back; raw CDP, as Playwright turns
// the back/forward cache off), visibility (a hidden tab, raw CDP), idle (60 s windows), context (WebGL context
// lost, then restored or not), dispose, budget (WebGL bytes at 1920x1080 and 2560x1440), soak (--soak-steps fixed
// steps in capture mode) and frames (seeded capture frames). --canvas-depth off gives every WebGL canvas no depth
// buffer, to test whether frames depend on it. Results go to .memory/<time>/ (results.json, summary.txt, frames/).
//
// Headless Chromium renders WebGL with SwiftShader, so GPU memory here is the GPU process's RSS plus the bytes the page
// asked WebGL for. Process figures need Linux (/proc). The browser, once: npx playwright install chromium
import { spawn } from "node:child_process";
import { existsSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { parseArgs } from "node:util";
import { chromium } from "playwright";
import { Cdp, launch } from "./memory/cdp.mjs";
import { hooks } from "./memory/hooks.js";
import { AudioCount, collect, enable, evaluate, heapDiff, heapSnapshot, metrics, processes, sample, sleep } from "./memory/probe.mjs";

const SITE = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const { values: opt } = parseArgs({
  options: {
    url: { type: "string" },
    scenarios: { type: "string", default: "all" },
    cycles: { type: "string", default: "20" },
    out: { type: "string" },
    "soak-steps": { type: "string", default: "216000" },
    "keep-snapshots": { type: "boolean", default: false },
    compare: { type: "boolean", default: false },
    table: { type: "boolean", default: false },
    brief: { type: "boolean", default: false },
    "canvas-depth": { type: "string", default: "on" },
    size: { type: "string", default: "1280x720" },
  },
  allowPositionals: true,
  strict: false,
});


const CYCLES = Number(opt.cycles);
// The window the scenarios run in. Smaller is faster under SwiftShader; counts don't depend on it, bytes do.
const [W, H] = opt.size.split("x").map(Number);
const X = (f) => Math.round(W * f);
const Y = (f) => Math.round(H * f);
const OUT = resolve(opt.out ?? join(SITE, ".memory", new Date().toISOString().replace(/[:.]/g, "-")));
const HOOKS = `(${hooks})()`;
const NO_POSTURE = "sessionStorage.setItem('cope-posture', 'done')";
const MB = (b) => (b / 1048576).toFixed(1);

// ---- the server

async function startServer() {
  if (opt.url) return { url: opt.url.replace(/\/$/, ""), close() {} };
  if (!existsSync(join(SITE, "dist", "index.html"))) throw new Error("No dist/: run npm run build first.");
  const port = 4400 + Math.floor(Math.random() * 400);
  // Piped output keeps astro in the foreground (with none it starts a background server), so killing it stops it.
  const win = process.platform === "win32";
  const astro = join(SITE, "node_modules", ".bin", win ? "astro.cmd" : "astro");
  const proc = spawn(astro, ["preview", "--host", "127.0.0.1", "--port", String(port), "--ignore-lock"], {
    cwd: SITE,
    stdio: ["ignore", "pipe", "pipe"],
    shell: win, // a .cmd needs a shell
  });
  proc.stdout.resume();
  proc.stderr.resume();
  // On Windows the shell is the child: taskkill takes astro down with it.
  const stop = () => (win ? spawn("taskkill", ["/pid", String(proc.pid), "/T", "/F"]) : proc.kill());
  const url = `http://127.0.0.1:${port}`;
  for (let i = 0; i < 100; i++) {
    try {
      if ((await fetch(url)).ok) return { url, close: stop };
    } catch {
      // not yet
    }
    await sleep(200);
  }
  stop();
  throw new Error("astro preview didn't start");
}

// ---- Playwright helpers

// Waits that hold nothing. page.waitForSelector() returns an element handle, and a locator's waitFor() that times out
// leaves one behind; an undisposed handle keeps its element, and the detached tree around it, alive in the page. Both
// once showed up here as a DOM-node "leak". These waits return only booleans, and poll on a timer, not on animation
// frames, which a page that has stopped drawing doesn't have. state: visible (default), attached, detached.
const waitFor = (page, selector, { state = "visible", timeout } = {}) =>
  until(
    page,
    ([s, st]) => {
      const el = document.querySelector(s);
      if (st === "detached") return !el;
      if (st === "attached") return !!el;
      return !!el && el.getClientRects().length > 0 && getComputedStyle(el).visibility !== "hidden";
    },
    [selector, state],
    { polling: 100, ...(timeout === undefined ? {} : { timeout }) },
  );
async function until(page, fn, arg, opts) {
  await (await page.waitForFunction(fn, arg, opts)).dispose();
}

async function openPage(context, url, { seed = [] } = {}) {
  const page = await context.newPage();
  // The failure this harness looks for: a renderer that dies (Chrome's Sad Tab).
  page.on("crash", () => console.log(`RENDERER CRASHED: ${url}`));
  for (const s of seed) await page.addInitScript({ content: s });
  const cdp = await context.newCDPSession(page);
  await enable(cdp);
  const audio = new AudioCount(cdp);
  await page.goto(url);
  await until(page, () => document.documentElement.classList.contains("insane-live"));
  return { page, cdp, audio };
}

const waitFrames = (page, n = 10) =>
  until(page, (k) => window.__h && window.__h.frames >= k, n, { timeout: 120000 });

async function toReveal(page) {
  if (await page.locator(".insane-root.stage-reveal").count()) return;
  await page.keyboard.press("Escape");
  await waitFor(page, ".insane-root.stage-reveal");
}

async function consoleRun(page, ...commands) {
  if (!(await page.locator(".console").count())) {
    await page.keyboard.press("Backquote");
    await waitFor(page, ".console input");
  }
  for (const c of commands) {
    if (!(await page.locator(".console").count())) {
      await page.keyboard.press("Backquote");
      await waitFor(page, ".console input");
    }
    await page.keyboard.type(c, { delay: 15 });
    await page.keyboard.press("Enter");
    await sleep(250);
  }
}

// After a death or the bomb, the end screen: a new round from the console, so the cycle stays a round.
async function roundLive(page) {
  if (await page.locator(".round-over").count()) {
    await consoleRun(page, "kill");
    await sleep(800);
  }
}

async function consoleClose(page) {
  // Escape closes it from the input; if the input lost focus (round mode), the backquote toggles it.
  for (const k of ["Escape", "Backquote"]) {
    if (!(await page.locator(".console").count())) return;
    await page.keyboard.press(k);
    await waitFor(page, ".console", { state: "detached", timeout: 2000 }).catch(() => {});
  }
  await waitFor(page, ".console", { state: "detached" });
}

// Sound waits for a gesture in each document; M gives it one.
async function soundOn(page) {
  const label = () => [...document.querySelectorAll(".corner .hint")].map((b) => b.textContent).join(" ");
  if (!(await page.evaluate(label)).includes("waiting")) return;
  await page.keyboard.press("m");
  await until(page, `(${label})().includes("Sound on")`, undefined, { polling: 100 });
}

const KONAMI = ["ArrowUp", "ArrowUp", "ArrowDown", "ArrowDown", "ArrowLeft", "ArrowRight", "ArrowLeft", "ArrowRight", "b", "a"];

async function bombGone(page, timeout = 60000) {
  await waitFor(page, ".clock.planted", { state: "detached", timeout });
  await sleep(4000); // the boom's 3.2 s overlay
}

async function wander(page, ms) {
  const end = Date.now() + ms;
  let t = 0;
  while (Date.now() < end) {
    t += 0.15;
    await page.mouse.move(X(0.5 + Math.sin(t) * 0.31), Y(0.5 + Math.cos(t * 1.3) * 0.31), { steps: 3 });
    await sleep(60);
  }
}

/** Waits until adapt() stops lowering the pixel ratio: on a slow GPU (SwiftShader here) it steps down to 0.75 in the
 *  first seconds, which would otherwise show up as render targets shrinking during the first cycles. */
async function settlePixelRatio(page) {
  let last = null;
  let since = Date.now();
  const t0 = Date.now();
  while (Date.now() - t0 < 120000) {
    const pr = await page.evaluate(() => window.__h.snapshot().three?.pixelRatio ?? null);
    if (pr !== last) {
      last = pr;
      since = Date.now();
    }
    if (pr === null || pr <= 0.75 || Date.now() - since > 20000) return pr;
    await sleep(1000);
  }
  return last;
}

// ---- scenarios: setup, then a cycle that ends where it started

const SCENARIOS = {
  intro: {
    note: "dark, A then D strafe, stop, fire, reveal, console kill back to dark",
    path: "/",
    startsDark: true,
    seed: [NO_POSTURE],
    async setup() {},
    async cycle(page) {
      const button = page.getByRole("button", { name: "Counter-strafe" });
      await button.waitFor();
      const moving = () => page.locator(".insane-root.stage-strafe, .insane-root.stage-stop").count();
      // A then D within 600 ms; a busy machine can stretch that, so the button is the fallback.
      for (let tries = 0; tries < 3 && !(await moving()); tries++) {
        await sleep(300);
        await page.keyboard.press("a");
        await page.keyboard.press("d");
        await sleep(300);
      }
      if (!(await moving())) await button.click();
      await page.getByRole("button", { name: "Fire" }).waitFor({ timeout: 60000 });
      await page.keyboard.press("Space");
      await waitFor(page, ".insane-root.stage-reveal", { timeout: 15000 });
      await sleep(3000);
      await consoleRun(page, "kill");
      await page.getByRole("button", { name: "Counter-strafe" }).waitFor();
    },
    settle: 6000,
    snapshots: true,
  },
  chaos: {
    note: "reveal: sv_cheats 1/0, the Konami code twice, noclip with the mouse moving",
    path: "/",
    seed: [NO_POSTURE],
    async setup(page) {
      await toReveal(page);
      await bombGone(page);
    },
    async cycle(page) {
      await consoleRun(page, "sv_cheats 1");
      await consoleClose(page);
      await wander(page, 3000);
      await consoleRun(page, "sv_cheats 0");
      await consoleClose(page);
      for (const k of KONAMI) await page.keyboard.press(k);
      await sleep(2000);
      for (const k of KONAMI) await page.keyboard.press(k);
      await consoleRun(page, "noclip");
      await consoleClose(page);
      await wander(page, 3000);
      await consoleRun(page, "noclip");
      await consoleClose(page);
      await page.mouse.move(X(0.5), Y(0.5));
    },
    settle: 6000,
  },
  console: {
    note: "reveal: every console command that does something, bomb replanted each time",
    path: "/",
    seed: [NO_POSTURE],
    async setup(page) {
      await toReveal(page);
    },
    async cycle(page) {
      await consoleRun(page, "help", "demo_gototick 195300", "cope", "paris", "data", "posture_check", "rush_b", "rush_b",
        "sv_cheats 0", "echo hi", "snd_mute", "snd_unmute", "gg", "give awp", "bomb", "clear");
      await consoleClose(page);
    },
    settle: 11000, // the radio line stays 9 s
  },
  bomb: {
    note: "reveal: console bomb, wait for it to go off",
    path: "/",
    seed: [NO_POSTURE],
    async setup(page) {
      await toReveal(page);
      await bombGone(page);
    },
    async cycle(page) {
      await consoleRun(page, "bomb");
      await consoleClose(page);
      await waitFor(page, ".clock.planted");
      await bombGone(page);
    },
    settle: 3000,
  },
  spray: {
    note: "reveal: a full magazine, reload, a short burst",
    path: "/",
    seed: [NO_POSTURE],
    async setup(page) {
      await toReveal(page);
      await bombGone(page);
    },
    async cycle(page) {
      await page.mouse.move(X(0.5), Y(0.42));
      await page.mouse.down();
      await sleep(3300);
      await page.mouse.up();
      await sleep(2700);
      await page.mouse.move(X(0.41), Y(0.47));
      await page.mouse.down();
      await sleep(600);
      await page.mouse.up();
      await page.mouse.move(X(0.5), Y(0.5));
    },
    settle: 6000, // holes go after 4.5 s
    snapshots: true,
  },
  round: {
    note: "round mode: start, strafe and spray, console kill for a new round, then pause",
    // Enemies can end the round mid-cycle; a spray over the end screen would click its Home link.
    path: "/?mode=round",
    seed: [NO_POSTURE],
    async setup(page) {
      await waitFor(page, ".insane-root.stage-reveal");
      await sleep(3000);
    },
    async cycle(page) {
      await page.keyboard.press("Enter"); // start or resume
      await sleep(800);
      for (let i = 0; i < 2; i++) {
        await page.keyboard.down("KeyD");
        await sleep(700);
        await page.keyboard.up("KeyD");
        await page.keyboard.down("KeyA");
        await sleep(700);
        await page.keyboard.up("KeyA");
        await sleep(150);
        await roundLive(page);
        await page.mouse.move(X(0.5 + (i ? 0.03 : -0.03)), Y(0.5));
        await page.mouse.down();
        await sleep(1200);
        await page.mouse.up();
        await sleep(600);
      }
      await consoleRun(page, "kill");
      await sleep(3000);
      await consoleRun(page, "sensitivity");
      await consoleClose(page); // the round stays paused
    },
    settle: 6000,
    snapshots: true,
  },
  resize: {
    note: "reveal: window sizes 1920x1080, 800x600, 2560x1440, 1024x768, back to the start",
    path: "/",
    seed: [NO_POSTURE],
    async setup(page) {
      await page.setViewportSize({ width: W, height: H });
      await toReveal(page);
      await bombGone(page);
    },
    async cycle(page) {
      for (const [w, h] of [[1920, 1080], [800, 600], [2560, 1440], [1024, 768], [W, H]]) {
        await page.setViewportSize({ width: w, height: h });
        await sleep(1500);
      }
    },
    settle: 3000,
  },
  dpr: {
    note: "reveal: device pixel ratio 1.25, 1.5, 2, back to 1",
    path: "/",
    seed: [NO_POSTURE],
    async setup(page) {
      await toReveal(page);
      await bombGone(page);
    },
    async cycle(_page, ctx) {
      for (const d of [1.25, 1.5, 2, 1]) {
        await ctx.cdp.send("Emulation.setDeviceMetricsOverride", { width: W, height: H, deviceScaleFactor: d, mobile: false });
        await sleep(1500);
      }
    },
    settle: 3000,
  },
  scroll: {
    note: "reveal: scroll two screens down, wait, back up",
    path: "/",
    seed: [NO_POSTURE],
    async setup(page) {
      await toReveal(page);
      await bombGone(page);
    },
    async cycle(page) {
      await page.evaluate(() => window.scrollTo(0, window.innerHeight * 2));
      await sleep(3000);
      await page.evaluate(() => window.scrollTo(0, 0));
      await sleep(3000);
    },
    settle: 3000,
  },
  navigate: {
    note: "reveal with sound, go to /plain/ and back (history), until the scene and sound run again: a new document each time",
    path: "/",
    navigates: true,
    seed: [NO_POSTURE],
    async setup(page) {
      await toReveal(page);
      await soundOn(page);
    },
    async cycle(page) {
      await page.goto(page.url().replace(/\/(\?.*)?$/, "/plain/"), { waitUntil: "commit" });
      await sleep(2000);
      await page.goBack({ waitUntil: "commit" });
      await until(page, () => document.documentElement.classList.contains("insane-live"));
      await waitFrames(page, 10);
      await toReveal(page);
      await soundOn(page); // a new document needs a gesture of its own
      await sleep(3000);
    },
    settle: 3000,
  },
};

// ---- running a scenario

const pick = (o, path) => path.split(".").reduce((x, k) => (x == null ? undefined : x[k]), o);

const COLUMNS = [
  ["gl.textures", "GL textures"],
  ["gl.targetTextures", "GL target textures"],
  ["gl.renderbuffers", "GL renderbuffers"],
  ["gl.buffers", "GL buffers"],
  ["gl.programs", "GL programs"],
  ["gl.framebuffers", "GL framebuffers"],
  ["gl.vaos", "GL vertex arrays"],
  ["gl.contexts", "GL contexts"],
  ["gl.textureBytes", "texture bytes", MB],
  ["gl.targetBytes", "render-target bytes", MB],
  ["gl.bufferBytes", "buffer bytes", MB],
  ["gl.totalBytes", "WebGL bytes total", MB],
  ["three.geometries", "three geometries"],
  ["three.textures", "three textures"],
  ["three.programs", "three programs"],
  ["three.sceneTextureBytes", "three scene texture bytes", MB],
  ["cap.textureBytes", "__cap texture bytes", MB],
  ["cap.targetBytes", "__cap target bytes", MB],
  ["elements", "DOM elements"],
  ["documentNodes", "nodes in the document"],
  ["intervals", "intervals"],
  ["rafPending", "animation frames pending"],
];
const TOP = [
  ["heapUsed", "JS heap after GC, lowest of 3", MB],
  ["nodes", "DOM nodes"],
  ["listeners", "JS event listeners"],
  ["listenersNotAudio", "  less sounds' onended"],
  ["audioNodes", "Web Audio nodes"],
  ["audioNodesOld", "Web Audio nodes > 30 s old"],
  ["audioContexts", "audio contexts"],
  ["proc.renderer.rss", "renderer RSS", MB],
  ["proc.gpu.rss", "GPU process RSS", MB],
  ["timeline.layout-shift", "Chrome's buffered layout shifts"],
  ["timeline.event", "Chrome's buffered slow events"],
];
const PAGE = new Set(["elements", "documentNodes", "intervals", "rafPending"]);
function value(row, path) {
  if (path === "listenersNotAudio") return row.page?.audioListeners === undefined ? undefined : row.listeners - row.page.audioListeners;
  if (path.startsWith("gl.") || path.startsWith("three.") || PAGE.has(path)) return pick(row.page, path);
  return pick(row, path);
}
const EXACT = new Set([...COLUMNS.map((c) => c[0]), "nodes", "listeners", "listenersNotAudio", "audioNodes", "audioNodesOld", "audioContexts"]);

function summarize(name, rows) {
  const lines = [`\n## ${name}: ${SCENARIOS[name]?.note ?? ""}`, `cycles: ${rows.length - 1} (row 0 is the baseline after warm-up)`];
  const fmt = (v, f) => (v === undefined || v === null ? "-" : f ? f(v) : String(v));
  lines.push(["counter".padEnd(28), "base", "c2", "last", "min", "max", "verdict"].join("\t"));
  const verdicts = [];
  for (const [path, label, f] of [...TOP, ...COLUMNS]) {
    const vals = rows.map((r) => value(r, path));
    if (vals.every((v) => v === undefined || v === null)) continue;
    const base = vals[0];
    const nums = vals.filter((v) => typeof v === "number");
    const min = Math.min(...nums);
    const max = Math.max(...nums);
    let verdict = "";
    if (path === "heapUsed") {
      const d = (vals.at(-1) - vals[Math.min(2, vals.length - 1)]) / 1048576;
      verdict = Math.abs(d) < 1 ? `ok (${d.toFixed(2)} MB c2→last)` : `GROWS ${d.toFixed(2)} MB c2→last`;
    } else if (EXACT.has(path)) {
      // Bytes count at the precision shown (0.1 MB): a lightning bolt's few kilobytes of geometry come and go.
      if (vals.every((v) => fmt(v, f) === fmt(base, f))) verdict = "flat";
      // Climbs: ends above everything in the run's first half. A counter that flips between two values doesn't.
      else if (vals.at(-1) > base && vals.at(-1) > Math.max(...nums.slice(0, Math.ceil(nums.length / 2))))
        verdict = `CLIMBS +${fmt(vals.at(-1) - base, f)}`;
      else verdict = `varies ${fmt(min, f)}..${fmt(max, f)}`;
    } else verdict = `Δ ${fmt(vals.at(-1) - base, f)}`;
    verdicts.push({ path, verdict });
    lines.push([label.padEnd(28), fmt(base, f), fmt(vals[2], f), fmt(vals.at(-1), f), fmt(min, f), fmt(max, f), verdict].join("\t"));
  }
  return { text: lines.join("\n"), verdicts };
}

async function runScenario(context, base, root, name) {
  const s = SCENARIOS[name];
  const { page, cdp, audio } = await openPage(context, base + s.path, { seed: s.seed });
  const ctx = { page, cdp, audio };
  await waitFrames(page, 10);
  // The reveal is the heaviest stage: let adapt() settle there before anything is measured.
  if (s.path === "/") {
    await toReveal(page);
    await settlePixelRatio(page);
    if (s.startsDark) {
      await consoleRun(page, "kill");
      await page.getByRole("button", { name: "Counter-strafe" }).waitFor();
    }
  } else await settlePixelRatio(page);
  await s.setup(page, ctx);
  // Warm-up: one cycle, so first-use costs (shader compiles, lazily made objects) are out of the baseline.
  await s.cycle(page, ctx, 0);
  await sleep(s.settle);
  const rows = [await sample(cdp, audio, root)];
  console.log(`[${name}] baseline heap ${MB(rows[0].heapUsed)} MB, GL ${MB(rows[0].page?.gl.totalBytes ?? 0)} MB`);
  const snaps = [];
  for (let i = 1; i <= CYCLES; i++) {
    await s.cycle(page, ctx, i);
    await sleep(s.settle);
    rows.push(await sample(cdp, audio, root));
    const r = rows.at(-1);
    if (!s.navigates && r.page?.timeOrigin !== rows[0].page?.timeOrigin)
      throw new Error(`[${name}] cycle ${i}: the page left the scenario for ${r.page?.href}`);
    console.log(
      `[${name}] cycle ${i}: heap ${MB(r.heapUsed)} MB, nodes ${r.nodes}, listeners ${r.listeners}, audio nodes ${r.audioNodes}, ` +
        `GL tex ${r.page?.gl.textures}/${r.page?.gl.targetTextures} buf ${r.page?.gl.buffers} prog ${r.page?.gl.programs} ` +
        `${MB(r.page?.gl.totalBytes ?? 0)} MB, renderer ${MB(r.proc?.renderer?.rss ?? 0)} MB, gpu ${MB(r.proc?.gpu?.rss ?? 0)} MB`,
    );
    if (s.snapshots && (i === 2 || i === CYCLES)) {
      const file = join(OUT, `${name}-cycle${i}.heapsnapshot`);
      await heapSnapshot(cdp, file);
      snaps.push(file);
    }
  }
  let diff = null;
  if (snaps.length === 2) {
    diff = heapDiff(snaps[0], snaps[1]);
    if (!opt["keep-snapshots"]) for (const f of snaps) rmSync(f);
  }
  await page.close();
  return { rows, diff };
}

// ---- idle windows: what runs when nothing happens

async function idleWindow(cdp, audio, root, seconds) {
  await collect(cdp);
  const a = await evaluate(cdp, "__h.snapshot()");
  const pa = processes(root);
  const ma = await metrics(cdp);
  const createdA = audio.created;
  await sleep(seconds * 1000);
  const b = await evaluate(cdp, "__h.snapshot()");
  const pb = processes(root);
  const mb = await metrics(cdp);
  const fires = {};
  for (const k of new Set([...Object.keys(a.fires), ...Object.keys(b.fires)])) {
    const d = (b.fires[k] ?? 0) - (a.fires[k] ?? 0);
    if (d) fires[k] = d;
  }
  const cpu = (p, k) => (p && pb?.[k] && pa?.[k] ? +(pb[k].cpu - pa[k].cpu).toFixed(2) : null);
  return {
    seconds,
    hidden: b.hidden,
    frames: b.frames - a.frames,
    draws: b.draws - a.draws,
    rafCalls: b.rafCalls - a.rafCalls,
    timerFires: fires,
    audioTicks: fires["interval 25 ms"] ?? 0,
    audioNodesCreated: audio.created - createdA,
    audio: b.audio.map((x, i) => ({ state: x.state, advanced: +(x.time - (a.audio[i]?.time ?? 0)).toFixed(2) })),
    mainThreadSeconds: +(mb.taskSeconds - ma.taskSeconds).toFixed(2),
    rendererCpu: cpu(true, "renderer"),
    gpuCpu: cpu(true, "gpu"),
    audioServiceCpu: cpu(true, "audio"),
  };
}

async function runIdle(context, base, root) {
  const out = {};
  for (const [label, path, prep] of [
    ["reveal, visible", "/", async (p) => toReveal(p)],
    ["reveal, scrolled away", "/", async (p) => {
      await toReveal(p);
      await p.evaluate(() => window.scrollTo(0, window.innerHeight * 2));
    }],
    ["round mode, visible, before the round", "/?mode=round", async () => {}],
  ]) {
    const { page, cdp, audio } = await openPage(context, base + path);
    await waitFrames(page, 10);
    await page.mouse.click(5, 5); // a gesture, so sound is on
    await prep(page);
    await sleep(3000);
    out[label] = await idleWindow(cdp, audio, root, 60);
    console.log(`[idle] ${label}: ${JSON.stringify(out[label])}`);
    await page.close();
  }
  return out;
}

// Hidden tabs: Chromium driven through CDP alone (see cdp.mjs), the tab hidden by bringing another to the front.
async function key(tab, k, code = k, vk = 0, text) {
  await tab.send("Input.dispatchKeyEvent", { type: text ? "keyDown" : "rawKeyDown", key: k, code, windowsVirtualKeyCode: vk, text });
  await tab.send("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk });
}

async function rawPage(cdp, url) {
  const tab = await cdp.tab();
  await enable(tab);
  const audio = new AudioCount(tab);
  await tab.send("Page.enable");
  await tab.send("Runtime.enable");
  await tab.send("Page.addScriptToEvaluateOnNewDocument", { source: HOOKS });
  await tab.send("Page.addScriptToEvaluateOnNewDocument", { source: NO_POSTURE });
  await tab.activate();
  await tab.send("Page.navigate", { url });
  for (let i = 0; i < 600; i++) {
    const ok = await evaluate(tab, "!!(window.__h && window.__h.frames >= 10)").catch(() => false);
    if (ok) break;
    await sleep(200);
  }
  return { tab, audio };
}

async function runHidden(base) {
  const b = await launch({ width: W, height: H });
  const cdp = await Cdp.connect(b.ws);
  const root = b.proc.pid;
  const out = { idle: {}, cycles: null };
  try {
    for (const [label, path] of [["reveal", "/"], ["round mode", "/?mode=round"]]) {
      const { tab, audio } = await rawPage(cdp, base + path);
      await tab.send("Input.dispatchMouseEvent", { type: "mousePressed", x: 5, y: 5, button: "left", clickCount: 1 });
      await tab.send("Input.dispatchMouseEvent", { type: "mouseReleased", x: 5, y: 5, button: "left", clickCount: 1 });
      if (path === "/") await key(tab, "Escape", "Escape", 27);
      else await key(tab, "Enter", "Enter", 13, "\r");
      await sleep(4000);
      out.idle[`${label}, visible`] = await idleWindow(tab, audio, root, 60);
      console.log(`[hidden] ${label}, visible: ${JSON.stringify(out.idle[`${label}, visible`])}`);
      const other = await cdp.tab();
      await other.activate();
      await sleep(1500);
      out.idle[`${label}, hidden`] = await idleWindow(tab, audio, root, 60);
      console.log(`[hidden] ${label}, hidden: ${JSON.stringify(out.idle[`${label}, hidden`])}`);
      await other.close();
      await tab.activate();
      await sleep(1500);
      if (path === "/") {
        // Hide and show, CYCLES times.
        const rows = [await sample(tab, audio, root)];
        for (let i = 1; i <= CYCLES; i++) {
          const o = await cdp.tab();
          await o.activate();
          await sleep(3000);
          await o.close();
          await tab.activate();
          await sleep(3000);
          rows.push(await sample(tab, audio, root));
          const r = rows.at(-1);
          console.log(`[visibility] cycle ${i}: heap ${MB(r.heapUsed)} MB, audio nodes ${r.audioNodes}, GL ${MB(r.page.gl.totalBytes)} MB, hidden ${r.page.hidden}`);
        }
        out.cycles = rows;
      }
      await tab.close();
    }
  } finally {
    cdp.close();
    await b.close();
  }
  return out;
}

// ---- the back/forward cache: Playwright turns it off, so raw CDP. Each link from / to round mode and back leaves the
// page before in the cache, up to Chrome's limit; what it keeps shows in the GPU process.

async function runBfcache(base, hops = 8) {
  const b = await launch({ width: W, height: H });
  const cdp = await Cdp.connect(b.ws);
  const root = b.proc.pid;
  const rows = [];
  const notRestored = [];
  try {
    // Only Page and Performance: some DevTools domains keep a page out of the cache.
    const tab = await cdp.tab();
    await tab.send("Page.enable");
    await tab.send("Performance.enable");
    tab.on("Page.backForwardCacheNotUsed", (p) => notRestored.push(p.notRestoredExplanations.map((e) => e.reason)));
    await tab.send("Page.addScriptToEvaluateOnNewDocument", { source: HOOKS });
    await tab.send("Page.addScriptToEvaluateOnNewDocument", { source: `${NO_POSTURE}; sessionStorage.setItem('csdu-intro', 'seen')` });
    await tab.send("Page.addScriptToEvaluateOnNewDocument", {
      source: "addEventListener('pageshow', (e) => { if (e.persisted) window.__fromCache = (window.__fromCache || 0) + 1; })",
    });
    await tab.activate();
    const drawn = async () => {
      for (let i = 0; i < 600; i++) {
        if (await evaluate(tab, "!!(window.__h && window.__h.frames >= 10)").catch(() => false)) return;
        await sleep(200);
      }
      throw new Error("the scene drew no frames");
    };
    const row = async (label) => {
      await tab.send("HeapProfiler.collectGarbage").catch(() => {});
      await sleep(500);
      const m = await metrics(tab);
      const p = processes(root);
      const page = await evaluate(tab, "({ at: location.pathname + location.search, fromCache: window.__fromCache || 0, gl: __h.snapshot().gl.totalBytes })");
      const r = { label, ...page, documents: m.documents, gpuRss: p?.gpu?.rss ?? null, totalPss: p?.totalPss ?? null };
      console.log(`[bfcache] ${label}: ${r.at}, ${r.documents} documents, GPU process ${MB(r.gpuRss ?? 0)} MB, all ${MB(r.totalPss ?? 0)} MB`);
      rows.push(r);
    };
    await tab.send("Page.navigate", { url: base + "/" });
    await drawn();
    await sleep(3000);
    await row("start");
    for (let i = 1; i <= hops; i++) {
      await evaluate(tab, `location.href = ${JSON.stringify(i % 2 ? "/?mode=round" : "/")}`);
      await sleep(1000);
      await drawn();
      await sleep(3000);
      await row(`link ${i}`);
    }
    // Back: the page comes from the cache, and its scene has to draw again.
    await evaluate(tab, "history.back()");
    await sleep(3000);
    const f0 = await evaluate(tab, "__h.frames");
    await sleep(2000);
    const f1 = await evaluate(tab, "__h.frames");
    await row("history.back()");
    const shot = await tab.send("Page.captureScreenshot", { format: "png" });
    writeFileSync(join(OUT, "bfcache-back.png"), Buffer.from(shot.data, "base64"));
    return { rows, framesAfterBack: f1 - f0, notRestored };
  } finally {
    cdp.close();
    await b.close();
  }
}

// ---- WebGL context loss

async function brightness(page) {
  return page.evaluate(
    () =>
      new Promise((res) =>
        requestAnimationFrame(() => {
          const gl = window.__h.gl();
          if (!gl || gl.isContextLost()) return res({ lost: true });
          const w = gl.drawingBufferWidth;
          const h = gl.drawingBufferHeight;
          const px = new Uint8Array(w * h * 4);
          const prev = gl.getParameter(gl.FRAMEBUFFER_BINDING);
          gl.bindFramebuffer(gl.FRAMEBUFFER, null);
          gl.readPixels(0, 0, w, h, gl.RGBA, gl.UNSIGNED_BYTE, px);
          gl.bindFramebuffer(gl.FRAMEBUFFER, prev);
          let sum = 0;
          let lit = 0;
          for (let i = 0; i < px.length; i += 4) {
            const l = (px[i] + px[i + 1] + px[i + 2]) / 3;
            sum += l;
            if (l > 12) lit++;
          }
          res({ mean: +(sum / (w * h)).toFixed(1), lit: +(lit / (w * h)).toFixed(3) });
        }),
      ),
  );
}

async function runContextLoss(context, base) {
  const out = {};
  const state = (page) =>
    page.evaluate(() => ({
      frames: window.__h.frames,
      lost: window.__h.lost,
      restored: window.__h.restored,
      fallback: !!document.querySelector(".insane-fallback"),
      scene: !!document.querySelector(".insane-canvas"),
      plainHero: getComputedStyle(document.querySelector(".static-hero")).visibility === "visible",
    }));
  for (const restore of [true, false]) {
    const tag = restore ? "restored" : "never-restored";
    const { page } = await openPage(context, base + "/", { seed: [NO_POSTURE] });
    await waitFrames(page, 10);
    await toReveal(page);
    await sleep(4000);
    await page.screenshot({ path: join(OUT, `context-${tag}-0-before.png`) });
    const before = { ...(await state(page)), pixels: await brightness(page) };
    await page.evaluate(() => {
      window.__lc = window.__h.gl().getExtension("WEBGL_lose_context");
      window.__lc.loseContext();
    });
    await sleep(2000);
    await page.screenshot({ path: join(OUT, `context-${tag}-1-lost.png`) });
    const lost = await state(page);
    if (restore) await page.evaluate(() => window.__lc.restoreContext());
    await sleep(restore ? 5000 : 15000);
    await page.screenshot({ path: join(OUT, `context-${tag}-2-after.png`) });
    const f0 = (await state(page)).frames;
    await sleep(1000);
    const after = { ...(await state(page)), pixels: await brightness(page) };
    after.framesPerSecond = after.frames - f0;
    out[tag] = { before, lost, after };
    console.log(`[context] ${tag}: ${JSON.stringify(out[tag])}`);
    await page.close();
  }
  return out;
}

// ---- capture mode: dispose(), the one-hour soak, seeded frames

async function capturePage(context, base, seed, size = { width: 1280, height: 720 }, dpr = 1) {
  const page = await context.newPage();
  const cdp = await context.newCDPSession(page);
  await cdp.send("Emulation.setDeviceMetricsOverride", { ...size, deviceScaleFactor: dpr, mobile: false });
  await enable(cdp);
  const audio = new AudioCount(cdp);
  await page.goto(`${base}/?capture&seed=${seed}`);
  await until(page, () => !!window.__cap, null, { timeout: 120000 });
  await page.evaluate(() => window.__cap.ready);
  return { page, cdp, audio };
}

const CAP_INFO = "window.__cap ? window.__cap.info() : null";

async function runDispose(context, base, root) {
  const { page, cdp, audio } = await capturePage(context, base, 3);
  await page.evaluate(() => {
    const c = window.__cap;
    c.stage("reveal");
    c.step(6);
    for (let i = 0; i < 5; i++) {
      const p = c.monitorNdc(-0.3 + i * 0.15, 0.1);
      if (p) c.shoot(p.x, p.y);
      c.step(0.1);
    }
    c.step(3);
    c.render();
  });
  const before = await sample(cdp, audio, root, CAP_INFO);
  const info = await page.evaluate(() => window.__cap.dispose());
  const after = await sample(cdp, audio, root);
  await page.close();
  const out = { threeAfterDispose: info, glBefore: before.page.gl, glAfter: after.page.gl };
  console.log(`[dispose] ${JSON.stringify(out)}`);
  return out;
}

async function runSoak(context, base, root) {
  const steps = Number(opt["soak-steps"]);
  const minutes = Math.ceil(steps / 3600);
  const { page, cdp, audio } = await capturePage(context, base, 7);
  // A three-minute script, repeated: dark, the strafe, stop, fire, the reveal with shots, sparkles and DATA IS SEXY.
  await page.evaluate(() => {
    const c = window.__cap;
    let t = 0;
    window.__soakSecond = (limit) => {
      const s = t % 180;
      if (s === 0) c.stage("dark");
      if (s === 5) c.stage("strafe");
      if (s === 10) c.fire();
      if (s === 10) c.stage("fire");
      if (s === 13) c.stage("reveal");
      if (s > 20 && s % 5 === 0) {
        const p = c.monitorNdc(Math.sin(t) * 0.5, 0.1);
        if (p) c.shoot(p.x, p.y);
      }
      if (s > 20 && s % 30 === 0) c.sparkle();
      if (s > 20 && s % 45 === 0) c.dataIsSexy();
      c.step(Math.min(1, limit / 60));
      c.render();
      t++;
    };
  });
  const rows = [];
  let done = 0;
  for (let m = 0; m < minutes; m++) {
    const n = Math.min(3600, steps - done);
    await page.evaluate((k) => {
      for (let i = 0; i < 60 && k > 0; i++, k -= 60) window.__soakSecond(Math.min(60, k));
    }, n);
    done += n;
    if (m === 0 || (m + 1) % 5 === 0 || m === minutes - 1) {
      rows.push({ minute: m + 1, steps: done, ...(await sample(cdp, audio, root, CAP_INFO)) });
      const r = rows.at(-1);
      console.log(
        `[soak] ${done} steps: heap ${MB(r.heapUsed)} MB, geometries ${r.cap.geometries}, textures ${r.cap.textures}, programs ${r.cap.programs}, ` +
          `GL ${MB(r.page.gl.totalBytes)} MB (buffers ${r.page.gl.buffers}), gpu ${MB(r.proc?.gpu?.rss ?? 0)} MB`,
      );
    }
  }
  await page.close();
  return rows;
}

// What the page asks WebGL for at a given window and device pixel ratio, in the reveal with shots fired. Capture mode
// keeps the pixel ratio where it starts (adapt() doesn't run), so this is the budget before any lowering.
async function runBudget(context, base) {
  const out = [];
  for (const [w, h] of [[1920, 1080], [2560, 1440]]) {
    for (const dpr of [1, 1.25, 1.5, 2]) {
      const page = await context.newPage();
      const cdp = await context.newCDPSession(page);
      await cdp.send("Emulation.setDeviceMetricsOverride", { width: w, height: h, deviceScaleFactor: dpr, mobile: false });
      await page.goto(`${base}/?capture&seed=1`);
      await until(page, () => !!window.__cap, null, { timeout: 120000 });
      const r = await page.evaluate(async () => {
        const c = window.__cap;
        await c.ready;
        c.stage("reveal");
        c.step(5);
        for (let i = 0; i < 6; i++) {
          const p = c.monitorNdc(-0.4 + i * 0.16, 0.15);
          if (p) c.shoot(p.x, p.y);
          c.step(0.1);
        }
        c.render();
        const s = window.__h.snapshot();
        return { pixelRatio: s.three.pixelRatio, drawingBuffer: s.three.drawingBuffer, gl: s.gl };
      });
      const row = {
        window: `${w}x${h}`,
        dpr,
        pixelRatio: r.pixelRatio,
        drawingBuffer: r.drawingBuffer,
        textures: r.gl.textureBytes,
        renderTargets: r.gl.targetBytes,
        drawingBufferBytes: r.gl.drawingBufferBytes,
        buffers: r.gl.bufferBytes,
        total: r.gl.totalBytes,
      };
      out.push(row);
      console.log(`[budget] ${row.window} @${dpr}: total ${MB(row.total)} MB = textures ${MB(row.textures)} + targets ${MB(row.renderTargets)} + drawing buffer ${MB(row.drawingBufferBytes)} + buffers ${MB(row.buffers)}`);
      await page.close();
    }
  }
  return out;
}

const FRAMES = {
  "dark-2s": (c) => c.step(2),
  "strafe-1s": (c) => {
    c.stage("strafe");
    c.step(1);
  },
  stop: (c) => {
    c.stage("strafe");
    c.step(c.strafeSeconds + 1.5);
  },
  fire: (c) => {
    c.stage("strafe");
    c.step(c.strafeSeconds + 1);
    c.fire();
    c.stage("fire");
    c.step(0.3);
  },
  "reveal-6s": (c) => {
    c.stage("reveal");
    c.step(6);
  },
  "reveal-shots": (c) => {
    c.stage("reveal");
    c.step(5);
    for (let i = 0; i < 6; i++) {
      const p = c.monitorNdc(-0.4 + i * 0.16, 0.15);
      if (p) c.shoot(p.x, p.y);
      c.step(0.1);
    }
    c.step(0.4);
  },
  "reveal-30s": (c) => {
    c.stage("reveal");
    c.step(20);
    c.sparkle();
    c.dataIsSexy();
    c.step(10);
  },
};

// Each script at a device pixel ratio of 1 (the MSAA path) and 1.5 (without MSAA, at pixel ratio 1.5).
async function runFrames(context, base) {
  const dir = join(OUT, "frames");
  mkdirSync(dir, { recursive: true });
  const runs = [1, 1.5].flatMap((dpr) => Object.entries(FRAMES).map(([name, script], i) => [dpr === 1 ? name : `${name}@${dpr}`, script, i + 1, dpr]));
  for (const [name, script, seed, dpr] of runs) {
    const { page } = await capturePage(context, base, seed, { width: 1280, height: 720 }, dpr);
    const { png, raw, w, h } = await page.evaluate((src) => {
      const c = window.__cap;
      // eslint-disable-next-line no-new-func
      new Function("c", `(${src})(c)`)(c);
      c.render();
      const gl = window.__h.gl();
      const w = gl.drawingBufferWidth;
      const h = gl.drawingBufferHeight;
      const px = new Uint8Array(w * h * 4);
      const prev = gl.getParameter(gl.FRAMEBUFFER_BINDING);
      gl.bindFramebuffer(gl.FRAMEBUFFER, null);
      gl.readPixels(0, 0, w, h, gl.RGBA, gl.UNSIGNED_BYTE, px);
      gl.bindFramebuffer(gl.FRAMEBUFFER, prev);
      let s = "";
      for (let i = 0; i < px.length; i += 0x8000) s += String.fromCharCode.apply(null, px.subarray(i, i + 0x8000));
      return { png: gl.canvas.toDataURL("image/png"), raw: btoa(s), w, h };
    }, script.toString());
    writeFileSync(join(dir, `${name}.png`), Buffer.from(png.split(",")[1], "base64"));
    writeFileSync(join(dir, `${name}.rgba`), Buffer.from(raw, "base64"));
    writeFileSync(join(dir, `${name}.json`), JSON.stringify({ w, h }));
    console.log(`[frames] ${name} ${w}x${h}`);
    await page.close();
  }
}

/** A Markdown table of two runs' cycle scenarios: each counter's baseline and last cycle, before and after. */
function beforeAfter(dirA, dirB, brief = false) {
  const ra = JSON.parse(readFileSync(join(dirA, "results.json"), "utf8")).scenarios;
  const rb = JSON.parse(readFileSync(join(dirB, "results.json"), "utf8")).scenarios;
  const lines = brief
    ? ["| scenario | before: heap c2→last | after: heap c2→last | before: counters that climb | after: counters that climb |", "|---|---|---|---|---|"]
    : ["| scenario | counter | before: base → last (min..max) | after: base → last (min..max) |", "|---|---|---|---|"];
  for (const name of Object.keys(rb)) {
    const rows = [ra[name]?.rows ?? (name === "soak" ? ra.soak : ra.visibility?.cycles), rb[name]?.rows ?? (name === "soak" ? rb.soak : rb.visibility?.cycles)];
    if (!rows[0]?.length || !rows[1]?.length) continue;
    if (brief) {
      // A counter climbs when it ends at its highest and above the baseline; RSS is left out (the allocator's, not ours).
      const [va, vb] = rows.map((r) => summarize(name, r).verdicts);
      const heap = (v) => v.find((x) => x.path === "heapUsed")?.verdict ?? "-";
      const label = (path) => [...TOP, ...COLUMNS].find((c) => c[0] === path)[1].trim();
      const climbs = (v) => v.filter((x) => x.verdict.startsWith("CLIMBS")).map((x) => `${label(x.path)} ${x.verdict.slice(7)}`).join(", ") || "none";
      lines.push(`| ${name} | ${heap(va)} | ${heap(vb)} | ${climbs(va)} | ${climbs(vb)} |`);
      continue;
    }
    for (const [path, label, f] of [...TOP, ...COLUMNS]) {
      const cell = (r) => {
        const v = r.map((x) => value(x, path)).filter((x) => typeof x === "number");
        if (!v.length) return "-";
        const fmt = (x) => (f ? f(x) : String(x));
        const lo = Math.min(...v);
        const hi = Math.max(...v);
        return `${fmt(v[0])} → ${fmt(v.at(-1))}${lo === hi ? "" : ` (${fmt(lo)}..${fmt(hi)})`}`;
      };
      const [ca, cb] = rows.map(cell);
      if (ca === "-" && cb === "-") continue;
      lines.push(`| ${name} | ${label.trim()} | ${ca} | ${cb} |`);
    }
  }
  return lines.join("\n");
}

function compareFrames(a, b) {
  let same = true;
  for (const f of readdirSync(a).filter((x) => x.endsWith(".rgba"))) {
    const name = f.replace(/\.rgba$/, "");
    const { w } = JSON.parse(readFileSync(join(a, `${name}.json`), "utf8"));
    const pa = readFileSync(join(a, f));
    const pb = existsSync(join(b, f)) ? readFileSync(join(b, f)) : null;
    if (!pb || pb.length !== pa.length) {
      console.log(`${name}: missing or a different size`);
      same = false;
      continue;
    }
    let diff = 0;
    let maxd = 0;
    let box = null;
    for (let i = 0; i < pa.length; i += 4) {
      const d = Math.max(Math.abs(pa[i] - pb[i]), Math.abs(pa[i + 1] - pb[i + 1]), Math.abs(pa[i + 2] - pb[i + 2]), Math.abs(pa[i + 3] - pb[i + 3]));
      if (!d) continue;
      diff++;
      maxd = Math.max(maxd, d);
      const x = (i / 4) % w;
      const y = Math.floor(i / 4 / w);
      box = box ? [Math.min(box[0], x), Math.min(box[1], y), Math.max(box[2], x), Math.max(box[3], y)] : [x, y, x, y];
    }
    if (diff) same = false;
    console.log(`${name}: ${diff} of ${pa.length / 4} pixels differ${diff ? `, by up to ${maxd}, in x ${box[0]}-${box[2]}, y ${box[1]}-${box[3]} (from the bottom)` : ""}`);
  }
  return same;
}

// ---- main

if (opt.compare) {
  const [a, b] = process.argv.slice(process.argv.indexOf("--compare") + 1);
  process.exit(compareFrames(a, b) ? 0 : 1);
}
if (opt.table) {
  const [a, b] = process.argv.slice(process.argv.indexOf("--table") + 1);
  console.log(beforeAfter(a, b, opt.brief));
  process.exit(0);
}
mkdirSync(OUT, { recursive: true });

const ALL = [...Object.keys(SCENARIOS), "bfcache", "visibility", "idle", "context", "dispose", "budget", "soak", "frames"];
const chosen = opt.scenarios === "all" ? ALL : opt.scenarios.split(",");
const server = await startServer();
// Without the back/forward cache, as Playwright launches Chromium: Playwright injects its script again into every page
// the cache gives back, so a page that comes back from it would grow by Playwright's copies. bfcache has its own run.
const browser = await launch({ width: W, height: H, bfcache: false });
process.on("exit", () => server.close());
const pw = await chromium.connectOverCDP(browser.ws);
const context = pw.contexts()[0];
if (opt["canvas-depth"] === "off") await context.addInitScript({ content: "window.__hooksNoCanvasDepth = true" });
await context.addInitScript({ content: HOOKS });
const report = { url: server.url, cycles: CYCLES, chromium: pw.version(), scenarios: {} };
const save = () => writeFileSync(join(OUT, "results.json"), JSON.stringify(report, null, 1));
let summary = `check-memory against ${server.url}, Chromium ${pw.version()}, ${CYCLES} cycles, window ${W}x${H}\n`;
try {
  for (const name of chosen) {
    const t0 = Date.now();
    try {
      await runOne(name);
    } catch (e) {
      // One scenario failing doesn't end the run: it's reported, and the rest still run.
      console.log(`[${name}] FAILED: ${e.stack ?? e}`);
      report.scenarios[name] = { error: String(e.stack ?? e) };
      summary += `\n## ${name}: FAILED\n${String(e.message ?? e).split("\n")[0]}\n`;
      for (const p of context.pages()) await p.close().catch(() => {});
    }
    console.log(`[${name}] took ${((Date.now() - t0) / 1000).toFixed(0)} s`);
    save();
    writeFileSync(join(OUT, "summary.txt"), summary);
  }
} finally {
  save();
  writeFileSync(join(OUT, "summary.txt"), summary);
  await pw.close().catch(() => {});
  await browser.close();
  server.close();
}
console.log(summary);
console.log(`Results in ${OUT}`);

async function runOne(name) {
  if (SCENARIOS[name]) {
    const { rows, diff } = await runScenario(context, server.url, browser.proc.pid, name);
    report.scenarios[name] = { rows, heapDiff: diff };
    const s = summarize(name, rows);
    summary += s.text + "\n";
    if (diff) {
      summary += `heap snapshot, cycle 2 → ${CYCLES}: ${diff.before.count} → ${diff.after.count} objects, ${MB(diff.before.size)} → ${MB(diff.after.size)} MB\n`;
      summary += "  most added: " + diff.byCount.slice(0, 8).map((r) => `${r.key} ${r.count > 0 ? "+" : ""}${r.count}`).join(", ") + "\n";
      summary += "  allocated after cycle 2, still alive: " + diff.newest.slice(0, 8).map((r) => `${r.key} ${r.newer}`).join(", ") + "\n";
    }
    console.log(s.text);
  } else if (name === "bfcache") {
    const r = await runBfcache(server.url);
    report.scenarios.bfcache = r;
    summary += `\n## back/forward cache (raw CDP): links / → round → / …, then history.back()\n`;
    summary += ["step", "at", "documents", "GPU process MB", "all processes MB", "page WebGL MB", "from the cache"].join("\t") + "\n";
    for (const x of r.rows)
      summary += [x.label, x.at, x.documents, MB(x.gpuRss ?? 0), MB(x.totalPss ?? 0), MB(x.gl), x.fromCache].join("\t") + "\n";
    summary += `frames drawn in 2 s after history.back(): ${r.framesAfterBack}; not restored from the cache: ${JSON.stringify(r.notRestored)}\n`;
    summary += `screenshot after history.back(): ${join(OUT, "bfcache-back.png")}\n`;
  } else if (name === "visibility") {
    const r = await runHidden(server.url);
    report.scenarios.visibility = r;
    summary += `\n## hidden tab (raw CDP)\n`;
    for (const [k, v] of Object.entries(r.idle)) summary += `${k}: ${JSON.stringify(v)}\n`;
    if (r.cycles) {
      SCENARIOS.visibility = { note: "reveal: tab hidden 3 s, shown 3 s" };
      summary += summarize("visibility", r.cycles).text + "\n";
    }
  } else if (name === "idle") {
    const r = await runIdle(context, server.url, browser.proc.pid);
    report.scenarios.idle = r;
    summary += `\n## idle 60 s\n` + Object.entries(r).map(([k, v]) => `${k}: ${JSON.stringify(v)}`).join("\n") + "\n";
  } else if (name === "context") {
    const r = await runContextLoss(context, server.url);
    report.scenarios.context = r;
    summary += `\n## context loss\n` + Object.entries(r).map(([k, v]) => `${k}: ${JSON.stringify(v)}`).join("\n") + "\n";
  } else if (name === "dispose") {
    const r = await runDispose(context, server.url, browser.proc.pid);
    report.scenarios.dispose = r;
    summary += `\n## dispose() in capture mode\n${JSON.stringify(r)}\n`;
  } else if (name === "budget") {
    const r = await runBudget(context, server.url);
    report.scenarios.budget = r;
    summary += `\n## GPU memory the page asks for (bytes), reveal with shots, capture mode\n`;
    summary += ["window", "dpr", "pixel ratio", "textures", "render targets", "drawing buffer", "buffers", "total"].join("\t") + "\n";
    for (const x of r) summary += [x.window, x.dpr, x.pixelRatio, x.textures, x.renderTargets, x.drawingBufferBytes, x.buffers, x.total].join("\t") + "\n";
  } else if (name === "soak") {
    const rows = await runSoak(context, server.url, browser.proc.pid);
    report.scenarios.soak = rows;
    SCENARIOS.soak = { note: `capture mode, ${opt["soak-steps"]} fixed 1/60 s steps, a frame drawn every 60` };
    summary += summarize("soak", rows).text + "\n";
  } else if (name === "frames") {
    await runFrames(context, server.url);
    summary += `\n## frames: saved in ${join(OUT, "frames")}\n`;
  } else throw new Error(`Unknown scenario ${name}; known: ${ALL.join(", ")}`);
}

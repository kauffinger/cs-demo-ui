#!/usr/bin/env node
// Proof that the report page shows what the native tools do, on the same demo:
//
//   node tools/webreport/check.mjs [options] a.dem [b.dem ...]
//
//   1. native    hud-history writes the history file; report-native (report.cpp and the C++ it calls, built for
//                this machine) prints the report's JSON and hud_tests --index's rows
//   2. node      history.wasm and rules.wasm, through the page's own reader.js: the history file must be the same
//                bytes, the JSON the same text, the index rows the same lines
//   3. --browser the built page in Chromium (Playwright): every player's score, breakdown, practise line and bad
//                shots as the page draws them against the native JSON; the time, the peak memory of the browser's
//                processes (Linux) and every request the page made
//
// Options:
//   --browser            also step 3; needs `npm run build:report-preview` in site/ and Playwright
//   --history-only       compare only the history file (no rules.wasm); with --browser, read the demo in a bare
//                        worker instead of the page
//   --history-exe PATH   a hud-history built elsewhere (out\history\hud-history.exe); default: go build here
//   --report-exe PATH    a report-native built elsewhere; default: built here with $CXX, else c++
//   --index-csv PATH     also compare with rows hud_tests --index wrote for the one demo given
//   --wasm DIR           the WebAssembly to check (default out/webreport)
//
// Exit code 0 when everything compared is equal.
import { execFileSync, spawnSync } from "node:child_process";
import { createHash, webcrypto } from "node:crypto";
import fs from "node:fs";
import http from "node:http";
import { createRequire } from "node:module";
import os from "node:os";
import path from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { ruleFlags, ruleSources } from "./build.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(here, "..", "..");
const work = path.join(root, "out", "webreport-check");
const args = process.argv.slice(2);
const flag = (name) => args.includes(name);
function option(name, fallback) {
  const at = args.indexOf(name);
  return at >= 0 ? path.resolve(args[at + 1]) : fallback;
}
const valued = ["--history-exe", "--report-exe", "--index-csv", "--wasm"];
const demos = args.filter((a, i) => !a.startsWith("--") && !valued.includes(args[i - 1])).map((d) => path.resolve(d));
const wasmDir = option("--wasm", path.join(root, "out", "webreport"));
const historyOnly = flag("--history-only");
if (demos.length === 0) {
  console.error("usage: node tools/webreport/check.mjs [--browser] [--history-only] a.dem [b.dem ...]");
  process.exit(2);
}

const sha256 = (bytes) => createHash("sha256").update(bytes).digest("hex");
const seconds = (from) => ((performance.now() - from) / 1000).toFixed(1);
let failures = 0;
function compare(what, isEqual, detail = "") {
  console.log(`  ${isEqual ? "same" : "DIFFERENT"}  ${what}${detail ? `  ${detail}` : ""}`);
  if (!isEqual) failures++;
}

function pin(name) {
  const line = fs.readFileSync(path.join(root, "tools", "pins.txt"), "utf8").split("\n").find((l) => l.split("=")[0].trim() === name);
  return line.slice(line.indexOf("=") + 1).trim();
}

function nativeTools() {
  fs.mkdirSync(work, { recursive: true });
  const exe = os.platform() === "win32" ? ".exe" : "";
  let history = option("--history-exe", "");
  if (!history) {
    history = path.join(work, `hud-history${exe}`);
    execFileSync("go", ["build", "-o", history, "."], {
      cwd: path.join(root, "tools", "history"),
      env: { ...process.env, GOTOOLCHAIN: pin("go_toolchain"), GOFLAGS: "-mod=readonly", CGO_ENABLED: "0" },
      stdio: "inherit",
    });
  }
  let report = option("--report-exe", "");
  if (!report && !historyOnly) {
    report = path.join(work, `report-native${exe}`);
    execFileSync(
      process.env.CXX || "c++",
      [...ruleFlags.filter((f) => f !== "-Werror"), "-Itests", ...ruleSources, "tools/webreport/native_main.cpp", "tests/index_dump.cpp", "-o", report],
      { cwd: root, stdio: "inherit" },
    );
  }
  return { history, report };
}

// The index rows report-native --index (tests/index_dump.cpp) prints, from the report's JSON.
function indexRows(report) {
  const rows = [];
  report.players.forEach((player, i) => {
    const { steamid, controller } = report.demo.players[i];
    for (const s of player?.shots ?? []) {
      const punch = s.punch_ms ? s.punch_ms.join(",") : ",,";
      rows.push(
        [steamid, controller, s.tick, s.item_def, s.in_match, s.verdict, s.source, s.cause, s.cause_ticks, s.shots, s.punched, s.punch_deg, s.accurate_before, s.until_accurate, punch, s.in_duel].join(","),
      );
    }
  });
  return rows;
}

function fileSource(demo) {
  const fd = fs.openSync(demo, "r");
  return {
    size: fs.fstatSync(fd).size,
    name: path.basename(demo),
    read(offset, length) {
      const bytes = new Uint8Array(length);
      return bytes.subarray(0, fs.readSync(fd, bytes, 0, length, offset));
    },
    close: () => fs.closeSync(fd),
  };
}

async function loadWasm() {
  for (const name of historyOnly ? ["history.wasm", "wasm_exec.js"] : ["history.wasm", "rules.wasm", "wasm_exec.js"]) {
    if (!fs.existsSync(path.join(wasmDir, name))) {
      throw new Error(`${path.join(wasmDir, name)} is missing: run node tools/webreport/build.mjs`);
    }
  }
  // What Go's wasm_exec.js expects of Node.
  globalThis.fs = fs;
  globalThis.crypto ??= webcrypto;
  // A copy with a .cjs name: site/package.json makes .js files there ES modules.
  const exec = path.join(work, "wasm_exec.cjs");
  fs.copyFileSync(path.join(wasmDir, "wasm_exec.js"), exec);
  createRequire(import.meta.url)(exec);
  const reader = await import(pathToFileURL(path.join(root, "site", "src", "lib", "report", "reader.js")).href);
  const history = await WebAssembly.compile(fs.readFileSync(path.join(wasmDir, "history.wasm")));
  const rules = historyOnly ? null : await WebAssembly.compile(fs.readFileSync(path.join(wasmDir, "rules.wasm")));
  return { reader, history, rules };
}

// ---- the browser ----

const types = { ".html": "text/html", ".js": "text/javascript", ".mjs": "text/javascript", ".css": "text/css", ".wasm": "application/wasm", ".svg": "image/svg+xml", ".ttf": "font/ttf", ".woff2": "font/woff2", ".webp": "image/webp" };

const bareWorker = `
import { readHistory } from "/_check/reader.js";
onmessage = async (event) => {
  const file = event.data;
  await import("/report/wasm_exec.js");
  const module = await WebAssembly.compileStreaming(fetch("/report/history.wasm"));
  const sync = new FileReaderSync();
  const source = { size: file.size, name: file.name, read: (offset, length) => new Uint8Array(sync.readAsArrayBuffer(file.slice(offset, offset + length))) };
  const started = performance.now();
  try {
    const { history } = await readHistory(source, module, globalThis.Go);
    const digest = new Uint8Array(await crypto.subtle.digest("SHA-256", history));
    postMessage({ seconds: (performance.now() - started) / 1000, bytes: history.length, sha256: [...digest].map((b) => b.toString(16).padStart(2, "0")).join("") });
  } catch (error) {
    postMessage({ error: String(error) });
  }
};`;
const barePage = `<!doctype html><input type="file" id="file"><script type="module">
const worker = new Worker("/_check/worker.js", { type: "module" });
worker.onmessage = (event) => { window.result = event.data; };
document.getElementById("file").onchange = (event) => worker.postMessage(event.target.files[0]);
</script>`;

function serve() {
  const dist = path.join(root, "out", "report-preview");
  if (!fs.existsSync(path.join(dist, "report", "index.html"))) throw new Error("out/report-preview/report is missing: npm run build:report-preview in site/");
  const extra = {
    "/_check/": [barePage, "text/html"],
    "/_check/worker.js": [bareWorker, "text/javascript"],
    "/_check/reader.js": [fs.readFileSync(path.join(root, "site", "src", "lib", "report", "reader.js")), "text/javascript"],
  };
  const server = http.createServer((request, response) => {
    const url = decodeURIComponent(new URL(request.url, "http://localhost").pathname);
    if (extra[url]) {
      response.writeHead(200, { "Content-Type": extra[url][1] });
      return response.end(extra[url][0]);
    }
    // The WebAssembly under check, not whatever the last site build copied.
    let file = url.startsWith("/report/") && url.length > 8 ? path.join(wasmDir, url.slice(8)) : path.join(dist, url);
    if (!file.startsWith(dist) && !file.startsWith(wasmDir)) file = dist;
    if (fs.existsSync(file) && fs.statSync(file).isDirectory()) file = path.join(file, "index.html");
    if (!fs.existsSync(file)) {
      response.writeHead(404);
      return response.end();
    }
    response.writeHead(200, { "Content-Type": types[path.extname(file)] ?? "application/octet-stream" });
    fs.createReadStream(file).pipe(response);
  });
  return new Promise((resolve) => server.listen(0, "127.0.0.1", () => resolve(server)));
}

// Resident memory of a process and its descendants, in bytes (Linux).
function treeMemory(pid) {
  if (os.platform() !== "linux") return 0;
  const listed = spawnSync("ps", ["-eo", "pid=,ppid=,rss="], { encoding: "utf8" }).stdout ?? "";
  const rows = listed.trim().split("\n").map((l) => l.trim().split(/\s+/).map(Number));
  const family = new Set([pid]);
  for (let grew = true; grew; ) {
    grew = false;
    for (const [id, parent] of rows) {
      if (family.has(parent) && !family.has(id)) {
        family.add(id);
        grew = true;
      }
    }
  }
  return rows.filter(([id]) => family.has(id)).reduce((sum, [, , rss]) => sum + rss * 1024, 0);
}

async function inBrowser(native) {
  const { chromium } = createRequire(import.meta.url)("playwright");
  const server = await serve();
  const origin = `http://127.0.0.1:${server.address().port}`;
  const launched = await chromium.launchServer();
  const browser = await chromium.connect(launched.wsEndpoint());
  const pid = launched.process().pid;
  try {
    for (const demo of demos) {
      console.log(`${path.basename(demo)} in Chromium ${browser.version()}`);
      const page = await browser.newPage();
      const requests = [];
      page.on("request", (request) => requests.push(`${request.method()} ${request.url()}`));
      await page.goto(origin + (historyOnly ? "/_check/" : "/report/"));
      await page.waitForSelector("input[type=file]", { state: "attached" });
      await page.waitForTimeout(500);
      const before = treeMemory(pid);
      let peak = before;
      const sampler = setInterval(() => (peak = Math.max(peak, treeMemory(pid))), 250);
      const started = performance.now();
      await page.setInputFiles("input[type=file]", demo);
      const expected = native.get(demo);
      if (historyOnly) {
        await page.waitForFunction(() => window.result, null, { timeout: 0 });
        clearInterval(sampler);
        const result = await page.evaluate(() => window.result);
        if (result.error) {
          compare("history file", false, result.error);
        } else {
          compare("history file", result.sha256 === sha256(expected.history), `${result.bytes.toLocaleString("en-US")} bytes`);
          console.log(`  read in ${result.seconds.toFixed(1)} s`);
        }
      } else {
        await page.waitForSelector('[data-report="ready"], [data-report="error"]', { timeout: 0 });
        clearInterval(sampler);
        // The page's own time; the wait also covers Playwright handing the file over.
        const read = (await page.$('[data-report="read"]')) ? (await page.textContent('[data-report="read"]')).trim() : "";
        console.log(`  ready after ${seconds(started)} s  (${read})`);
        if (await page.$('[data-report="error"]')) {
          compare("page", false, await page.textContent('[data-report="error"]'));
        } else {
          await comparePage(page, expected.report);
        }
      }
      if (before > 0) {
        console.log(`  browser memory: ${Math.round(before / 2 ** 20)} MB before, ${Math.round(peak / 2 ** 20)} MB at its peak (${Math.round((peak - before) / 2 ** 20)} MB more), demo ${Math.round(fs.statSync(demo).size / 2 ** 20)} MB`);
      }
      const outside = requests.filter((r) => !r.startsWith(`GET ${origin}/`));
      compare("requests: only GETs to the page's own site", outside.length === 0, outside.join(" "));
      await page.close();
    }
  } finally {
    await browser.close();
    await launched.close();
    server.close();
  }
}

// What the page draws for each player against the native JSON.
async function comparePage(page, report) {
  const text = async (name) => ((await page.$(`[data-report="${name}"]`)) ? (await page.textContent(`[data-report="${name}"]`)).trim() : "");
  const player = await page.$('[data-report="player"]');
  const chosen = player ? Number(await player.inputValue()) : -1;
  compare("default player: the most first shots", chosen === report.demo.most_first_shots);
  if (report.demo.speeds_unavailable) {
    compare(
      "unreliable speeds: warning instead of scores and shots",
      !!(await text("speeds-unavailable")) && !player && !(await page.$('[data-report="percent"], [data-report="shot"]')),
    );
    return;
  }
  let shots = 0;
  let different = [];
  for (let i = 0; i < report.players.length; i++) {
    const want = report.players[i];
    if (!want || want.summary.first_shots === 0) continue;
    await page.selectOption('[data-report="player"]', String(i));
    if (want.percent === null) {
      await page.waitForSelector('[data-report="unjudged"]');
      compare("unjudged shots: no percentage", !(await page.$('[data-report="percent"]')));
      continue;
    }
    await page.waitForFunction((percent) => document.querySelector('[data-report="percent"]')?.textContent === percent, `${want.percent}%`, { timeout: 10000 }).catch(() => {});
    const tagged = want.summary.tagged > 0 ? `, ${want.summary.tagged} of them tagged` : "";
    const drawn = {
      percent: await text("percent"),
      score: await text("score"),
      breakdown: await text("breakdown"),
      practise: await text("practise"),
      shots: await page.$$eval('[data-report="shot"]', (rows) =>
        rows.map((row) => [row.dataset.tick, row.querySelector('[data-report="verdict"]').textContent, row.querySelector('[data-report="timing"]').textContent].join("|")),
      ),
    };
    const words = { moving: "MOVING", recovering: "RECOVERING", in_air: "IN AIR" };
    const wanted = {
      percent: `${want.percent}%`,
      score: `${want.summary.accurate} of ${want.summary.judged} first shots accurate${tagged}`,
      breakdown: `${want.breakdown}.`,
      practise: want.practise,
      shots: want.shots.filter((s) => s.bad && s.in_match).map((s) => [s.tick, words[s.verdict], s.timing].join("|")),
    };
    shots += wanted.shots.length;
    const filter = page.locator('.rep-filter input[type="checkbox"]');
    await filter.check();
    const duelTicks = await page.$$eval('[data-report="shot"]', (rows) => rows.map((row) => Number(row.dataset.tick)));
    const expectedTicks = want.shots.filter((s) => s.bad && s.in_match && s.in_duel).map((s) => s.tick);
    await filter.uncheck();
    if (JSON.stringify(drawn) !== JSON.stringify(wanted) || JSON.stringify(duelTicks) !== JSON.stringify(expectedTicks)) {
      different.push(report.demo.players[i].name);
    }
  }
  compare(`page: scores, breakdowns, practice advice, ${shots} bad shots and duel filter`, different.length === 0, different.join(", "));
}

// ---- main ----

const tools = nativeTools();
const wasm = await loadWasm().catch((error) => {
  console.error(error.message);
  process.exit(1);
});
const native = new Map();
for (const demo of demos) {
  const name = path.basename(demo, ".dem");
  console.log(`${path.basename(demo)}  ${fs.statSync(demo).size.toLocaleString("en-US")} bytes  sha256 ${sha256(fs.readFileSync(demo)).slice(0, 16)}`);
  const historyFile = path.join(work, `${name}.hudhist`);
  let started = performance.now();
  execFileSync(tools.history, ["-demo", demo, "-out", historyFile], { stdio: ["ignore", "ignore", "inherit"] });
  console.log(`  native: read in ${seconds(started)} s`);
  const history = fs.readFileSync(historyFile);
  const expected = { history };
  native.set(demo, expected);

  const source = fileSource(demo);
  started = performance.now();
  const read = await wasm.reader.readHistory(source, wasm.history, globalThis.Go);
  source.close();
  console.log(`  node: read in ${seconds(started)} s`);
  compare("history file", Buffer.compare(history, read.history) === 0, `${history.length.toLocaleString("en-US")} bytes`);
  if (historyOnly) continue;

  // A Windows build of report-native writes its stdout in text mode: \r\n.
  const text = execFileSync(tools.report, [historyFile], { encoding: "utf8", maxBuffer: 2 ** 30 }).replaceAll("\r\n", "\n");
  expected.report = JSON.parse(text);
  const rules = await wasm.reader.openRules(wasm.rules, read.history);
  compare("report JSON", rules.allText() === text, `${text.length.toLocaleString("en-US")} characters, ${expected.report.players.length} players`);
  const rows = indexRows(expected.report);
  const dumped = execFileSync(tools.report, ["--index", historyFile], { encoding: "utf8", maxBuffer: 2 ** 30, stdio: ["ignore", "pipe", "ignore"] }).replaceAll("\r\n", "\n");
  compare("index rows (tests/index_dump.cpp)", dumped.trim().split("\n").slice(1).join("\n") === rows.join("\n"), `${rows.length} first shots`);
  const csv = option("--index-csv", "");
  if (csv) {
    const theirs = fs.readFileSync(csv, "utf8").replace(/\r/g, "").trim().split("\n").slice(1);
    compare(`index rows of ${path.basename(csv)}`, theirs.join("\n") === rows.join("\n"), `${theirs.length} rows`);
  }
}
if (flag("--browser")) await inBrowser(native);
console.log(failures === 0 ? "equal" : `${failures} different`);
process.exit(failures === 0 ? 0 : 1);

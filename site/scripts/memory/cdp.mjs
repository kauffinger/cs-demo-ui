// A small Chrome DevTools Protocol client, and Chromium launched the way check-memory.mjs needs it. Playwright pins
// its pages to "visible" (focus emulation), so hidden-tab runs drive a tab through this client alone.
import { spawn } from "node:child_process";
import { mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { chromium } from "playwright";

const ARGS = [
  "--headless=new",
  "--no-sandbox",
  "--no-first-run",
  "--no-default-browser-check",
  "--disable-background-networking",
  "--disable-component-update",
  "--disable-sync",
  "--disable-features=Translate,MediaRouter,OptimizationHints",
  "--password-store=basic",
  "--enable-unsafe-swiftshader",
  "--autoplay-policy=no-user-gesture-required",
];

/** Chromium with a DevTools endpoint and a throwaway profile. */
// Browsers still open when this process ends, by an error or Ctrl+C: closed, so none keeps rendering on its own.
const open = new Set();
const closeAll = () => {
  for (const p of open) p.kill();
};
process.on("exit", closeAll);
for (const sig of ["SIGINT", "SIGTERM", "SIGHUP"]) {
  process.on(sig, () => {
    closeAll();
    process.exit(130);
  });
}

export async function launch({ width = 1280, height = 720, bfcache = true } = {}) {
  const dir = mkdtempSync(join(tmpdir(), "check-memory-"));
  const args = [...ARGS, `--window-size=${width},${height}`, `--user-data-dir=${dir}`, "--remote-debugging-port=0", "about:blank"];
  if (!bfcache) args.unshift("--disable-back-forward-cache");
  const proc = spawn(chromium.executablePath(), args, { stdio: ["ignore", "ignore", "pipe"] });
  open.add(proc);
  proc.on("exit", () => open.delete(proc));
  let log = "";
  const ws = await new Promise((resolve, reject) => {
    const timer = setTimeout(() => reject(new Error(`Chromium gave no DevTools endpoint:\n${log}`)), 30000);
    proc.stderr.on("data", (d) => {
      log = (log + d).slice(-8000);
      const m = /DevTools listening on (ws:\S+)/.exec(log);
      if (m) {
        clearTimeout(timer);
        resolve(m[1]);
      }
    });
    proc.on("exit", (code) => reject(new Error(`Chromium exited (${code}):\n${log}`)));
  });
  return {
    proc,
    ws,
    async close() {
      proc.kill();
      await new Promise((r) => (proc.exitCode !== null ? r() : proc.once("exit", r)));
      try {
        rmSync(dir, { recursive: true, force: true, maxRetries: 10, retryDelay: 200 });
      } catch {
        // A child process still writing into it: the profile stays in the temp folder.
      }
    },
  };
}

export class Cdp {
  static async connect(url) {
    const ws = new WebSocket(url);
    await new Promise((resolve, reject) => {
      ws.onopen = resolve;
      ws.onerror = reject;
    });
    return new Cdp(ws);
  }

  constructor(ws) {
    this.ws = ws;
    this.id = 0;
    this.pending = new Map();
    this.handlers = new Map();
    ws.onmessage = (m) => {
      const msg = JSON.parse(m.data);
      if (msg.id !== undefined) {
        const p = this.pending.get(msg.id);
        this.pending.delete(msg.id);
        if (msg.error) p?.reject(new Error(`${p.method}: ${msg.error.message}`));
        else p?.resolve(msg.result);
        return;
      }
      for (const fn of this.handlers.get(`${msg.sessionId ?? ""}|${msg.method}`) ?? []) fn(msg.params);
    };
  }

  send(method, params = {}, sessionId) {
    const id = ++this.id;
    return new Promise((resolve, reject) => {
      this.pending.set(id, { resolve, reject, method });
      this.ws.send(JSON.stringify({ id, method, params, sessionId }));
    });
  }

  on(event, fn, sessionId) {
    const key = `${sessionId ?? ""}|${event}`;
    if (!this.handlers.has(key)) this.handlers.set(key, new Set());
    this.handlers.get(key).add(fn);
  }

  off(event, fn, sessionId) {
    this.handlers.get(`${sessionId ?? ""}|${event}`)?.delete(fn);
  }

  /** A new tab, attached, with a session-scoped send/on/off. */
  async tab(url = "about:blank") {
    const { targetId } = await this.send("Target.createTarget", { url });
    const { sessionId } = await this.send("Target.attachToTarget", { targetId, flatten: true });
    return {
      targetId,
      send: (m, p) => this.send(m, p, sessionId),
      on: (e, fn) => this.on(e, fn, sessionId),
      off: (e, fn) => this.off(e, fn, sessionId),
      activate: () => this.send("Target.activateTarget", { targetId }),
      close: () => this.send("Target.closeTarget", { targetId }),
    };
  }

  close() {
    this.ws.close();
  }
}

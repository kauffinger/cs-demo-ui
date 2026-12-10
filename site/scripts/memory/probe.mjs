// Measurements for check-memory.mjs: a page's counters after garbage collection, its live Web Audio nodes, and the
// memory and CPU time of Chromium's processes. Works on any CDP session with send() and on().
import { createWriteStream, readFileSync, readdirSync } from "node:fs";

export const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

/** Live Web Audio nodes and contexts, from the WebAudio domain's events. */
export class AudioCount {
  constructor(cdp) {
    this.nodes = new Map();
    this.contexts = new Set();
    this.created = 0;
    this.destroyed = 0;
    cdp.on("WebAudio.contextCreated", ({ context }) => this.contexts.add(context.contextId));
    cdp.on("WebAudio.contextWillBeDestroyed", ({ contextId }) => {
      this.contexts.delete(contextId);
      for (const [id, n] of this.nodes) if (n.context === contextId) this.nodes.delete(id);
    });
    // A document that goes takes its contexts and nodes along, with no event for either: a new document starts the
    // count again. (The harness's browser has no back/forward cache, so the old document is gone.)
    cdp.on("Page.frameNavigated", ({ frame }) => {
      if (frame.parentId) return;
      this.contexts.clear();
      this.nodes.clear();
    });
    cdp.on("WebAudio.audioNodeCreated", ({ node }) => {
      this.created++;
      this.nodes.set(node.nodeId, { type: node.nodeType, context: node.contextId, at: Date.now() });
    });
    cdp.on("WebAudio.audioNodeWillBeDestroyed", ({ nodeId }) => {
      this.destroyed++;
      this.nodes.delete(nodeId);
    });
  }
  byType() {
    const out = {};
    for (const { type } of this.nodes.values()) out[type] = (out[type] ?? 0) + 1;
    return out;
  }
  /** Nodes alive that were made more than `ms` ago. A sound's nodes go within seconds, so with music playing this
   *  counts the lasting graph (output chain, beds) and anything leaked; the plain count moves with the beat. */
  older(ms) {
    const before = Date.now() - ms;
    let n = 0;
    for (const { at } of this.nodes.values()) if (at < before) n++;
    return n;
  }
}

export async function enable(cdp) {
  await cdp.send("Performance.enable", { timeDomain: "threadTicks" });
  await cdp.send("HeapProfiler.enable");
  await cdp.send("WebAudio.enable");
  await cdp.send("Page.enable"); // AudioCount's navigations
}

/** Two full garbage collections with a pause between, so finalizers and Web Audio's deferred deletes run. */
export async function collect(cdp) {
  await cdp.send("HeapProfiler.collectGarbage");
  await sleep(300);
  await cdp.send("HeapProfiler.collectGarbage");
  await sleep(300);
}

export async function metrics(cdp) {
  const { metrics: list } = await cdp.send("Performance.getMetrics");
  const m = Object.fromEntries(list.map((x) => [x.name, x.value]));
  return {
    heapUsed: m.JSHeapUsedSize,
    heapTotal: m.JSHeapTotalSize,
    nodes: m.Nodes,
    listeners: m.JSEventListeners,
    documents: m.Documents,
    frames: m.Frames,
    taskSeconds: m.TaskDuration,
    scriptSeconds: m.ScriptDuration,
  };
}

export async function evaluate(cdp, expression) {
  const r = await cdp.send("Runtime.evaluate", { expression, returnByValue: true, awaitPromise: true });
  if (r.exceptionDetails) throw new Error(`${expression}: ${r.exceptionDetails.exception?.description ?? r.exceptionDetails.text}`);
  return r.result.value;
}

const TICK = 100; // USER_HZ on Linux

/** Chromium's processes under `root`: type, resident memory and CPU seconds. Linux only (reads /proc). */
export function processes(root) {
  if (process.platform !== "linux" || !root) return null;
  const parent = new Map();
  for (const d of readdirSync("/proc")) {
    if (!/^\d+$/.test(d)) continue;
    try {
      const stat = readFileSync(`/proc/${d}/stat`, "utf8");
      const rest = stat.slice(stat.lastIndexOf(")") + 2).split(" ");
      parent.set(Number(d), { ppid: Number(rest[1]), cpu: (Number(rest[11]) + Number(rest[12])) / TICK });
    } catch {
      // gone
    }
  }
  const mine = new Set([root]);
  let grew = true;
  while (grew) {
    grew = false;
    for (const [pid, p] of parent)
      if (!mine.has(pid) && mine.has(p.ppid)) {
        mine.add(pid);
        grew = true;
      }
  }
  const out = [];
  for (const pid of mine) {
    try {
      // Zygote children rewrite their title into one space-separated string.
      const cmd = readFileSync(`/proc/${pid}/cmdline`, "utf8").split(/[\0 ]/);
      const type = cmd.find((a) => a.startsWith("--type="))?.slice(7) ?? "browser";
      const sub = cmd.find((a) => a.startsWith("--utility-sub-type="))?.slice(19);
      const rss = Number(/VmRSS:\s+(\d+)/.exec(readFileSync(`/proc/${pid}/status`, "utf8"))?.[1] ?? 0) * 1024;
      // PSS splits shared pages between the processes that map them, so it adds up across processes; RSS doesn't.
      let pss = 0;
      try {
        pss = Number(/Pss:\s+(\d+)/.exec(readFileSync(`/proc/${pid}/smaps_rollup`, "utf8"))?.[1] ?? 0) * 1024;
      } catch {
        // not readable
      }
      out.push({ pid, type: sub ? `utility ${sub}` : type, rss, pss, cpu: parent.get(pid)?.cpu ?? 0 });
    } catch {
      // gone
    }
  }
  const renderers = out.filter((p) => p.type === "renderer").sort((a, b) => b.rss - a.rss);
  const gpu = out.find((p) => p.type === "gpu-process");
  const audio = out.find((p) => /audio/i.test(p.type));
  return {
    renderer: renderers[0] ?? null,
    gpu: gpu ?? null,
    audio: audio ?? null,
    totalPss: out.reduce((s, p) => s + p.pss, 0),
    totalCpu: out.reduce((s, p) => s + p.cpu, 0),
  };
}

/** One measurement of a page: counters after GC, Web Audio, and the processes. */
export async function sample(cdp, audio, root, extra = "null") {
  await collect(cdp);
  const cap = await evaluate(cdp, extra);
  // The page's counts and CDP's metrics come from two calls; a sound scheduled between them would put the listener
  // count and the page's onended count out of step, so the pair is read again until they bracket the same state.
  let page;
  let m;
  for (let i = 0; i < 5; i++) {
    page = await evaluate(cdp, "window.__h ? window.__h.snapshot() : null");
    m = await metrics(cdp);
    const again = await evaluate(cdp, "window.__h ? window.__h.snapshot().audioListeners : null");
    if (again === (page?.audioListeners ?? null)) break;
  }
  // What a leak holds is in every reading after GC; what is in flight (a bolt, a sound) is in some. The lowest of
  // three readings, a second apart, leaves out most of the latter.
  const heapReadings = [m.heapUsed];
  for (let i = 0; i < 2; i++) {
    await sleep(1000);
    await collect(cdp);
    heapReadings.push((await metrics(cdp)).heapUsed);
  }
  const timeline = await evaluate(cdp, "window.__h?.timeline ? window.__h.timeline() : null");
  const proc = processes(root);
  return {
    at: Date.now(),
    ...m,
    timeline,
    heapUsed: Math.min(...heapReadings),
    heapReadings,
    page,
    cap,
    audioNodes: audio.nodes.size,
    audioNodesOld: audio.older(30000),
    audioByType: audio.byType(),
    audioContexts: audio.contexts.size,
    audioCreated: audio.created,
    proc,
  };
}

/** Writes a heap snapshot to `file`. */
export async function heapSnapshot(cdp, file) {
  await collect(cdp);
  const out = createWriteStream(file);
  const onChunk = ({ chunk }) => out.write(chunk);
  cdp.on("HeapProfiler.addHeapSnapshotChunk", onChunk);
  await cdp.send("HeapProfiler.takeHeapSnapshot", { reportProgress: false, captureNumericValue: false });
  cdp.off?.("HeapProfiler.addHeapSnapshotChunk", onChunk);
  await new Promise((r) => out.end(r));
}

/** Objects per constructor in a heap snapshot, and the newest node id. */
export function heapSummary(file) {
  const snap = JSON.parse(readFileSync(file, "utf8"));
  const f = snap.snapshot.meta.node_fields;
  const types = snap.snapshot.meta.node_types[0];
  const n = f.length;
  const [iType, iName, iId, iSize] = ["type", "name", "id", "self_size"].map((k) => f.indexOf(k));
  const by = new Map();
  const nodes = snap.nodes;
  for (let i = 0; i < nodes.length; i += n) {
    const type = types[nodes[i + iType]];
    if (type === "synthetic" || type === "hidden" || type === "code") continue;
    const name = type === "string" || type === "concatenated string" || type === "sliced string" ? "(string)" : snap.strings[nodes[i + iName]];
    const key = `${type} ${name.slice(0, 80)}`;
    const e = by.get(key) ?? { count: 0, size: 0, ids: [] };
    e.count++;
    e.size += nodes[i + iSize];
    e.ids.push(nodes[i + iId]);
    by.set(key, e);
  }
  return by;
}

/** What grew between two snapshots, and what was allocated after the first and is still alive in the second. */
export function heapDiff(fileA, fileB, top = 15) {
  const a = heapSummary(fileA);
  const b = heapSummary(fileB);
  let maxA = 0;
  for (const e of a.values()) for (const id of e.ids) if (id > maxA) maxA = id;
  const rows = [];
  for (const [key, eb] of b) {
    const ea = a.get(key) ?? { count: 0, size: 0 };
    const newer = eb.ids.filter((id) => id > maxA).length;
    rows.push({ key, count: eb.count - ea.count, size: eb.size - ea.size, newer });
  }
  for (const [key, ea] of a) if (!b.has(key)) rows.push({ key, count: -ea.count, size: -ea.size, newer: 0 });
  const total = (m) => [...m.values()].reduce((s, e) => ({ count: s.count + e.count, size: s.size + e.size }), { count: 0, size: 0 });
  return {
    before: total(a),
    after: total(b),
    byCount: [...rows].sort((x, y) => y.count - x.count).slice(0, top),
    bySize: [...rows].sort((x, y) => y.size - x.size).slice(0, top),
    newest: [...rows].sort((x, y) => y.newer - x.newer).slice(0, top),
  };
}

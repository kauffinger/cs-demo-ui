// The report page's worker: reads the dropped demo here, off the page's thread. The demo's bytes go to the two
// WebAssembly modules and nowhere else; the only requests are for the modules themselves, from this site.
import { notADemo, openRules, readHistory } from "./reader.js";
import type { FromWorker, ToWorker } from "./types";

// Not in TypeScript's DOM types: workers only.
declare const FileReaderSync: new () => { readAsArrayBuffer(blob: Blob): ArrayBuffer };

const base = "/report/";
const say = (message: FromWorker) => postMessage(message);

let modules: Promise<{ history: WebAssembly.Module; rules: WebAssembly.Module; Go: new () => unknown }> | null = null;
let rules: Awaited<ReturnType<typeof openRules>> | null = null;

async function compile(name: string) {
  const response = await fetch(base + name);
  if (!response.ok) throw new Error(`${name}: ${response.status}`);
  return WebAssembly.compileStreaming(response);
}

function load() {
  modules ??= (async () => {
    const exec = base + "wasm_exec.js";
    await import(/* @vite-ignore */ exec);
    const [history, rulesModule] = await Promise.all([compile("history.wasm"), compile("rules.wasm")]);
    return { history, rules: rulesModule, Go: (globalThis as unknown as { Go: new () => unknown }).Go };
  })();
  return modules;
}

async function read(file: File) {
  rules = null;
  const sync = new FileReaderSync();
  const source = {
    size: file.size,
    name: file.name,
    read: (offset: number, length: number) => new Uint8Array(sync.readAsArrayBuffer(file.slice(offset, offset + length))),
  };
  const wrong = notADemo(source.read(0, 16));
  if (wrong) return say({ type: "error", message: wrong, detail: "" });

  let loaded;
  try {
    loaded = await load();
  } catch (error) {
    modules = null;
    return say({ type: "error", message: "The reader couldn't be loaded. Reload the page and try again.", detail: String(error) });
  }
  const started = performance.now();
  let last = 0;
  try {
    const { history, isCutShort } = await readHistory(source, loaded.history, loaded.Go, (done, total) => {
      const now = performance.now();
      if (now - last > 100 || done === total) {
        last = now;
        say({ type: "progress", done, total });
      }
    });
    rules = await openRules(loaded.rules, history);
    const seconds = (performance.now() - started) / 1000;
    say({ type: "demo", demo: rules.demo(), isCutShort, seconds, historyBytes: history.length });
  } catch (error) {
    const detail = (error instanceof Error ? error.message : String(error)).split("\n")[0];
    say({ type: "error", message: "This demo can't be read.", detail });
  }
}

onmessage = (event: MessageEvent<ToWorker>) => {
  const message = event.data;
  if (message.type === "file") {
    void read(message.file);
  } else if (message.type === "player" && rules) {
    say({ type: "player", index: message.index, report: rules.player(message.index) });
  } else if (message.type === "all" && rules) {
    say({ type: "all", text: rules.allText() });
  }
};

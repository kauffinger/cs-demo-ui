// Runs the two WebAssembly builds of tools/webreport on a demo: history.wasm (the Go reader) writes the history
// file, rules.wasm (the plugin's shot index, the launcher's summary) reads it. Plain JavaScript, so the page's
// worker and tools/webreport/check.mjs run the same code. Nothing here makes a network call.

/**
 * @typedef {{ size: number, name: string, read: (offset: number, length: number) => Uint8Array }} DemoSource
 * @typedef {{ history: Uint8Array, isCutShort: boolean }} HistoryResult
 */

/** Why a file isn't a CS2 demo, from its first bytes; "" when it is one. */
export function notADemo(/** @type {Uint8Array} */ head) {
  const text = String.fromCharCode(...head.subarray(0, 8));
  if (text.startsWith("PBDEMS2")) return "";
  if (text.startsWith("HL2DEMO")) return "This is a CS:GO demo. The report reads CS2 demos.";
  const compressed =
    (head[0] === 0x1f && head[1] === 0x8b) ||
    (head[0] === 0x28 && head[1] === 0xb5 && head[2] === 0x2f && head[3] === 0xfd) ||
    text.startsWith("BZh") ||
    text.startsWith("Rar!") ||
    text.startsWith("PK");
  return compressed ? "This file is compressed. Unpack it and drop the .dem inside." : "This isn't a CS2 demo.";
}

/**
 * Reads a demo into its history file (docs/history.md).
 * @param {DemoSource} source
 * @param {WebAssembly.Module} module history.wasm
 * @param {new () => any} Go wasm_exec.js's class
 * @param {(done: number, total: number) => void} [onProgress]
 * @returns {Promise<HistoryResult>}
 */
export async function readHistory(source, module, Go, onProgress) {
  /** @type {Uint8Array[]} */
  const chunks = [];
  let total = 0;
  /** @type {any} */
  const page = {
    size: source.size,
    name: source.name,
    read(/** @type {number} */ offset, /** @type {number} */ length) {
      const bytes = source.read(offset, length);
      if (onProgress) onProgress(Math.min(offset + bytes.length, source.size), source.size);
      return bytes;
    },
    write(/** @type {Uint8Array} */ bytes) {
      chunks.push(bytes);
      total += bytes.length;
    },
  };
  const go = new Go();
  const instance = await WebAssembly.instantiate(module, go.importObject);
  /** @type {any} */ (globalThis).hudHistory = page;
  try {
    await go.run(instance);
  } finally {
    delete (/** @type {any} */ (globalThis).hudHistory);
  }
  if (page.error) throw new Error(page.error);
  if (total === 0) throw new Error("the reader stopped before the end");
  const history = new Uint8Array(total);
  let at = 0;
  for (const chunk of chunks) {
    history.set(chunk, at);
    at += chunk.length;
  }
  return { history, isCutShort: page.isCutShort === true };
}

const ENOSYS = 52;
const EBADF = 8;
const ENOENT = 44;
const ROOT_FD = 3;
const FILE_NAME = "history";

/**
 * The few WASI calls rules.wasm's fopen and fread make, over one file held in memory.
 * @param {Uint8Array} file
 * @param {() => WebAssembly.Memory} memory
 */
export function wasiFor(file, memory) {
  /** @type {Map<number, number>} fd to position */
  const open = new Map();
  let nextFd = ROOT_FD + 1;
  const view = () => new DataView(memory().buffer);
  const bytes = () => new Uint8Array(memory().buffer);
  const calls = {
    fd_prestat_get(/** @type {number} */ fd, /** @type {number} */ out) {
      if (fd !== ROOT_FD) return EBADF;
      view().setUint8(out, 0);
      view().setUint32(out + 4, 1, true);
      return 0;
    },
    fd_prestat_dir_name(/** @type {number} */ fd, /** @type {number} */ out, /** @type {number} */ length) {
      if (fd !== ROOT_FD) return EBADF;
      if (length > 0) bytes()[out] = "/".charCodeAt(0);
      return 0;
    },
    fd_fdstat_get(/** @type {number} */ fd, /** @type {number} */ out) {
      const type = fd === ROOT_FD ? 3 : open.has(fd) ? 4 : fd <= 2 ? 2 : -1;
      if (type < 0) return EBADF;
      const v = view();
      v.setUint8(out, type);
      v.setUint16(out + 2, 0, true);
      v.setBigUint64(out + 8, 0xffffffffffffffffn, true);
      v.setBigUint64(out + 16, 0xffffffffffffffffn, true);
      return 0;
    },
    fd_filestat_get(/** @type {number} */ fd, /** @type {number} */ out) {
      if (!open.has(fd)) return EBADF;
      bytes().fill(0, out, out + 64);
      view().setUint8(out + 16, 4);
      view().setBigUint64(out + 32, BigInt(file.length), true);
      return 0;
    },
    path_open(
      /** @type {number} */ dir,
      /** @type {number} */ _dirFlags,
      /** @type {number} */ path,
      /** @type {number} */ pathLength,
      /** @type {number} */ _openFlags,
      /** @type {bigint} */ _rights,
      /** @type {bigint} */ _inherited,
      /** @type {number} */ _fdFlags,
      /** @type {number} */ out,
    ) {
      if (dir !== ROOT_FD) return EBADF;
      const name = new TextDecoder().decode(bytes().subarray(path, path + pathLength));
      if (name !== FILE_NAME) return ENOENT;
      open.set(nextFd, 0);
      view().setUint32(out, nextFd++, true);
      return 0;
    },
    fd_read(/** @type {number} */ fd, /** @type {number} */ iovs, /** @type {number} */ count, /** @type {number} */ out) {
      let position = open.get(fd);
      if (position === undefined) return EBADF;
      let read = 0;
      for (let i = 0; i < count; i++) {
        const to = view().getUint32(iovs + 8 * i, true);
        const length = view().getUint32(iovs + 8 * i + 4, true);
        const piece = file.subarray(position, Math.min(position + length, file.length));
        bytes().set(piece, to);
        position += piece.length;
        read += piece.length;
        if (piece.length < length) break;
      }
      open.set(fd, position);
      view().setUint32(out, read, true);
      return 0;
    },
    fd_seek(/** @type {number} */ fd, /** @type {bigint} */ offset, /** @type {number} */ whence, /** @type {number} */ out) {
      const position = open.get(fd);
      if (position === undefined) return EBADF;
      const from = whence === 0 ? 0 : whence === 1 ? position : file.length;
      const next = from + Number(offset);
      if (next < 0) return 28;
      open.set(fd, next);
      view().setBigUint64(out, BigInt(next), true);
      return 0;
    },
    fd_close(/** @type {number} */ fd) {
      return open.delete(fd) ? 0 : EBADF;
    },
    fd_write(/** @type {number} */ _fd, /** @type {number} */ iovs, /** @type {number} */ count, /** @type {number} */ out) {
      let written = 0;
      for (let i = 0; i < count; i++) written += view().getUint32(iovs + 8 * i + 4, true);
      view().setUint32(out, written, true);
      return 0;
    },
    environ_sizes_get(/** @type {number} */ count, /** @type {number} */ size) {
      view().setUint32(count, 0, true);
      view().setUint32(size, 0, true);
      return 0;
    },
    environ_get: () => 0,
    args_sizes_get(/** @type {number} */ count, /** @type {number} */ size) {
      view().setUint32(count, 0, true);
      view().setUint32(size, 0, true);
      return 0;
    },
    args_get: () => 0,
    clock_time_get(/** @type {number} */ _id, /** @type {bigint} */ _precision, /** @type {number} */ out) {
      view().setBigUint64(out, 0n, true);
      return 0;
    },
    proc_exit(/** @type {number} */ code) {
      throw new Error(`rules.wasm exited with ${code}`);
    },
  };
  return new Proxy(calls, { get: (target, name) => Reflect.get(target, name) ?? (() => ENOSYS) });
}

/**
 * Opens a history file with rules.wasm. Each call returns parsed JSON (tools/webreport/report.cpp).
 * @param {WebAssembly.Module} module rules.wasm
 * @param {Uint8Array} history
 */
export async function openRules(module, history) {
  /** @type {WebAssembly.Instance} */
  let instance;
  const memory = () => /** @type {WebAssembly.Memory} */ (instance.exports.memory);
  instance = await WebAssembly.instantiate(module, { wasi_snapshot_preview1: wasiFor(history, memory) });
  /** @type {any} */
  const rules = instance.exports;
  rules._initialize();
  const text = () => new TextDecoder().decode(new Uint8Array(memory().buffer, rules.report_text(), rules.report_text_size()));
  if (!rules.report_open()) throw new Error(`the history file ${text()}`);
  return {
    demo() {
      rules.report_demo();
      return JSON.parse(text());
    },
    player(/** @type {number} */ index) {
      rules.report_player(index);
      return JSON.parse(text());
    },
    /** Every player's report, as report-native prints it: what the equality check compares. */
    allText() {
      rules.report_all();
      return text();
    },
  };
}

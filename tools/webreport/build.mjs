#!/usr/bin/env node
// Builds what the site's report page runs in the browser, reproducibly:
//
//   history.wasm   tools/history (Go), the reader hud-history.exe is, without network code
//   rules.wasm     the plugin's shot index and the launcher's summary (C++), with report.cpp
//   wasm_exec.js   Go's loader for history.wasm, from the pinned toolchain
//
//   node tools/webreport/build.mjs [--out DIR] [--if-missing]
//
// Default output: site/public/report. Needs Go on the PATH (it fetches the pinned toolchain) and, the first time,
// the network for wasi-sdk (the pinned release, checked by SHA-256).
import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(here, "..", "..");
const args = process.argv.slice(2);
const outAt = args.indexOf("--out");
const out = path.resolve(outAt >= 0 ? args[outAt + 1] : path.join(root, "site", "public", "report"));
const names = ["history.wasm", "rules.wasm", "wasm_exec.js"];

if (args.includes("--if-missing") && names.every((name) => fs.existsSync(path.join(out, name)))) {
  process.exit(0);
}

function pin(name) {
  const line = fs
    .readFileSync(path.join(root, "tools", "pins.txt"), "utf8")
    .split("\n")
    .find((l) => l.split("=")[0].trim() === name);
  if (!line) throw new Error(`tools/pins.txt has no ${name}`);
  return line.slice(line.indexOf("=") + 1).trim();
}

const sha256 = (file) => createHash("sha256").update(fs.readFileSync(file)).digest("hex");

function run(command, commandArgs, options = {}) {
  return execFileSync(command, commandArgs, { encoding: "utf8", stdio: ["ignore", "pipe", "inherit"], ...options });
}

// history.wasm: the steps of tools/history/build.ps1, for GOOS=js.
function buildHistory() {
  const history = path.join(root, "tools", "history");
  const toolchain = pin("go_toolchain");
  const parserModule = "github.com/markus-wa/demoinfocs-golang/v6";
  // NewParser's check for a CSTV broadcast reader links net/http: cut it from a copy of parser.go.
  const parserSha256 = "cfa9210066c7358fef1f4938fa5b460c425a3abf726dc2bc6b4fe714f63eed31";
  const cut = [
    '\t"github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/cstv"\n',
    "\tif _, ok := demostream.(*cstv.Reader); ok {\n\t\tcfg.Format = config.FormatCSTVBroadcast\n\t}\n\n",
  ];
  if (!fs.readFileSync(path.join(history, "build.ps1"), "utf8").includes(parserSha256)) {
    throw new Error("tools/history/build.ps1 patches another parser.go: bring build.mjs in line");
  }
  const env = {
    ...process.env,
    GOTOOLCHAIN: toolchain,
    CGO_ENABLED: "0",
    GOOS: "js",
    GOARCH: "wasm",
    GOWASM: "",
    GOFLAGS: "-mod=readonly",
    GOEXPERIMENT: "",
  };
  const go = (...goArgs) => run("go", goArgs, { cwd: history, env }).trim();
  const version = go("env", "GOVERSION");
  if (version !== toolchain) throw new Error(`Go is ${version}, not ${toolchain}`);
  go("mod", "download");
  go("mod", "verify");

  const work = path.join(root, "out", "obj", "webreport");
  const copy = path.join(work, "demoinfocs-golang");
  fs.rmSync(copy, { recursive: true, force: true });
  fs.mkdirSync(work, { recursive: true });
  fs.cpSync(go("list", "-m", "-f", "{{.Dir}}", parserModule), copy, { recursive: true });
  const parser = path.join(copy, "pkg", "demoinfocs", "parser.go");
  fs.chmodSync(path.dirname(parser), 0o755);
  fs.chmodSync(parser, 0o644);
  if (sha256(parser) !== parserSha256) {
    throw new Error(`${parser} has SHA-256 ${sha256(parser)}, not ${parserSha256}: check the patch for this version`);
  }
  let text = fs.readFileSync(parser, "utf8");
  for (const piece of cut) {
    const at = text.indexOf(piece);
    if (at < 0 || text.indexOf(piece, at + 1) >= 0) throw new Error(`parser.go doesn't hold this exactly once: ${piece}`);
    text = text.slice(0, at) + text.slice(at + piece.length);
  }
  fs.writeFileSync(parser, text);
  const modFile = path.join(work, "go.mod");
  // Relative: Go's build info records the replacement's path.
  const replacement = path.relative(history, copy).split(path.sep).join("/");
  const mod = fs.readFileSync(path.join(history, "go.mod"), "utf8").trimEnd();
  fs.writeFileSync(modFile, `${mod}\n\nreplace ${parserModule} => ${replacement}\n`);
  fs.copyFileSync(path.join(history, "go.sum"), path.join(work, "go.sum"));

  const network = go("list", `-modfile=${modFile}`, "-deps", ".")
    .split("\n")
    .filter((p) => p === "net" || p.startsWith("net/") || p.endsWith("/cstv"));
  if (network.length) throw new Error(`history.wasm would contain network code: ${network.join(", ")}`);

  go("build", `-modfile=${modFile}`, "-trimpath", "-buildvcs=false", "-ldflags=-s -w -buildid=", "-o", path.join(out, "history.wasm"), ".");
  fs.copyFileSync(path.join(go("env", "GOROOT"), "lib", "wasm", "wasm_exec.js"), path.join(out, "wasm_exec.js"));
}

// wasi-sdk: clang with a C++ library for WebAssembly.
function wasiSdk() {
  const version = pin("wasi_sdk");
  const arch = { x64: "x86_64", arm64: "arm64" }[os.arch()];
  const system = { linux: "linux", darwin: "macos", win32: "windows" }[os.platform()];
  if (!arch || !system) throw new Error(`no wasi-sdk for ${os.platform()} ${os.arch()}`);
  const name = `wasi-sdk-${version}-${arch}-${system}`;
  const tools = path.join(root, "out", "tools");
  const folder = path.join(tools, name);
  const clang = path.join(folder, "bin", os.platform() === "win32" ? "clang++.exe" : "clang++");
  if (fs.existsSync(clang)) return clang;

  const expected = pin(`wasi_sdk_sha256_${arch}_${system}`);
  const archive = path.join(tools, `${name}.tar.gz`);
  const url = `https://github.com/WebAssembly/wasi-sdk/releases/download/wasi-sdk-${version.split(".")[0]}/${name}.tar.gz`;
  fs.mkdirSync(tools, { recursive: true });
  console.log(`fetching ${url}`);
  run("curl", ["-fsSL", "--retry", "3", "-o", archive, url]);
  if (sha256(archive) !== expected) {
    const got = sha256(archive);
    fs.rmSync(archive);
    throw new Error(`${name}.tar.gz has SHA-256 ${got}, not ${expected}`);
  }
  // Windows' own tar: Git Bash's GNU tar, if first on the PATH, takes the "C:" of a path for a remote host.
  const tar = os.platform() === "win32" ? path.join(process.env.SystemRoot ?? "C:\\Windows", "System32", "tar.exe") : "tar";
  run(tar, ["-xzf", archive, "-C", tools]);
  fs.rmSync(archive);
  if (!fs.existsSync(clang)) throw new Error(`${clang} isn't in the archive`);
  return clang;
}

// The sources report.cpp needs: the tests build them from the same files.
const plugin = "plugin/cs2-server-plugin";
export const ruleSources = [
  "tools/webreport/report.cpp",
  `${plugin}/hud_shot_index.cpp`,
  `${plugin}/hud_kills.cpp`,
  `${plugin}/hud_recovery.cpp`,
  `${plugin}/hud_game_shot.cpp`,
  `${plugin}/hud_shots.cpp`,
  `${plugin}/hud_history_file.cpp`,
  `${plugin}/hud_history_store.cpp`,
  `${plugin}/hud_speed_history.cpp`,
  `${plugin}/hud_panel_model.cpp`,
  `${plugin}/hud_weapon.cpp`,
  "launcher/core/summary.cpp",
  "launcher/core/window_model.cpp",
  "launcher/core/events.cpp",
  "shared/text.cpp",
];
export const ruleFlags = [
  "-std=c++20",
  "-O2",
  "-DNDEBUG",
  "-Wall",
  "-Wextra",
  "-Werror",
  "-Wno-unknown-pragmas",
  `-I${plugin}`,
  "-Ilauncher/core",
  "-Ishared",
  "-Itools/webreport",
];

function buildRules() {
  // Paths relative to the repository, so no folder name reaches the binary.
  run(
    wasiSdk(),
    [
      "--target=wasm32-wasip1",
      "-mexec-model=reactor",
      "-fno-exceptions",
      ...ruleFlags,
      ...ruleSources,
      "tools/webreport/wasm_main.cpp",
      "-Wl,--strip-all",
      "-o",
      path.relative(root, path.join(out, "rules.wasm")),
    ],
    { cwd: root },
  );
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  fs.mkdirSync(out, { recursive: true });
  buildHistory();
  buildRules();
  for (const name of names) {
    const file = path.join(out, name);
    console.log(`${file}  ${fs.statSync(file).size.toLocaleString("en-US")} bytes  ${sha256(file)}`);
  }
}

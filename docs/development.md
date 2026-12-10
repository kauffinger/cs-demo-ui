# Development

Building, checking and releasing cs-demo-ui. For using it: [README](../README.md) and [how-to-use.md](how-to-use.md).

## Build (Windows)

Needs Visual Studio 2026 or Build Tools with the C++ desktop workload (toolset v145), Go 1.21+ (it fetches the Go toolchain pinned in [`tools/pins.txt`](../tools/pins.txt)) and Python 3.

```bash
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build.ps1
```

It fetches missing submodules, builds the plugin, the CS:GO plugin, the history reader, the launcher and the unit tests in that order, and runs the tests. CI runs the same script. `-Ci` adds every check CI runs, `-Clean` rebuilds from nothing, `-Version <x.y.z>` sets the launcher's version, and `-Upstream` builds only the plugin as upstream CSDM builds it.

| Output | Notes |
|---|---|
| `out/plugin-hud-Release/server.dll` | The plugin. |
| `out/csgo-plugin-Release/hud-csgo.dll` | The CS:GO plugin ([csgo-plugin/README.md](../csgo-plugin/README.md)). |
| `out/history/hud-history.exe` | History reader. Same bytes on any machine. Built without the demo parser's network code; the build fails if any is left ([`tools/history/build.ps1`](../tools/history/build.ps1)). |
| `out/launcher-Release/hud-launcher.exe` | Launcher, with copies of the three files above. Accepts only those builds: rebuild it after any of them changes. |
| `out/launcher-Release/cs-demo-ui.exe` | The launcher's window. Runs only the `hud-launcher.exe` it was built with. |
| `out/plugin-upstream-Release/` | With `-Upstream`: upstream CSDM's behaviour, for comparison. |

Build settings: [`hud.props`](../plugin/cs2-server-plugin/hud.props). Our C++ (plugin `hud_*` files, launcher and its window, tests, `hud_preview`) builds at `/W4` with warnings as errors; upstream's files keep their own settings. The unit tests run under AddressSanitizer.

**Formatting** (CI checks it): our files only, with the clang-format pinned in `tools/requirements-format.txt`. `--install` fetches it into `out/clang-format` the first time:

```bash
python -I tools/format.py --install
```

Go code: `gofmt -w`.

| Folder | Contents |
|---|---|
| `plugin/` | Fork of CS Demo Manager's CS2 server plugin (MIT, © AkiVer), with its history. Syncing: [UPSTREAM.md](../UPSTREAM.md). |
| `csgo-plugin/` | The panel in CS:GO: `hud-csgo.dll`. [csgo-plugin/README.md](../csgo-plugin/README.md). |
| `launcher/` | `hud-launcher.exe`: installs the plugin for one `-insecure` session, then removes it; `cs-demo-ui.exe` (`launcher/window/`), its window. [launcher/README.md](../launcher/README.md). |
| `shared/` | What the plugin and the launcher both use: the names and log lines they agree on (`hud_contract.h`), `gameinfo.gi` editing, the kill sheet's file, Windows file and text helpers. |
| `site/` | The website: Astro, Tailwind and one React island (the shot-timing graph). The guide and validation pages render `docs/how-to-use.md` and `docs/validation.md`. `npm ci`, then `npm run dev`; `npm run build` builds the report page's WebAssembly if it's missing (needs Go), then writes `site/dist`; Cloudflare Workers Builds deploys it from `main` with `npx wrangler deploy` (`site/wrangler.jsonc`). `.npmrc` installs only releases at least 3 days old. |

## Tools

| Tool | Does |
|---|---|
| [`testbench.ps1`](../tools/testbench.ps1) | Installs a local build into a *separate copy* of CS2, plays a demo with `-insecure`, collects the logs, removes everything. Refuses Steam's own install. `-HideField` fakes a field a CS2 update renamed (`HUD_DEV_HIDE_FIELD`, [`hud_fields.h`](../plugin/cs2-server-plugin/hud_fields.h)). |
| [`launcher_safety.ps1`](../tools/launcher_safety.ps1) | Launcher safety tests S1–S3 on that copy; `-Events` runs them as `cs-demo-ui.exe` drives the launcher. |
| [`window_check.ps1`](../tools/window_check.ps1) | `cs-demo-ui.exe` end to end on that copy: every screen and control, a session, timed from input to the frame that shows the result. Screenshots and `report.md` in `out\window-check`. |
| Per-tick logs | `HUD_CSV=1` env var or `hud_csv 1`. Writes next to `cs2.exe`: `hud-ticks.csv` (spectated player, incl. first-shot counts `round_accurate`…`demo_total`), `hud-players.csv`, `hud-shots.csv`, `hud-undrawn.csv`, and in slow motion `hud-frames.csv`. |
| `hud_tests.exe --replay [--spikes] hud-ticks.csv` | Replays a logged run with the networked velocity hidden and scores the position fallback against it, without CS2. |
| `hud_preview` | Draws the panel with the plugin's code offscreen and saves PNGs. Build `tools\hud_preview\hud_preview.vcxproj`; flags at the top of [`hud_preview.cpp`](../tools/hud_preview/hud_preview.cpp). |
| [`tools/history`](../tools/history/main.go) | Builds `hud-history.exe`. `tools/compare_graph.py` checks a graph rebuilt after a seek ([history.md](history.md)). |
| Validation | HUD log vs an independent parser (`tools/reference`, demoinfocs-golang) on [`validation/corpus.json`](../validation/corpus.json): [validation.md](validation.md). |
| Shot report | `python -I tools/shot_report.py manifest.json`: per shot and duel, over the line or not, how early, who won; tables and charts per demo group and player. `tools/watch_list.py` turns chosen duels into a playlist. [shot-report.md](shot-report.md). |
| Weapon speeds | From CS2's weapon data. [`weapons.yml`](../.github/workflows/weapons.yml) checks nightly and proposes changes on `weapons/update`. By hand (commit ≥ 3 days old): `python -I tools/gen_weapon_speeds.py --commit <GameTracking-CS2 sha>`. |
| [`tools/webreport`](../tools/webreport/build.mjs) | The site's report page. `node tools/webreport/build.mjs` builds `history.wasm` (tools/history for the browser, without network code) and `rules.wasm` (the plugin's shot index and the launcher's summary) into `site/public/report`. `npm run build` runs it only when those files are missing: after changing tools/history or the rules, run `npm run build:report`. `node tools/webreport/check.mjs [--browser] a.dem` proves the page equal to the native tools ([validation.md](validation.md), 71). |
| [`third_party.py`](../tools/third_party.py) | Writes `THIRD-PARTY-NOTICES.md` (CI checks it's current) and each release's SBOM. `go-check` checks `hud-history.exe` links exactly the listed Go modules (licences in `tools/history/licences`). |

Example preview:

```bash
hud_preview --game <CS2>\game --csv hud-ticks.csv --backdrop screenshot.png --crop --at 69672 panel.png
```

## Release

Only [`release.yml`](../.github/workflows/release.yml) builds release files, never a local machine.

```bash
git tag v1.0.0
git push origin v1.0.0
```

Or a draft from `main`, tagged on publishing: `gh workflow run release.yml -f version=1.0.0-rc.1`.

The workflow builds everything twice and requires identical binaries, runs the tests, packages zip, symbols, SBOM and `SHA256SUMS.txt`, attests them (public repo only), and saves a **draft**. Review, then publish on GitHub. The zip's `README.txt` is [release-readme.txt](release-readme.txt). Verifying a download: [code-signing.md](code-signing.md).

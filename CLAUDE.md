# cs-demo-ui

A CS2 demo HUD: a counter-strafe panel inside CS Demo Manager's server plugin (a git subtree at `plugin/`), a C++
launcher, and Go/Python demo tools. Accuracy is the product: a change to what the HUD measures ships with proof, a
numbered finding in `docs/validation.md` with its numbers.

## Build and check

- `powershell -NoProfile -ExecutionPolicy Bypass -File tools\build.ps1` builds the plugin, history reader, launcher and
  unit tests, in that order (the launcher embeds the other two's hashes). Add `-Ci` for every CI step before a push,
  and `-Clean` when comparing DLL hashes: only clean builds match CI.
- Linux: `tools/build.sh` builds everything into `out/linux/dist/` and runs the unit tests (`launcher/linux/README.md`).
  A change to code both platforms share needs both builds.
- `python -I tools\format.py` formats our C++ with the pinned clang-format 23. CI fails on unformatted files.
- Our C++ builds at /W4 /WX; the unit tests run under ASan.
- MSVC LTCG may move large statics into .rdata: after a struct grows, check memcpy targets with dumpbin.
- Binaries that depend on the build folder fail release.yml's two builds. MSVC LTCG places a function-local static with
  a run-time initializer by the folder (use file-scope statics; `tools/test_build_folder.py` checks); an anonymous
  namespace's RTTI name, e.g. a lambda in a `std::function`, carries a hash of the path; asserts carry `__FILE__`.

## Conventions

- Commit and push when the user asks. Other sessions edit this checkout at the same time: stage only your own paths,
  hunk by hunk, and leave their files as they are.
- LF line endings. Python writes with `newline="\n"`. `git show > file` under cmd produces CRLF.
- Prose (docs, comments, UI text) is short and plain: only what the reader needs.
- Panel look: CS2's flat Panorama HUD, text and thin lines, no playful styling. The user rejected boxes, rounded cards,
  glows and pills as "Claude UI".

## Windows shell

- Run scripts as files: `powershell -NoProfile -ExecutionPolicy Bypass -File x.ps1`. Under `-File`, `$PSScriptRoot` is
  empty in parameter defaults (set paths in the body), an array parameter arrives as one string (use
  `-Command "& .\x.ps1 -Segments a,b"`), and JSON loses its quotes (pass a file).
- Write scripts with the Write tool, then run them. Bash heredocs and `python -c` mangle backslashes; long inline
  PowerShell breaks on quoting.
- PS 5.1: `ConvertFrom-Json` returns a JSON array as one object (unroll with `| ForEach-Object { $_ }`); `Tee-Object`
  writes UTF-16; `<` redirection doesn't exist.
- PowerShell names ignore case: a `$Settings` parameter and a `$settings` path are one variable.
- Python prints in cp1252: `sys.stdout.reconfigure(encoding="utf-8")` before printing names or log lines.
- A tool call stops at 10 minutes. Start game runs and long jobs in the background and wait with Monitor.

## Game runs

- Every launch of the game needs the user's OK for that run. How to run in-game checks: `tools/ingame/README.md`.
- Don't pipe a script that starts CS2 into `Select-Object` or the like: the game inherits the pipe, and the command
  returns only when CS2 closes.
- Real-launcher runs: point LOCALAPPDATA at a scratch folder (the user's own `%LOCALAPPDATA%\cs-demo-ui` stays
  untouched), feed stdin from a file, pass `-- -sw -width 1600 -height 900`, close CS2 with CloseMainWindow.
- Minidumps: read them with dbghelp from Python (no cdb here).

## CS2 behaviour that cost time

- CS2 calls a convar's change callback with its default at registration, so a default can't signal a user choice.
- A change callback gets CS2's own reference to the convar, not our CConVar object: give each convar its own callback
  rather than comparing addresses. Settings code needs an in-game check; unit tests and golden don't reach it.
- Persistent convars given as launch options (`+fps_max 40`) get saved into the Steam account's shared vcfg.
- The visible toolbar is CS2's; the plugin's own shows only after `csdm_ui`. CS2's play button is
  SetDemoTimeScale(1) + SetPaused(false).
- `spec_player` takes numbers only. A backward `demo_gototick` logs a keyframe tick first, then the target.
- Demos older than build 14089 don't load on current CS2.
- A CS2 update that needs a HUD compat fix can break the demo parser too: also run `hud-history.exe` on a demo
  recorded on the new build (1.41.9.7's `fixed8` fields, finding 62).

## Where things are

`docs/validation.md` (findings and proof), `docs/measurement-spec.md` (what is measured), `docs/history.md` (graph
history after seeks), `docs/shot-report.md`, `docs/how-to-use.md` (user guide), `UPSTREAM.md` (subtree sync). The site's
report page: `tools/webreport` (build and equality check), `site/src/lib/report`.

# hud-launcher

Plays a CS2 or CS:GO demo with the cs-demo-ui HUD: installs the plugin for one session and removes everything it added when the game closes. `hud-launcher --help` lists the options and exit codes.

- `hud-launcher.ini` next to the launcher sets `game`, `csgo`, `player` and `recordings` ([`core/config.h`](core/config.h)); the command line wins.
- `--player` reaches the plugin as `HUD_FOLLOW_PLAYER`. `auto` is the account in `HKCU\Software\Valve\Steam\ActiveProcess\ActiveUser`, or where that reads 0, the last one signed in by Steam's `config\loginusers.vdf`; `none` works as `off`; any case.
- `--settings` is refused while CS2 runs, as CS2 rewrites the file then.
- One session at a time: a play or `--restore` takes the mutex `Local\cs-demo-ui-session` and refuses while another process holds it.

## What it does

1. **Finds CS2** through the registry, `libraryfolders.vdf` (app 730) and `appmanifest_730.acf`.
2. **Refuses to start** when it or Steam runs as administrator; CS2 runs or Steam doesn't; FACEIT or ESEA runs; the demo path has non-ASCII characters; `gameinfo.gi` has CS Demo Manager's plugin line; `server.dll` next to it isn't the build it was compiled with (SHA-256 built in).
3. **Sweeps leftovers** in this CS2 folder and any folder an unfinished journal names. A folder it couldn't clean stops the start.
4. **Repairs a demo CS2 would crash on** ([finding 57](../docs/validation.md)): `hud-history.exe -repair-to` writes a playable copy, with CS Demo Manager's side files, to `%LOCALAPPDATA%\cs-demo-ui\playable`, or next to the demo as `<demo>.playable.dem` if that path is non-ASCII. History and summary read the original. The copy goes when the session ends, or at the next start if left in `playable`.
5. **Reads the graph's history** ([docs/history.md](../docs/history.md)) at low priority while CS2 starts: `hud-history.exe` writes `%LOCALAPPDATA%\cs-demo-ui\history\<demo>-<hash>.hudhist`, which the same demo reuses (the hash covers the reader too), and CS2 gets the path in `HUD_HISTORY_FILE`. TrueView, green hits and the steps need it, so a read that can't start (no reader, or not the build the launcher was compiled with, SHA-256 built in) stops the start before anything is installed, and one that fails while CS2 runs ends CS2. One still running when CS2 closes is stopped and its file removed.
6. **Installs,** each file through a temp file and a rename, journal first so a crash at any point leaves one for the next start:
   1. `%LOCALAPPDATA%\cs-demo-ui\sessions\<session>.journal`: the CS2 folder and `gameinfo.gi`'s hash before the session.
   2. `game\csgo\cs_demo_ui\bin\server.dll`, read back and checked.
   3. One line in `game\csgo\gameinfo.gi`, directly above `Game csgo`: `Game	csgo/cs_demo_ui	// cs-demo-ui session <id>`.
7. **Starts `cs2.exe` suspended** with `-insecure -novid +cl_demo_predict 2 +playdemo "<demo>"`, reads its command line back, and resumes it only with `-insecure`. TrueView (`+cl_demo_predict 2`) is what the panel follows; `-- +cl_demo_predict 0` turns it off.
8. **Watches** until no `cs2.exe` from that folder runs, and ends one without `-insecure`. For the first 2 minutes, or until the plugin's log starts, it also reads Windows' Code Integrity log (event 3077): CS2 hangs when Windows refuses it `server.dll`, as Smart App Control does, so the launcher ends it and says why.
9. **Restores:** removes only its own line from `gameinfo.gi`, even if Steam changed the file meanwhile, then the whole plugin folder (CS2 writes `ServerConfig.vdf` and `_iconcache` there), without following links inside it. A locked `server.dll` is retried for 60 s, then it offers to end the CS2 holding it. The journal goes once the folder is clean.

Ctrl+C or closing the window removes the line at once; the plugin folder waits for CS2 to close and the next start or `--restore`. The plugin also removes the line on load, and before quitting without `-insecure` ([UPSTREAM.md](../UPSTREAM.md)).

The window's messages: [`core/status.h`](core/status.h), [`core/summary.h`](core/summary.h). It follows `csdm.log` by file ID, so the last session's log is never read.

## The window: cs-demo-ui.exe

[`window/`](window/) is what people open. It draws with Dear ImGui on Direct3D 11 like the panel, and runs this launcher as a child for each session:

- `hud-launcher --events --wait --player <who> <demo>`, with no console window. `--events` prints every line as `<kind>\t<text>`, the text being the console's line ([`core/events.h`](core/events.h)); [`core/window_model.h`](core/window_model.h) turns them into the window's rows. Stdin takes `stop` (before the game starts), `yes` and `no` (the question about a CS2 that holds the plugin). If the window goes away, questions get `no` and the session carries on.
- `--wait` waits, polling each second, where the console refuses: Steam not running, the game already running, FACEIT or ESEA running.
- `--settings`, `--restore` and `--version` back the window's ⋯ menu, which also opens `%LOCALAPPDATA%\cs-demo-ui`.

It starts only the `hud-launcher.exe` next to it whose SHA-256 it was built with, holding the file open against changes as the launcher does for `hud-history.exe`. Closing it while a session runs minimizes it. At logoff or shutdown it sends `stop`, so the launcher removes the `gameinfo.gi` line, and blocks the shutdown for up to 8 s while it does. A second start hands its demo to the first window. It keeps `recent.txt` (the last five demos) and `window.ini` (the camera choice) in `%LOCALAPPDATA%\cs-demo-ui`.

`hud_preview --window-states <folder> [scale]` draws each of its states to PNG ([tools/hud_preview](../tools/hud_preview/hud_preview.cpp)).

For development, `HUD_DEV_LAUNCHER_ARGS` is added to the launcher's arguments, e.g. `--game <test copy> -- -sw -width 1600 -height 900`, and `HUD_DEV_WINDOW_DUMP` names a file that gets what each frame drew, for [`tools/window_check.ps1`](../tools/window_check.ps1).

## CS:GO demos

A demo whose header says `HL2DEMO` with game folder `csgo` ([`core/demo_kind.h`](core/demo_kind.h)) plays in CS:GO Legacy with `hud-csgo.dll` ([csgo-plugin](../csgo-plugin/README.md)) instead:

1. **Finds CS:GO** from `--game`, `csgo` in `hud-launcher.ini`, or Steam (app 4465480, `csgo legacy`).
2. **Refuses to start** for the same reasons as for CS2, and when `csgo\addons\csdm.vdf` (CS Demo Manager's plugin) is there.
3. **Sweeps leftovers** from journals in `%LOCALAPPDATA%\cs-demo-ui\sessions-csgo`, a folder of its own so a CS2 start never touches a CS:GO folder.
4. **Installs** the journal, then `csgo\addons\cs_demo_ui.dll` (read back and checked), then `csgo\addons\cs_demo_ui.vdf`, which makes CS:GO load it. The plugin deletes the vdf on load.
5. **Starts `csgo.exe` suspended** with `-insecure -novid +playdemo "<demo>"` and checks `-insecure` as for CS2. The plugin plays the demo once the main menu is up.
6. **Restores:** the vdf, then the DLL (retried for 60 s), then `csgo\addons` if that's left empty.

No history, playable copy, summary or `--player`: the panel shows the player being spectated. `--restore` sweeps CS:GO folders too. It leaves `hud_csgo.log` next to `csgo.exe`.

## What it leaves

- `game\bin\win64\csdm.log` and `game\csgo\cfg\csdm_settings.json`. Neither loads anything.
- `%LOCALAPPDATA%\cs-demo-ui\history`: the five newest history files (about 70 MB per hour of match); the next start removes older ones, and `.partial` files over an hour old.
- `%LOCALAPPDATA%\cs-demo-ui\recent.txt` and `window.ini`: the window's recent demos and camera choice.
- `%LOCALAPPDATA%\cs-demo-ui\progress.csv`: a row per demo and player. A rerun replaces its row. New counts go on as the last column, blank in older rows. A file it can't read is left alone.
- `startmovie` recordings, moved out of the plugin folder to `Videos\cs-demo-ui` or `recordings` in `hud-launcher.ini`.
- Per-tick logs (`hud-*.csv`) next to `cs2.exe`, only when turned on ([development.md](../docs/development.md#tools)).

## Design choices

- **`cs2.exe` directly,** not through `steam.exe -applaunch 730`: the process handle confirms `-insecure` before the game runs any code. The user's Steam launch options don't apply.
- **Folder `csgo\cs_demo_ui`:** a name nothing else uses, so a sweep can't delete another tool's folder.

## Tests

- **Unit tests** (`tests/`): install and clean-up against fake CS2 and CS:GO folders in `%TEMP%`.
- **[`tools/launcher_safety.ps1`](../tools/launcher_safety.ps1)**: safety tests S1–S3 on a separate copy of CS2.
- **S4** (plugin loaded without `-insecure`): by hand, on a throwaway offline account only.

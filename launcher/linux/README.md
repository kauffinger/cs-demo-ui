# cs-demo-ui on Linux

The panel in CS2's native Linux client. It looks and works as on Windows: [how to use it](../../docs/how-to-use.md).

## Requirements

To run it:

- 64-bit Linux. Tried on Arch.
- CS2 installed through Steam, as the native Linux game, not through Proton. Steam running and signed in.
- Steam Linux Runtime 3.0 (sniper). Steam installs it with CS2.
- A `.dem` file of a CS2 match.
- For the window: SDL3 and fontconfig. The file picker needs a desktop portal or zenity.
  SDL3 is `sdl3` on Arch, `SDL3` on Fedora, `libsdl3-0` on Debian 13 and Ubuntu 25.04 or newer.

To build it:

- git, with a clone of the repository: GitHub's source zip lacks the dependencies.
- podman or Docker. Only podman has been tried.
- Go 1.21 or newer, and python3.
- About 5 GB of disk and an internet connection: the first build downloads the build container (4 GB).

| Distribution | Build tools |
|---|---|
| Arch | `sudo pacman -S git podman go python` |
| Fedora | `sudo dnf install git podman golang python3` |
| Debian, Ubuntu | `sudo apt install git podman golang-go python3` |

Only the Arch command has been tried.

Tried windowed and in gamescope. Linux and Windows gave the same results against the reference parser on about 5
minutes of one demo.

## Install

Download [`cs-demo-ui-linux-x64.tar.gz`](https://github.com/kauffinger/cs-demo-ui/releases/latest/download/cs-demo-ui-linux-x64.tar.gz)
(older ones: [releases page](https://github.com/kauffinger/cs-demo-ui/releases)), then:

    tar xf cs-demo-ui-linux-x64.tar.gz
    cs-demo-ui/cs-demo-ui

## Or build it yourself

    tools/build.sh

Everything lands in `out/linux/dist/`, which you can use in place of the unpacked download. Keep the files together; you can move the folder. `tools/package_linux.sh` packs
it, with the licences, into `out/linux/cs-demo-ui-linux-x64.tar.gz`.

| Option | Does |
|---|---|
| `--clean` | rebuilds from nothing |
| `--no-tests` | skips the unit tests |
| `--version x.y.z` | sets the version (default: `dev`) |

## Watch a demo

1. Start Steam and close CS2.
2. Run `cs-demo-ui` and drop the demo on its window, or click **Open demo…**.
3. CS2 starts the demo with the panel.
4. Quit CS2. The window removes the panel from the game and scores the shots.

Closing the window while CS2 runs only minimizes it.

> **VAC is off while you watch.** CS2 runs with `-insecure`. To play, close it and start it from Steam.

## Your launch options

CS2 starts with the launch options you set for it in Steam, plus `-insecure`, the way Steam applies them:

- `%command%` stands for the game, so wrappers such as gamescope, gamemoderun or your own script work.
- Options without `%command%` are passed to CS2.

`--no-steam-options` leaves them out. More options for one run go after `--`:

    ./hud-launcher match.dem -- -sw -width 1600 -height 900

CS2 **saves** a window size given this way in your video settings. Set it back in CS2 afterwards.

## Console version

`./hud-launcher match.dem` does what the window does. `--help` lists every option.

| Option | Does |
|---|---|
| `--player <SteamID64>`, `--player off` | the camera follows that player, or nobody (default: you) |
| `--game <folder>` | plays in the CS2 in that folder |
| `--no-steam-options` | starts CS2 without your Steam launch options |
| `--restore` | removes the panel an earlier session left in CS2 |
| `--settings` | opens the panel's settings file, with CS2 closed |

`hud-launcher.ini`, next to `hud-launcher`, sets defaults: `game = <folder>`, `recordings = <folder>`,
`player = <SteamID64>` or `off`.

## Files

| Where | What |
|---|---|
| `~/.local/share/cs-demo-ui/` | recent demos, `progress.csv`, read demos (the last 5) |
| `~/Videos/cs-demo-ui/` | `startmovie` recordings |
| CS2's `game/csgo/cfg/csdm_settings.json` | the panel's settings. Stays after a session |
| CS2's `game/csgo/cs_demo_ui/` and a line in `gameinfo.gi` | the panel, only while CS2 runs |

## If something goes wrong

| It says | What to do |
|---|---|
| Steam isn't running | Start Steam. The window carries on by itself. |
| CS2 is already open | Close CS2: cs-demo-ui has to start it. |
| the Steam Linux Runtime 3.0 (sniper) isn't installed | Start CS2 once from Steam. |
| CS2 didn't start | Run `hud-launcher match.dem` in a terminal to see what was printed. Try `--no-steam-options`. |
| The panel wasn't drawn: CS2 didn't load the Vulkan layer | Read the log it names (`csdm-vulkan.log`). |
| CS Demo Manager's plugin is still in CS2 | Close CS2 from CS Demo Manager, then try again. |

If CS2 or cs-demo-ui ended early, the next start cleans up, or run `hud-launcher --restore`.

## Differences from Windows

- No CS:GO demos.
- A second window doesn't hand its demo to the first.
- No check for FACEIT or ESEA clients.

## For developers

| File | What |
|---|---|
| `main.cpp` | the launcher: `../src/main.cpp` and `session.cpp` for Linux |
| `window.cpp` | the window on SDL3; it draws with `../window/window_ui.cpp` |
| `game.cpp` | processes, Steam's folders, account and launch options |
| [`hud.mk`](../../plugin/cs2-server-plugin/hud.mk) | builds `libserver.so` with the HUD, and the Vulkan layer |

The panel: the plugin draws it with its own copy of Dear ImGui, inside the frame of CSDM's Vulkan layer
(`hud_overlay_linux.cpp`, `hud_layer.h`). The layer is enabled only for the game, not for wrappers around it.

C++ builds in the Steam Runtime "sniper" SDK ([`Containerfile`](../../tools/linux/Containerfile)), the history reader
with the Go toolchain in `tools/pins.txt`.

`tools/build.sh` runs two sets of tests in the container:

- The unit tests, without AddressSanitizer, which crashes there. Left out: the Windows launcher's session tests
  (`test_session.cpp`, `test_csgo_session.cpp`) and three Windows-only cases.
- [`tests/linux/test_launcher.py`](../../tests/linux/test_launcher.py): `hud-launcher` end to end against a stand-in
  CS2, Steam and Steam runtime ([`stand_in.c`](../../tests/linux/stand_in.c)). Not covered: the window, the HUD in the
  game, and the history reader on a real demo.

To try the launcher without CS2, point `--game` at a folder with a stand-in `game/bin/linuxsteamrt64/cs2`,
`game/cs2.sh` and `game/csgo/gameinfo.gi`, and set `XDG_DATA_HOME` to a scratch folder. For a picture of the window:
`SDL_VIDEODRIVER=offscreen HUD_DEV_WINDOW_SHOT=window.bmp`. `HUD_DEV_LAUNCHER_ARGS` passes it launcher options,
one per line.

# Upstream sync

`plugin/` is [CS Demo Manager](https://github.com/akiver/cs-demo-manager)'s `cs2-server-plugin/` as a `git subtree` with history, last synced to `upstream_commit` in [`tools/pins.txt`](tools/pins.txt) (split `1ffe5d3`).

## Pulling upstream changes

Needs a full CSDM clone and no uncommitted changes; the split takes ~10 minutes.

```bash
git -C ../upstream/cs-demo-manager fetch origin
git -C ../upstream/cs-demo-manager subtree split --prefix=cs2-server-plugin origin/main -b split/cs2-server-plugin
git subtree pull --prefix=plugin ../upstream/cs-demo-manager split/cs2-server-plugin
```

1. Conflicts, almost always in `main.cpp`: keep upstream's version, re-apply the hook points below.
2. Update `.gitmodules` if upstream added or moved submodules (the split doesn't carry it).
3. Set `upstream_commit` in `tools/pins.txt` and run `python -I tools/third_party.py notices` (CI checks `THIRD-PARTY-NOTICES.md`).

## Rules

- New code goes in new `hud_*` files; build settings in `hud.props`.
- Upstream files get only small hook points under `#ifdef HUD_MINIMAL` (`#else` keeps a replaced upstream line).
- Fixes useful to CSDM go upstream as PRs from the plain fork `kauffinger/cs-demo-manager`. One is ready, unsent: restoring `gameinfo.gi` when `-insecure` is missing.

## Hook points

Where a subtree pull can conflict; keep it current.

| File | Change |
|---|---|
| `cs2-server-plugin.vcxproj` | One line: `<Import Project="hud.props" …/>` before `Microsoft.Cpp.targets` |
| `main.cpp` | `#ifndef HUD_MINIMAL` around the commands CSDM forces on the player's settings: `demo_ui_mode 0` and `spec_usenumberkeys_nobinds 1` queued in `Connect`, `sv_cheats 1` at each playback start |
| `main.cpp` | `HookFrameStageNotify` patches the wrapper from `HudFrameHook` (hud_frame_hook.cpp) into the slot instead of `NewFrameStageNotify` (`#else`: upstream's `PatchVTableEntry` line). The wrapper checks the frame stage (unhooks if implausible), then calls `NewFrameStageNotify`, `HudOnFrameStart` at the frame's start, `HudOnRenderStart` at `FRAME_RENDER_START`, and `HudOnNetworkUpdate` at `FRAME_NET_UPDATE_POSTDATAUPDATE_END` |
| `main.cpp` | `Connect` calls `HudRemoveSessionLine` (hud_gameinfo.cpp) instead of `RestoreGameinfoFile`, and `AssertInsecureParameterIsPresent` calls it before quitting: only the launcher's line goes, and a leftover line can't load the plugin twice |
| `schema.h` | Unguarded (a macro list can't hold `#ifdef`): `#include "hud_schema_fields.h"`, `HUD_SCHEMA_FIELDS(X)` last in `SCHEMA_FIELDS` (all HUD fields optional), `AreRequiredSchemaFieldsMissing()` declared |
| `schema.cpp` | Unguarded: `ResolveSchemaFields` notes a schema found without a required field (`AreRequiredSchemaFieldsMissing`, for the panel's "this CS2 needs a newer cs-demo-ui"). Guarded: a field `HudIsFieldHidden` names (the `HUD_DEV_HIDE_FIELD` environment variable, hud_dev.cpp, test runs only) counts as not found |
| `player_controllers.cpp` | `SPECTATED_PLAYER_REFRESH_FRAMES` is 1 (8 upstream) |
| `buttons_overlay.cpp` | The Windows `ButtonsOverlayDrawFrame`, mouse handlers and `ButtonsOverlayIsMouseBusy` hand over at their top to hud_overlay.cpp: the HUD's panels take the buttons panel's place, position (`csdm_buttons_overlay_pos`), scale and opacity. `ButtonsOverlayCancelDrag` also calls `HudOverlayCancelDrag`. New `ButtonsOverlayHandleMouseWheel` (body guarded) calls `HudOverlayMouseWheel` |
| `buttons_overlay.h` | Unguarded: declares `ButtonsOverlayHandleMouseWheel` |
| `user_commands.cpp` | `HandleUserCommand` passes each decoded command to `HudKeysOnCommand` (hud_keys.cpp), which stores keys by the server tick they ran on, with the command's prediction offset (`MergeUserCmdPredictionOffset`, a copy of the walk to the buttons) |
| `net_messages.cpp` | The unserialize hook also finds `CMsgTEFireBullets` (id 452) and passes each to `HudOnFireBulletsMessage` (hud_events.h). It installs when only that message is found (`#else`: upstream's `if` line); the log says whether it did |
| `memory.cpp` | On Windows, `IsReadableMemory` probes under SEH (`hud_memory_probe.cpp`) instead of `VirtualQuery`, which cost ~1 ms per call in CS2 |
| `overlay_windows.cpp` | `InitializeImGui` calls `HudLoadFonts` (hud_fonts.cpp) after `LoadOverlayFont`: the embedded Saira Semi Condensed faces. Unguarded: `WM_MOUSEWHEEL` goes to `ButtonsOverlayHandleMouseWheel` first (the graph's zoom) |
| `overlay_windows.cpp` | Unguarded fix, also for upstream: ImGui's display size is the back buffer's, not the window's, and mouse positions are scaled from the window to it (`UseFrameAsDisplay`, `WindowToFrame`, `ReplaceBackendMousePosition`). In Fullscreen Windowed below the monitor's resolution the window is larger than the frame, and panels placed past the frame were cut off. `OverlayGetCursorPositionInWindow` is renamed `OverlayGetCursorPositionInFrame`, also in `overlay.h` and `buttons_overlay.cpp` |
| `memory.cpp` | On Linux, a failed probe in `IsReadableMemory` is counted (`HudCountProbeFault`) |
| `overlay.h` | The cursor functions are also declared for the Linux HUD |
| `overlay_linux.cpp` | Under `HUD_MINIMAL`: the layer's path is in `cs_demo_ui`; the cursor is tracked and scaled from the window to the frame; the mouse wheel reaches the HUD; `OverlayOpenUrl` |
| `buttons_overlay.cpp`, `.h` | The Linux branch under `HUD_MINIMAL`: registers `HudLayerDraw` (hud_overlay_linux.cpp) with the layer in place of the buttons panel, and forwards the mouse to the HUD |
| `vulkan-layer/vulkan_overlay.cpp` | Exports `CsdmOverlaySetHudDraw` (hud_layer.h) and calls it at the start and end of its ImGui frame. Without a caller, the layer behaves as upstream's |
| `settings.cpp` | `GetSettings` calls `HudWriteSettings`, and `ApplySettings` ends with `HudReadSettings` (hud_convars.cpp, hud_settings.h) |

`plugin/LICENSE`: upstream's MIT licence, kept at upstream's root. The Linux HUD is built by [`hud.mk`](plugin/cs2-server-plugin/hud.mk), which includes upstream's `Makefile` for its sources; the `Makefile` alone still builds upstream's plugin.

`csgo-plugin/` holds copies of upstream's CS:GO plugin files from `cdb45a82`, outside the subtree: a sync doesn't touch them ([csgo-plugin/README.md](csgo-plugin/README.md)).

## Release age

Pin submodules, Actions and tools to releases at least 3 days old. Exceptions, at the owner's request: upstream `c0a0cb98` (CSDM's #1458 fix), pulled on 3 Nov 2026, the day it landed; upstream `63257efa` with s2sdk `21654ee` (the fix for the CS2 update of 11 Nov 2026), pulled on 12 Nov 2026, a day after.

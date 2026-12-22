# In-game runs on the CS2 test copy

Dev-only scripts that run a build in a separate copy of CS2 (default: `cs2-test` next to this checkout), never
Steam's own install. They launch the game: each run needs the user's OK. Options: each script's header.

| Script | For |
| --- | --- |
| `run.ps1` | A batch of `tools/validate.ps1` checks from a JSON list. `-DryRun` only plans. |
| `session.ps1` | Scripted input, for screenshots and UX checks. |
| `drive.py` | Mouse input and window captures from a steps file (`session.ps1 -Mode steps`). |
| `steamcfg.ps1` | Back up, restore or check the Steam account's CS2 cfg folders. |
| `capture.ps1` | A PNG of the test copy's window. |

`run.ps1` and `session.ps1` back up the Steam cfg folder and restore it afterwards (the test copy writes the account's
`cs2_machine_convars.vcfg`, which the main install shares), start Steam `-silent` if needed and shut it down after, and
check `gameinfo.gi` against `<workspace>\baseline`. `session.ps1` also backs up and restores the test copy's
`csdm_settings.json`. Shared code: `tools/common.psm1`.

A session runs `start`, `steps`, `finish`, then `restore`, also after a failed run. `-Sequence` takes the demo's
actions file, e.g. `[{"actions": [{"tick": 129771, "cmd": "demo_pause"}]}]`; `-Settings` a settings patch, e.g.
`{"csdm_overlay_scale": 1.2}`.

## Traps

- Run `-Mode start` in the background: it returns only when the game closes. Until `session.json` is written and the
  game runs, `steps` stops with "no session" or "not running".
- Put a whole sequence in one steps file: the demo keeps playing between two `steps` calls.
- Steps files: `waitlog graph starts at tick` first, `fromnow` before a `waitlog`, match "Executing", not "Executed".
- Script `demo_pause` only where the run never seeks back, and wait for "HUD: paused at tick N": actions in
  `<demo>.dem.json` fire again after a backward seek, also a tick or kill step's. A step whose seek takes over 30 s is
  dropped (`kHudLandingTimeoutSeconds`).
- `<demo>.dem.json` is read only at CS2's start: after `playdemo` of another demo the first one's actions run in it.
- Seek to round starts whose freeze ends within 2000 ticks: an end-of-map freeze or timeout gives "no data".
- Set things through settings patches: CS2's dev console is off for this account.
- CS2's toolbar in window coordinates: at 1280x720, play/pause (30,702), speed stops x 72..156 in steps of 14 at y 698,
  -15 s (450,702); at 1600x900, play (37,878).
- `drive.py` brings the test copy's window to the front and sends input only while it is there, so it works while the
  user is away (Remote Control can't show the computer-use approval).

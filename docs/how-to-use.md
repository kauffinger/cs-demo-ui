# How to use cs-demo-ui

cs-demo-ui adds a panel to CS2 demo playback, and to CS:GO's ([CS:GO demos](#csgo-demos)). For the player you're watching it shows whether they can shoot accurately, how far they are from their weapon's speed limit, and how each shot was timed against their stop.

![CS2 playing a demo of FURIA vs NaVi. The cs-demo-ui panel is at the right edge of the screen.](images/how-to-use/demo-with-panel.jpg)

*b1t (NaVi) on Ancient, FURIA vs NaVi, IEM Beijing 2026.*

**On Linux:** installing, starting and file places differ, see [cs-demo-ui on Linux](../launcher/linux/README.md). The panel works as described here.

## Install

You need Windows, CS2 installed through Steam, Steam running and signed in, and a CS2 demo (`.dem`) from anywhere: match history, FACEIT, HLTV. Current CS2 doesn't play demos recorded before 28 July 2025.

1. Download [`cs-demo-ui-windows-x64.zip`](https://github.com/kauffinger/cs-demo-ui/releases/latest/download/cs-demo-ui-windows-x64.zip), the latest release. Older ones: [releases page](https://github.com/kauffinger/cs-demo-ui/releases).
2. Unzip it anywhere, e.g. `C:\Tools\cs-demo-ui`, and keep its files together.
3. The first time, Windows may say it "protected your PC", because the files aren't code-signed: click **More info**, then **Run anyway**. Smart App Control blocks them outright ([If something goes wrong](#if-something-goes-wrong)).

Nothing goes into CS2 by hand: cs-demo-ui adds the HUD when a demo starts and removes it when CS2 closes.

## Watch a demo

![The cs-demo-ui window: drop area, recent demos, and who the camera follows](images/how-to-use/window-ready.png)

1. Start Steam.
2. Open `cs-demo-ui.exe` and drop the `.dem` file on its window, or click **Open demo…** or a recent demo. Dragging the demo onto `cs-demo-ui.exe` works too.
3. CS2 starts the demo with the panel at the right edge. Closing the window while CS2 runs only minimizes it.
4. Close CS2 when you're done: the window removes the HUD and scores the shots ([When CS2 closes](#when-cs2-closes)).

**Camera follows** at the bottom picks who the camera starts on: **you** (the Steam account signed in), **a player** by SteamID64, or **nobody**, which leaves the camera to CS2. The ⋯ menu has **Panel settings**, **Remove the HUD from CS2**, **Open data folder** and **About**. **Details** shows every message.

> **VAC is off while you watch.** CS2 runs the HUD only in `-insecure` mode, so you can't join VAC-secured servers. To play, close CS2 and start it from Steam.

In CS2, the demo controls at the bottom of the screen pause, change speed and pick the round and the player.

- **Camera:** starts on the player picked in the window if they're in the demo, and comes back to them at the next round after they die, and after a seek. Picking a living player with CS2's controls, or jumping to someone's shot, follows them instead.
- **Reading the whole demo:** cs-demo-ui reads the demo while CS2 starts (about 20 s for a long one). After that the graph shows the seconds before any seek or player switch, and the steps and score work. A demo it can't read doesn't play: without the read there's no TrueView, no green hits and no steps, so it says why and closes CS2 if it had started.
- **TrueView:** cs-demo-ui turns on CS2's TrueView, which draws the followed player as they saw themselves, a few ticks ahead of the server. The panel follows that tick once the demo is read. To turn it off: [console version](#console-version).
- **Free camera:** with no player on screen the panel is hidden. Move the cursor to its place to bring it back, e.g. to move it.
- **Pause** keeps the graph. A pause in slow motion resumes at that speed; pick 1x on the speed bar for normal speed.

## Read the panel

![The panel with its five parts numbered](images/how-to-use/panel-parts.png)

| # | Part | Shows |
|---|---|---|
| 1 | State and speed | **ACCURATE** (green), **MOVING** (amber, red near full speed) or **IN AIR** (red), and the speed in units per second. Pink **TAGGED** on the left while a hit slows the player: "slowed to 31%" is the share of their top speed they can reach. |
| 2 | Distance to the limit | "9 under limit" or "48 over limit", and a bar of speed against the weapon's top speed with the limit marked. Top corner: weapon and limit ("M4A4 · limit 77"), 34% of the weapon's current top speed. |
| 3 | [Shot row](#the-shot-row) | The latest burst's first shot. Click **INFO** under the graph's left end to show it. |
| 4 | [Graph](#the-graph) | The last 2 s (up to 10) of speed against the dashed limit line, with shots, hits and key lanes. |
| 5 | Keys panel | Keys and mouse buttons held now, lit green. |

### The shot row

A burst is the shots fired before the gun recovered from the one before (0.37 s for an AK-47 tap, longer after a spray), so its first shot is a fresh one. The row shows the latest burst's first shot, or the one you point at on the graph.

The first line, large and in the verdict's colour, is the timing:

| Line | Means |
|---|---|
| ✓ "stopped 31 ms before" (green) | Accurate: fired 31 ms after dropping under the limit. |
| ✕ "94 ms too early" (amber) | Fired 94 ms before dropping under the limit. |
| ✕ "no stop within 0.5 s" | Still over the limit 0.5 s after the shot. |
| "tagged 47 ms before" (pink) | Under the limit only because a hit had just slowed the player, not from their own counter-strafe. |
| ✕ RECOVERING "landed 47 ms before" | No movement penalty, but the gun was still recovering from a landing 47 ms before ("drew", "scoped": a draw or a scope change). |
| ✕ MOVING; IN AIR | The verdict word shows until the timing is known, and always in the air. |

The line below: speed at the shot, "1st of 4" or "single shot", and how long ago. Pink "punched 1.4° · clean in 60 ms" at its end: a hit's aim punch threw the bullet 1.4° off, more than the gun's spread, and 60 ms later it wouldn't have. The pink strip along the bottom edge shows that punch from the hit to when it's gone, with a white tick at the shot.

### The graph

- **Shots:** a dot when accurate, a cross when moving or recovering, "=" at the limit, a chevron in the air. White, or green when the shot did damage to an enemy, which the panel knows once the whole demo is read.
- **After a death, or with a knife or grenade out,** the dashed line stays at the gun's limit while the gun's ticks are on the graph, so you can check the last shots against it.
- **Hits:** a pink impact mark on the tick after the damage, and a pink drop a tick later where the server cuts the player's speed. "+42 ms" above the mark: how long the hit's aim punch threw off their bullets; "+0 ms" for none (arms, legs, a helmeted head).
- **Tick numbers** under the graph: the tick at the right edge, and a numbered line every 50 ticks. They are the demo's ticks, as on CS2's own bar; with TrueView the panel is on the player's own tick, a few ahead.
- **Key lanes:** W, A, S, D, walk and duck. A faint mark under the graph is a tick CS2 drew no frame for; its keys still show.

### Three moments

| Mid-strafe | Shot fired too early | Clean counter-strafe |
|---|---|---|
| ![Panel showing MOVING at 196 u/s, 119 over the limit](images/how-to-use/panel-moving.png) | ![Panel showing the last shot as MOVING, 94 ms too early](images/how-to-use/panel-too-early.png) | ![Panel showing the last shot as ACCURATE, stopped 31 ms before](images/how-to-use/panel-accurate.png) |
| b1t fires at 209 u/s (the white cross). The shot row says **✕ MOVING** until he slows down. | 5 ticks later he's under the limit, and the row shows the timing: **✕ 94 ms too early**. | 8 s later, Galil: he fired 31 ms after dropping under the limit. The row keeps the verdict while he moves again. |

### Good to know

- **AT LIMIT** (yellow, "may be inaccurate"): speed within 0.05 u/s of the limit, too close for the demo to tell. Full-speed crouch-walking lands here. Shots are judged by the game's own record of each shot, so only a shot without one reads AT LIMIT ([finding 42](validation.md#42-shots-are-judged-by-the-games-record-and-a-bursts-first-shot-must-have-recovered)).
- **UNKNOWN** (grey): after a CS2 update the panel may not read whether the player is on the ground, or whether a gun is scoped. Shots then aren't judged: "can't tell if in the air", "can't tell if scoped".
- **After a CS2 update** the panel says what it can't show instead of showing a wrong number, e.g. "can't show hits" on the top line, or "this CS2 needs a newer cs-demo-ui". The window says the same. Look for a newer cs-demo-ui.
- **Knives, grenades and the Zeus** have no accuracy limit: speed only, the bar up to 250 u/s.
- **Times** are whole demo ticks (15.6 ms each at 64 ticks), from the tick on screen: pausing freezes them, slow motion stretches them.
- **At 2x or 4x** CS2 skips ticks. A shot on a skipped tick gets a verdict only if the ticks around it prove it, else "too fast to judge: play slower". Judge shots at 1x or slower.

## Adjust the panel

The controls show only while the mouse cursor is on or near a panel, so they stay out of the way of CS2's demo controls, and recordings leave them out. Drag the panel to move it; an outline shows while the mouse is over it.

![The panel under the mouse, with its outline, and its controls marked A, B and C](images/how-to-use/panel-controls.png)

- **A: the button strip.** Drag it by an empty part to put it elsewhere, e.g. near CS2's demo controls; drop it back on the panel to dock it again.
  - **◁ DUEL 3/12 ▷:** the previous or next [duel](#review-your-duels) of the player on screen. Their kills, deaths and bad shots: in [the control panel](#the-control-panel). Greyed: the demo isn't read yet, or there's none that way.
  - **Replay or skip 2, 5 or 10 s:** back on the left, forward on the right. A paused demo stays paused; a playing one plays on, at 1x if it was faster.
  - **◁ TICK ▷:** one tick back or forward, paused on it. A step back takes a moment while CS2 replays up to the tick.
- **B: KEYS** folds the key lanes away and back. **INFO** below it shows or folds the shot row. Both saved.
- **C: the short bar on the left edge:** drag it left to stretch the graph up to 10 s. Saved.
- **≡:** [the menu](#the-menu). **The button left of it** pops the strip out into [the control panel](#the-control-panel).
- **HOUNGOUNGAGNE** at the top left opens his YouTube channel.
- **A shot on the graph:** point at it to see its burst in the shot row; click it to replay it.
- **Mouse wheel over the graph:** zoom, down to 0.25 s across. Not saved.

![The graph stretched to 3.8 seconds while its edge is dragged](images/how-to-use/panel-stretched.png)

The keys panel follows the main panel until you drag it, then keeps its own place. To dock it again: `hud_keys_pos -1 -1` in the console, or remove the `"hud_keys_pos"` line from `csdm_settings.json` with CS2 closed. Places are saved.

![The keys panel dragged apart from the main panel](images/how-to-use/keys-moved.jpg)

### The control panel

![The control panel: playback, speed, KILLER POV and the steps](images/how-to-use/control-panel.png)

The button strip popped out, with more in it, always shown and free to move: drag it by the dots at its top left or any empty part. The button at its top right, or the one by ≡, puts it back. Its place is saved.

- **Top row:** replay or skip 2, 5 or 10 s, ◁ ▷ one tick, and play/pause between them. The kill line shows above as on the strip.
- **SPEED:** 0.1x, 0.5x, 1x, 2x or 4x.
- **◁ DUEL ▷, ◁ KILL ▷, ◁ DEATH ▷, ◁ BAD SHOT ▷** at the bottom right: the player on screen's [duels](#review-your-duels), [kills](#review-your-kills), [deaths](#review-your-deaths) and bad shots, each with its own count. A bad shot is a burst whose first shot was moving, in the air or recovering, with a rifle or the Deagle, in the 2 s before the player killed or died; a jump plays the 1.5 s before it and pauses 0.5 s after.
- **X-RAY:** players through walls, on while checked.
- **KILLER POV:** once the player on screen is dead, plays their death from 5 s before through the killer's eyes, pauses 1 s after it, then goes back to 5 s before the death in the dead player's eyes, paused. Until then the button reads **BACK TO** and their name, to go back sooner. If the camera has moved off the dead player, it takes the player watched before, if they died this round. Greyed: no death this round, a death by falling, the bomb or their own hand, or the demo isn't read yet.

While a demo plays, the HUD sets `spec_freeze_time 60`: when the player on screen dies, the camera stays on them for a minute instead of moving to someone else, so the next round starts on them again. It also sets `cl_obs_interp_enable 0` (the camera cuts to another player instead of gliding) and `sv_cheats 1`, and puts all three back when the demo stops or CS2's window closes.

### The menu

![The panel's menu: a check by each part that's on](images/how-to-use/panel-menu.png)

Click a row to switch it; a check means on. Choices are saved, and the panel closes up round a part turned off.

| Row | Does | Setting |
|---|---|---|
| Replay buttons | | `hud_replay_buttons` |
| Weapon and limit | the top line | `hud_weapon_line` |
| State and speed | ACCURATE… and the speed | `hud_speed_readout` |
| Distance to limit | "62 under limit" | `hud_limit_distance` |
| TAGGED while slowed | TAGGED and "slowed to 45%" | `hud_tagged` |
| Hit marks on the graph | the marks and their "+42 ms" | `hud_hit_marks` |
| Key lanes | as KEYS | `hud_key_lanes` |
| Tick numbers | under the graph | `hud_time_axis` |
| Every tick on the graph | a faint line at every tick of the graph; zoom in to tell them apart | `hud_all_ticks` (off by default) |
| Keys panel | | `hud_keyboard` |
| Latency | top left of the screen, "latency 29 ms · 1.9 ticks": how far ahead of the server the player's view ran. The scoreboard's ping is lower | `hud_latency` (off by default) |
| Panel size | − and + resize every panel in 10% steps, 50% to 200%, on top of following the screen's height | `csdm_overlay_scale` (1 by default) |

### Settings file and console

Settings live in `csdm_settings.json` in `game\csgo\cfg` in your CS2 folder, e.g.:

```
C:\Program Files (x86)\Steam\steamapps\common\Counter-Strike Global Offensive\game\csgo\cfg\csdm_settings.json
```

With CS2 closed, **Panel settings** in the window's ⋯ menu opens it in Notepad. A switch reads `"hud_tagged": false,` in the file (`true`: on) and `hud_tagged 0` in the console (`1`: on). Console commands work while you watch if CS2's developer console is enabled.

Not in the menu:

| Setting | Does | Console example |
|---|---|---|
| `csdm_buttons_overlay` | both panels (`false` hides them) | `csdm_buttons_overlay 0` |
| `hud_shot_info` | the [shot row](#the-shot-row), as INFO (off by default) | `hud_shot_info 1` |
| `hud_graph_seconds` | graph length, 2 (default) to 10 | `hud_graph_seconds 6` |
| `hud_keys_pos` | the keys panel's place once moved, as fractions of the screen from the top left | `hud_keys_pos 0.6 0.85` |
| `hud_buttons_pos` | the button strip's place once moved (`-1 -1`: on top of the panel) | `hud_buttons_pos 0.6 0.9` |
| `hud_control_panel` | the [control panel](#the-control-panel) instead of the strip | `hud_control_panel 1` |
| `hud_control_pos` | the control panel's place once moved (`-1 -1`: bottom middle) | `hud_control_pos 0.6 0.9` |
| `hud_killer_pov_seconds` | how far before the death KILLER POV starts, 1 to 30 (default 5) | `hud_killer_pov_seconds 8` |

## Review your duels

The button strip reads **◁ DUEL 3/12 ▷**: the 3rd of the 12 kills and deaths of the player on screen in the match (warmup, deaths by falling or the bomb, and suicides left out).

- **▷** jumps to 5 s before the next one, in that player's eyes, plays at 1x and pauses 1 s after it. **◁** goes back one.
- **The kill line** shows as for [kills](#review-your-kills); on a death, the line above it as for [deaths](#review-your-deaths).
- **KILLER POV** in the [control panel](#the-control-panel) replays a death in the killer's eyes, then comes back to the start of the duel in the player's own eyes, paused. **BACK TO** goes back sooner.
- The steps stay on that player while the camera is in the other player's eyes.

## Review your kills

**◁ KILL 4/17 ▷** in the [control panel](#the-control-panel): the 4th of the 17 kills of the player on screen (warmup left out).

- **▷** plays the next kill's fight at 1x in the player's eyes, from 2 s before their first shot (3 s before the kill for a grenade, knife or fire kill), and pauses 1 s after the kill. **◁** goes back one.
- **The kill line** above the buttons: round and CS2's clock at the kill ("R14 1:37", or "bomb" once it's planted), killer ▸ victim, weapon, and what sets it apart (HS, wallbang, through smoke, no scope, blind, team kill).
- **Another player's kills:** move the camera to them, then ▷.

## Review your deaths

**◁ DEATH ▷** in the [control panel](#the-control-panel): **▷** jumps to 5 s before the next death of the player on screen (warmup, deaths by falling or the bomb, and suicides left out), in their eyes, plays at 1x and pauses 1 s after it.

- **The kill line** shows as for [kills](#review-your-kills).
- **Above it** a line reads e.g. "fired at 36 u/s · on screen 155 u/s, 79 ms behind": the killer's speed when they fired, and as the player's screen showed it, which ran the player's latency (79 ms) behind. Red is over the gun's limit. Not for grenade or knife kills, or demos without latency.
- **KILLER POV** and **BACK TO** work as for [duels](#review-your-duels).

## Record a clip

- **With the panel:** record CS2 in OBS with a Game Capture source.
- **Without the panel:** use CS2's `startmovie`. When CS2 closes, cs-demo-ui moves those recordings to `Videos\cs-demo-ui`, and **Recordings** in the window opens the folder. Another folder: `recordings =` in [hud-launcher.ini](#console-version).

## When CS2 closes

![The window after CS2 closed: 67%, 31 of 46 first shots accurate, and one thing to practise](images/how-to-use/window-done.png)

The window removes the HUD ("CS2 is back to normal") and scores the followed player's first shots:

- **The score:** the share of first shots that were accurate. The white mark on the bar is the same player's last 5 other demos (or as many as there are) together. The grey line counts the rest: too early (with their median), kept moving, in the air.
- **One thing to practise:** the commonest habit among the moving first shots (a key still held, gliding, or firing mid counter-strafe), once at least 3 shots share it.
- **Left out:** shots marked AT LIMIT or UNKNOWN. A demo without the player's speeds gets no score.

Judge a player over several demos: one demo's 40 or 50 first shots can swing by 14 points. Each demo adds a row to `%LOCALAPPDATA%\cs-demo-ui\progress.csv`.

**Watch again** plays the same demo, **Watch another** goes back to the start, and **Recordings** opens the `startmovie` recordings.

## CS:GO demos

CS:GO demos (HLTV, FACEIT) play in CS:GO with the same panel. Install **Counter-Strike: Global Offensive** (the legacy version) from your Steam library, then open the demo in `cs-demo-ui.exe` as above. If Steam doesn't know where CS:GO is: `csgo =` in [hud-launcher.ini](#console-version).

- **Camera:** a pro or FACEIT demo's camera follows the recorded caster, and the panel follows whoever the camera is on. Left-click once in the game to take the camera; it then stays on that player, also after a seek. If the click gives a free view, click again, then press space for first person. Left and right click switch players.
- **Moving the panel:** open the demo player (Shift+F2) or the console, then drag the panel. It goes back to the right edge at every start.
- **Settings:** CS:GO uses your own config from Steam: your binds, and the console if it's on.
- **Switches:** no menu yet. The panel's parts are console variables with the names in CS2's [menu](#the-menu), e.g. `hud_shot_info 1` shows the [shot row](#the-shot-row). They reset at every start.
- **Differences from CS2:**
  - A hit slows the player on the damage's own tick, so the impact mark sits there. No "+N ms" yet.
  - FACEIT's 128-tick demos record every second tick, so timing comes in steps of 16 ms.
  - About 1 shot in 10, from a gun picked up off the ground, has no recovery data: it can't show RECOVERING.
- **Not yet:** replay buttons, the steps, the graph's seconds before a seek and the score.

## Console version

`hud-launcher.exe`, next to `cs-demo-ui.exe`, plays a demo from a command prompt: `hud-launcher match.dem`. Where the window waits, it refuses ([If something goes wrong](#if-something-goes-wrong)). `hud-launcher --help` lists every option.

| Option | Does |
|---|---|
| `--player <SteamID64>`, `--player off` | the camera follows that player, or nobody (default: you) |
| `--game "<folder>"` | plays in the CS2 or CS:GO in that folder |
| `--settings`, `--restore`, `--version` | the window's ⋯ menu: Panel settings, Remove the HUD from CS2, About |
| `-- <launch options>` | passed on to CS2, e.g. `-- +cl_demo_predict 0` turns TrueView off |

`hud-launcher.ini`, a text file you create next to `hud-launcher.exe`, sets defaults:

| Line | Does |
|---|---|
| `game = D:\Games\Counter-Strike Global Offensive` | CS2 from that folder, for both the window and the console |
| `csgo = <folder holding csgo.exe>` | CS:GO from that folder |
| `recordings = D:\clips` | where `startmovie` recordings go, instead of `Videos\cs-demo-ui` |
| `player = <SteamID64>` or `off` | who the camera follows, in the console version (the window keeps its own choice) |

## If something goes wrong

The window waits on these and carries on by itself once they're sorted (**Cancel** stops it). The console version refuses instead:

| Message | What to do |
|---|---|
| `Steam isn't running. Start Steam first.` | Start Steam. |
| `CS2 is already open` | Close CS2: cs-demo-ui has to start it. |
| `FACEIT is running` (or ESEA) | Close the FACEIT or ESEA client: their anti-cheat blocks the HUD. |

These refuse in both:

| Message | What to do |
|---|---|
| `the game can't play demos from a path with non-English characters` | Move or rename the demo, e.g. to `C:\demos\match.dem`. |
| `don't run hud-launcher as administrator` or `Steam is running as administrator` | Start it normally, and Steam too. |
| `CS Demo Manager's plugin is still in CS2` | Close CS2 from CS Demo Manager so it removes its plugin, then try again. |
| `server.dll is missing` or `hud-history.exe is missing` | Unzip the release again and keep all its files in one folder. |
| `the whole demo can't be read` or `couldn't be read` | Check for a newer cs-demo-ui: a CS2 update may have changed the demo format. |
| `hud-launcher.exe is from another cs-demo-ui version` | Unzip the release again: `cs-demo-ui.exe` runs only the `hud-launcher.exe` of its own release. |
| `cs-demo-ui is already playing a demo` | One demo at a time: close the game it started first. |

- **CS2 is elsewhere, or you want another copy:** `game =` in [hud-launcher.ini](#console-version).
- **Windows Smart App Control blocked the HUD:** cs-demo-ui isn't code-signed yet ([the plan](code-signing.md#code-signing-plan)). Until it is, it doesn't run on a PC with Smart App Control on. When Windows blocks the HUD, cs-demo-ui closes CS2 and says so.
- **CS2 crashes right after loading a demo:** some recordings, FACEIT's among them, have a fault CS2 crashes on, with or without the HUD. cs-demo-ui plays a fixed copy and says so. The copy needs as much free disk space as the demo and is deleted when CS2 closes.
- **CS2 crashed, or cs-demo-ui was ended early:** it removes the HUD at its next start, or now with **Remove the HUD from CS2** in the window's ⋯ menu.
- **The HUD couldn't be removed:** the window says why and offers **Try removing again**. **Copy log** puts the launcher's lines on the clipboard for a bug report.
- **No panel:** the panel shows only while the camera is on a player. Otherwise check that `csdm_buttons_overlay` isn't `false` in `csdm_settings.json` ([settings](#settings-file-and-console)). After a CS2 update cs-demo-ui may need one too: the window says when CS2 is newer than this cs-demo-ui knows.

## Safety

- cs-demo-ui never asks you to disable antivirus, add exclusions, run as administrator, open password-protected archives, or sign in to Steam. None of its files makes network connections.
- The launcher only runs the `server.dll` and `hud-history.exe` it was built with, and `cs-demo-ui.exe` only the `hud-launcher.exe` it was built with; **About** in the window's ⋯ menu prints their SHA-256. `SHA256SUMS.txt` on the release page lists every download's checksum. More: [checking a download](code-signing.md#checking-a-download).
- What the launcher changes in CS2 and leaves on your PC, and how it undoes it: [launcher/README.md](../launcher/README.md).

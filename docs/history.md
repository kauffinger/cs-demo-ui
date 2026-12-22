# The graph after a seek

After any seek (replay buttons, CS2's timeline, a round skip, a switch of player), the panel rebuilds the seconds before the tick it lands on, as if watched: speed curve, key lanes, shot markers, shaded gap and shot row.

## Sources

1. **What was watched:** the last 32 seconds (2,048 ticks at 64/s) of what the panel took, kept across seeks ([`hud_history_store.h`](../plugin/cs2-server-plugin/hud_history_store.h), `HudRetention`). A seek back into that window replays the graph's samples and the shot tracker's calls in order, so markers, the last burst and its timing come back exactly.
2. **The history file:** `hud-launcher.exe` runs `hud-history.exe` (next to it) in the background while CS2 loads. It reads the demo once (7 to 9 s for 400 to 460 MB on its own, about 20 s while CS2 loads) and writes every player's state on every tick. Any seek or switch of player then has the 10 seconds before it.

Once lined up, the file wins; watched ticks fill only ticks it lacks, or everything without a file. Right after a seek CS2 drops a frame or two and shows the tick before's state; the file has the demo's own value. The file also feeds the live panel: while it follows the player's clock ([measurement-spec.md](measurement-spec.md), Which tick), and for every live shot's facts from the shot table.

The graph keeps each tick's first frame (`HudSpeedHistory::Store`), as the per-tick log does: at 135 fps and up a later frame can already hold the next tick's keys and weapon, never its speed (finding 35).

The plugin turns the file's raw fields into speed, limit, colours and verdicts with its own code (`HudRecordFromFile`), so the HUD's rules stay in one place. A seek reads only the stretch it needs: 1,280 ticks of one player.

A rebuild keeps to the player's current life: a death or another pawn before it ends it. On a tick after a death it keeps the dead ticks and the life before them, as watching does (finding 74).

These read the whole file with the HUD's shot rules ([`hud_shot_index.h`](../plugin/cs2-server-plugin/hud_shot_index.h)), leaving out what isn't in the match: the control panel's ◁ BAD SHOT ▷ (bad shots of the player on screen in duels: rifle or Deagle, by the shot record's gun, 2 s before a kill or death by another player; findings 66, 72), the duel and kill steps, the launcher's summary when CS2 closes, and the site's report page (`rules.wasm`, finding 71). The plugin indexes the file on a background thread when the demo starts (0.4 to 0.8 s for a 60 MB file). The index matches the shot report (findings 39, 42).

The launcher keeps the files in `%LOCALAPPDATA%\cs-demo-ui\history` as `<demo name>-<hash>.hudhist`, the hash over the demo's path, size and date and the reader's SHA-256: the same demo reuses its file, a moved demo or a new release's reader writes a new one. The newest five are kept; `.partial` files over an hour old go.

## Making the file

[`tools/history`](../tools/history/main.go) reads the demo with the validation's parser (demoinfocs-golang, pinned) and stores what the plugin reads from the game (the tables below). The velocity is the demo's `m_vecVelocity`, which CS2 decodes into the `m_vecServerVelocity` the HUD reads. Shots are the game's FireBullets records ([measurement-spec.md](measurement-spec.md), 10); a demo without any keeps the `weapon_fire` events minus empty-magazine clicks, as `tools/reference` does.

A FireBullets record arrives in the shot tick's packet ahead of that tick's entity update: read on arrival, the state is the tick before's ("before" fields below); read at the frame's end, the shot tick's.

The reader has two other uses: `-repair-to` writes a copy CS2 can play of a demo it crashes on, and exits 3 when the demo plays as it is (finding 57); `main_js.go` builds it for the browser as the report page's `history.wasm` (finding 71).

## Format

Written by [`format.go`](../tools/history/format.go), read by [`hud_history_file.h`](../plugin/cs2-server-plugin/hud_history_file.h). Raw and little-endian, in this order: header, player table, records, shot table, kill table, kick table. 70 MB for a 66-minute HLTV map (10 players, 252,000 ticks). Strings are UTF-8, cut at a character boundary, NUL-terminated. In the tables a float NaN is unknown.

The plugin reads versions 1 to 9:

| Version | Adds | Older files read |
| --- | --- | --- |
| 1 | Header, player table, records | |
| 2 | Record flag bits 4 and 5 (hits, [`hud_hits.h`](../plugin/cs2-server-plugin/hud_hits.h)) | without hits |
| 3 | Record flag bit 6 (in the match) | as all in the match |
| 4 | State bits 6 and 7 (stance, for the burst rule, [`hud_recovery.h`](../plugin/cs2-server-plugin/hud_recovery.h)) | as standing |
| 5 | Shot table; header flag bit 1, header bytes 88–95 | with each record's shot count, no table |
| 6 | Kill table; header 104 bytes | without kills |
| 7 | Shot flag bit 3 (did damage to an enemy) | without it: damage marks stay white |
| 8 | Velocity modifier: record bytes 24–27 and flag bit 7, records 28 bytes (TAGGED on the player's own tick, finding 55) | 24-byte records; TAGGED from the live readings |
| 9 | Kick table; header 112 bytes | without kicks |

### Header

| Offset | Type | Field |
| --- | --- | --- |
| 0 | char[8] | `HUDHIST\0` |
| 8 | u32 | version, 9 |
| 12 | u32 | header size: 112 (version 9), 104 (6 to 8), 96 (before 6) |
| 16 | u32 | player entry size, 64 |
| 20 | u32 | record size: 28 (version 8 on), 24 (before) |
| 24 | u32 | player count |
| 28 | i32 | first tick |
| 32 | i32 | tick count |
| 36 | f32 | tick interval, s |
| 40 | u64 | demo size, bytes |
| 48 | u32 | flags: bit 0, shots from `weapon_fire` events; bit 1 (`flagShotTable`), shots from FireBullets records, each in the shot table. Neither: from the weapons' `m_fLastShotTime` changes |
| 52 | u32 | 0 |
| 56 | char[32] | map name |
| 88, 92 | u32 | shot table: entry count, entry size 80 |
| 96, 100 | u32 | kill table: entry count, entry size 64 |
| 104, 108 | u32 | kick table: entry count, entry size 24 |

### Player table

At the header size, one 64-byte entry per player:

| Offset | Type | Field |
| --- | --- | --- |
| 0 | u64 | Steam ID; 0 for a bot, found by controller index |
| 8 | u32 | controller entity index |
| 12 | u32 | 0 |
| 16 | char[48] | name |

### Records

Player count × tick count, player by player, tick by tick from the first tick, so one player's stretch is one read.

| Offset | Type | Field |
| --- | --- | --- |
| 0, 4 | f32 | velocity x, y (`m_vecServerVelocity`) |
| 8 | u64 | keys of the user command the server ran on the tick (`InputBitMask_t`) |
| 16 | u16 | active weapon's `m_iItemDefinitionIndex`, 0 none |
| 18 | u16 | pawn entity index, 0 none |
| 20 | u8 | flags (below) |
| 21 | u8 | four 2-bit states, 0 unknown, 1 no, 2 yes: bits 0–1 on the ground (`m_hGroundEntity` set), 2–3 scoped (`m_bIsScoped`), 4–5 secondary weapon mode (`m_weaponMode` 1), 6–7 crouched (`FL_DUCKING` in `m_fFlags`) |
| 22 | u8 | gun shots fired on the tick; with header flag bit 1, the shot table's count for this player and tick |
| 23 | u8 | 0 |
| 24 | f32 | `m_flVelocityModifier` with flag bit 7, else 0 |

| Flag bit | Set when |
| --- | --- |
| 0 | the player had a pawn |
| 1 | alive (`m_lifeState` 0) |
| 2 | the velocity was read |
| 3 | the demo had sent this player's keys by this tick |
| 4 | the velocity modifier was read on this tick and the one before, alive on both |
| 5 | hit: the modifier dropped by more than 0.001 since the tick before |
| 6 | in the match: a round's freeze time has ended outside warmup, and it isn't warmup now (as `tools/shotreport` counts) |
| 7 | the velocity modifier was read on this tick, alive: bytes 24–27 hold it |

### Shot table (version 5)

After the records: every gun shot as the game recorded it, so the HUD judges a shot by the game's values after a seek too ([measurement-spec.md](measurement-spec.md), 11 and 12). One FireBullets record per trigger pull, on the tick it arrives with, the shooter from its pawn handle. Sorted by tick, then player; the writer checks the order and each record's shot count before writing.

| Offset | Type | Field |
| --- | --- | --- |
| 0 | u32 | player (player table index) |
| 4 | i32 | tick |
| 8 | u16 | the record's `item_def_index` |
| 10 | u16 | flags: bit 0, the record had `Extra` (matchmaking); bit 1, the shooter's pawn was dead at the end of the tick (`m_lifeState`, `m_iHealth`); bit 2, the record's `mode` is 1 (the gun's secondary mode as fired: scoped, burst, silencer off; the Dual Berettas' hand), the mode Rule F judges the shot in; bit 3 (version 7), the shot took health from an enemy, by the shot report's pairing ([shot-report.md](shot-report.md), Hits) |
| 12, 16 | f32 | the record's inaccuracy, spread |
| 20 | f32 | recoil index before: the firing weapon's `m_flRecoilIndex` at the end of the tick before, which times the shot tick's own recovery when it ran before the shot (the record's `recoil_index` has decayed a tick more on exactly those shots, finding 39) |
| 24, 28 | f32 | `Extra`'s movement and air terms |
| 32 | f32 | penalty before: the firing weapon's `m_fAccuracyPenalty` at the end of the tick before |
| 36 | f32 | penalty after: the same at the end of the shot's tick, with the shot's own firing penalty. No rule reads it: a scoped AWP or SSG 08 shot sets it exactly to the unscoped floor |
| 40 | f32 × 3 | hit punch at the end of the tick before: `m_pAimPunchServices.m_unpredictableBaseAngle` (pitch, yaw, roll) |
| 52 | f32 | attack time − that punch's base time (`m_unpredictableBaseTick` / 2), in ticks |
| 56 | f32 × 3 | hit punch at the end of the shot's tick |
| 68 | f32 | attack time − that punch's base time |
| 72, 76 | f32 | `Extra`'s aim punch pitch, yaw; the plugin doesn't read them |

The firing weapon is the active one, or the shooter's gun of the record's definition, read again at the frame's end even when the shooter dropped it (death) or switched away. Attack time = the shot tick's `m_predictableBaseTick` / 2 + `m_predictableBaseTickInterpAmount` − 0.5: a shot writes its own recoil's base half a tick after itself (finding 41). Storing the difference keeps float32 precision.

Checked against an independent FireBullets extractor and `tools/reference -shots` (finding 42).

### Kill table (version 6)

After the shot table (or the records, without one): every `player_death`, for the panel's duel and kill steps ([`hud_kills.h`](../plugin/cs2-server-plugin/hud_kills.h)). Sorted by tick. The plugin finds where each fight started in the shot table: the killer's shots ending in the kill, no gap over 2 s, none over 10 s back, the last within 1 s of it.

| Offset | Type | Field |
| --- | --- | --- |
| 0 | i32 | tick |
| 4 | u32 | killer (player table index); 0xFFFFFFFF the world (a fall, the bomb) |
| 8 | u32 | victim |
| 12 | u32 | assister; 0xFFFFFFFF none |
| 16 | u16 | the killing weapon's `m_iItemDefinitionIndex`, 0 unknown (a grenade's entity is often gone) |
| 18 | u16 | flags: bit 0 headshot, 1 wallbang, 2 through smoke, 3 no scope, 4 attacker blind, 5 team kill, 6 in the match (as the records' bit 6), 7 flash assist, 8 after the bomb was planted in the round |
| 20 | u16 | round: 1 for the first, as CS2 counts (rounds played + 1); 0 unknown |
| 22 | u16 | 0 |
| 24 | f32 | round seconds, since the freeze time ended; NaN in freeze time, before the first round, and without the demo's tick rate |
| 28 | f32 | round time (`m_iRoundTime`): CS2's clock shows round time − round seconds |
| 32 | f32 | distance between killer and victim, units |
| 36 | char[28] | the parser's weapon name ("AK-47", "HE Grenade"; "M4A1" is the M4A1-S) |

Checked on FACEIT 3 (Cache): 181 deaths, 178 in the match, as the shot report counts; every gun kill has a fight.

### Kick table (version 9)

After the kill table: where each hit punch starts, so the HUD can time a hit's aim punch ([`hud_game_shot.h`](../plugin/cs2-server-plugin/hud_game_shot.h), `HudHitPunchTicksUntil`). Sorted by tick, then player, at most one per player and tick.

| Offset | Type | Field |
| --- | --- | --- |
| 0 | u32 | player (player table index) |
| 4 | i32 | tick the base changed on |
| 8 | f32 × 3 | `m_unpredictableBaseAngle` at the end of that tick (pitch, yaw, roll) |
| 20 | u32 | 0 |

A kick is a tick on which the pawn's `m_pAimPunchServices.m_unpredictableBaseTick` changed to a value other than 0, on the same pawn as on the last tick read; a new pawn, or a player's first tick, only sets the base. The base counts the pawn's own ticks, a few hundred off the demo's, so only the change marks the hit.

- A gun hit to the body or a bare head kicks on the damage tick; arm, leg and helmeted head hits don't. Some HE hits and the bomb's kick too, fire and knife don't, and a bomb's blast kicks (−10, 0, 0) without damage.
- The records' hit flag (bit 5) comes 2 ticks after its kick: the modifier drops after the punch is set. None follows a kick on the tick the pawn died, one while the modifier is still lower from an earlier hit, or the bomb's (it leaves the modifier alone).

Checked on 4 demos against a scratch extractor of every frame's base, angle and `player_hurt` with its hit group (finding 56): every kick with the same player, tick and angle bits. Of the hit flags with a kick up to 6 ticks before, the nearest is 2 ticks before on 743 of 751, 1 tick on 4, and 6 ticks on 3: an arm or leg hit after a body hit, which a wider window would pair with the wrong kick.

### No network code

demoinfocs-golang can also read a live CSTV broadcast over HTTP. One check in its `NewParser` (was it given a broadcast reader?) links Go's `net/http`, dialler included, into any program using the parser. [`tools/history/build.ps1`](../tools/history/build.ps1) builds `hud-history.exe` without it:

- verifies every module against `go.sum` (`go mod verify`) and `pkg/demoinfocs/parser.go` against its SHA-256;
- removes exactly the import and the three-line check from a copy of the module and builds against the copy through its own `go.mod` (`-modfile` with a `replace`), so `tools/history/go.mod` stays the plain pin;
- fails if any `net` package or the broadcast reader is still in the build (`go list -deps`).

The build is reproducible: the Go toolchain pinned in `tools/pins.txt` (`GOTOOLCHAIN`), `-trimpath`, no VCS stamps or build ID. `tools/third_party.py go-check` checks the linked modules are exactly those `THIRD-PARTY-NOTICES.md` lists. Checked: patched and plain builds write byte-identical files (FURIA vs NaVi Ancient and Cache), and `go tool nm` on an unstripped build finds no `net`, `syscall.Socket`, `Connect`, `Bind` or `Listen`.

## Lining the file up

The file uses the parser's ticks; the game's demo tick counter is a tick or two off, depending on playback speed. The plugin uses the file only once it lines up with the screen (`HudAlignHistoryFile`):

- It compares the speed of every kept moving tick with the file's, within 0.01 u/s, at offsets around the expected one.
- It aligns by the *shown* tick (the server tick of the state on screen), not the demo tick, which the shown state trails by 1 to 3 ticks on a third of frames at 4x. By shown tick every tick matches at any speed, with one offset per demo.
- It needs at least 95% of at least 64 moving ticks to match, with no other offset close, so a file from another demo is never used. A new demo starts the search over ([82](validation.md#82-a-second-demo-got-the-first-demos-graph)). On success it logs `history file lines up at shown tick …: 114 of 114 moving ticks match`.

A rebuild maps each demo tick to the file by the shown tick's usual lead at the current speed: the largest lead seen at least three times, since the shown state only lags.

CS2 decodes the quantized velocity about one part per million larger than the parser: at most 0.00026 u/s, far below a shown digit or the 0.05 u/s borderline band.

## Limits

- **The file needs the launcher,** or `HUD_HISTORY_FILE` set for CS2. Without it a seek gets back only what was watched in the last 32 seconds; elsewhere it starts empty.
- **The file lines up after 64 moving ticks are watched** (about a second of someone running). Until then a seek uses only what was watched; once it lines up, the graph on screen is rebuilt with what came before.
- **The live tick right after a seek** comes from the game: for a frame or two CS2 can show the tick before's state.
- **Demos before protocol 14089** carry no networked velocity, so the file has no speeds and isn't used.

## Checks

Proof: finding 36. A rebuild takes 0.3 to 3 ms, once per seek; keeping the watched ticks costs about 1 µs a frame.

A run logs the whole graph and shot tracker (`hud-graph.csv`, every sample with its float bits) on chosen ticks (`HUD_DEV_GRAPH_DUMPS`) and on each rebuild; [`tools/compare_graph.py`](../tools/compare_graph.py) compares two runs tick by tick. Data: `m4/history-proof`. To rerun:

```bash
powershell -NoProfile -File tools/testbench.ps1 -Demo <demo> -Csv -HistoryFile <demo>.hudhist -GraphDumps "129780:8,130300:8" -Exec "demo_gototick 127309"
python -I tools/compare_graph.py watched-graph.csv seeks-graph.csv --restores --speed-tolerance 0.001 --reference <demo>.reference.csv
```

Expected differences: watching takes a new weapon a tick before the demo has it (finding 8), and a frame the watched run didn't draw has no speed. The file has the demo's values on both.

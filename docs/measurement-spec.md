# Measurement spec

What each panel value means, its source, check and tolerance. How the checks run, and the findings cited as "finding N": [validation.md](validation.md).

## Rules

1. **Truth is what the game computed for that tick.** Stand-in: the demo, read by a second parser ([demoinfocs](../tools/reference/main.go)). Where the demo can't say (spread, sub-tick timing), truth needs the game's own values (G2).
2. **An independent check shares nothing with the HUD**: no code, tables or constants. The independent check is the reference parser ([tools/reference](../tools/reference/main.go)) with [compare_reference.py](../tools/compare_reference.py). It reads demos with the same library as the history writer (demoinfocs), so a fault in that library can show in both. The history writer ([tools/history](../tools/history)) and the shot report ([tools/shotreport](../tools/shotreport)) are ports of the HUD's rules, not checks. Two crossings on purpose: the check reads the weapon table generated from the game's files, and [test_rules_in_sync.py](../tools/test_rules_in_sync.py) fails when a constant in the check's own code differs from the HUD's (finding 42).
3. **Everything shown belongs to one tick**, logged next to every value.
4. **Unknown is shown as unknown,** never as a default that looks like data.
5. **One rule, one implementation.**
6. **Every mismatch gets a cause.** A pass rate below 100% is a list of cases to explain, not a margin.

## Which tick

"The tick shown" is the spectated player's own tick while the panel follows their clock, else the tick on screen.

- With TrueView (`cl_demo_predict`, which the launcher turns on), CS2 draws the spectated player from their user commands, 1 to 7 ticks past the server snapshot on screen.
- The player's tick is the newest their simulation time has reached, at least the tick on screen ([`hud_player_clock.h`](../plugin/cs2-server-plugin/hud_player_clock.h)). Another player or pawn, a death, a skip, or a lead over 32 ticks starts it over.
- The panel, graph, keys and shot row follow it, with the history file's values, once the file lines up and TrueView has run the player ahead on 4 ticks on screen in a row (finding 55). Otherwise they're on the tick on screen.
- While following, the file feeds the graph tick by tick ([`HudFileFollower`](../plugin/cs2-server-plugin/hud_history_store.h)). A gap in the file up to 8 ticks carries the tick before's state on, without its shots and hit; a longer one ends the life. The panel holds the life's last tick until the picture shows the death. A jump over 64 ticks starts over.
- Once TrueView runs the player ahead, frames whose tick on screen came from that player's own time don't count toward the lead the history file lines up by.
- The log's `panel_*` columns hold what the panel shows while it follows; the other columns, word and texts included, stay on the tick on screen. `tools/check_player_clock.py` checks the `panel_*` columns against the reference and the player's position on the same frame.

## What the panel shows

| # | Shown | Status |
| --- | --- | --- |
| 1 | Weapon name | Independent |
| 2 | "scoped" | Independent |
| 3 | Limit ("limit 77", the bar's mark) | Independent max speed; 0.34 shared (G2) |
| 4 | Speed (the large number) | Independent code, same demo field |
| 5 | State word, its colour, the bar colour | Independent; 0.34 shared (G2) |
| 6 | Distance ("12 under limit", "at the limit") | Consistency only: inputs checked by 3 to 5 |
| 7 | Bar fill | **Not checked** (G11) |
| 8 | Speed graph | Independent, drawing not checked |
| 9 | Key lanes (W, A, S, D, WALK, DUCK) and the keys panel | Independent |
| 10 | Shot markers | Independent |
| 11 | Shot verdict (ACCURATE, MOVING, RECOVERING, IN AIR, AT LIMIT without a record, UNKNOWN) | Independent; the game's own terms (finding 40) |
| 12 | Shot timing ("stopped 47 ms before", "tagged 47 ms before", "31 ms too early", "landed 120 ms before"), "punched 1.4° · clean in 60 ms" and its strip | Independent; 0.34 shared (G2) |
| 13 | Shot details (speed at the shot, "1st of 4", "1.2 s ago") | **Not checked** |
| 14 | First shots (logged, no longer drawn) | Independent; 0.34 and the recovery times shared (G2, G6) |
| 15 | Slow-motion glide (speed between two ticks) | Independent |
| 16 | Hit marks (impact burst and pink drop on the graph), TAGGED "slowed to N%" | Independent; the HUD doesn't read the events |
| 17 | A shot that did damage (its mark green) | Independent code, same game events |
| 18 | A hit's aim punch time ("+42 ms" over its mark) | Independent reading; the model shared (finding 41) |
| 19 | Latency ("latency 80 ms · 5.1 ticks", top left of the screen) | Independent reading, same demo field |
| 20 | The killer's speeds on the victim's screen ("fired at … · on screen …") | Two other parsers (finding 69) |
| 21 | Bad shots (◁ BAD SHOT ▷) | A second implementation in Python (finding 66) |

## Each value

### 1. Weapon name

- **Means:** the spectated player's active weapon on the tick shown. Knife skins show "Knife".
- **Source:** the active weapon handle, read right after the network update (`FRAME_NET_UPDATE_POSTDATAUPDATE_END`, finding 8); class name to display name in [`hud_panel_model.cpp`](../plugin/cs2-server-plugin/hud_panel_model.cpp).
- **Tolerance:** 100% against the reference's active weapon, ignoring 2 ticks either side of a switch.

### 2. Scoped

- **Means:** scoped in on the tick shown. **Source:** the pawn's `m_bIsScoped`. **Checked:** logged against the reference's scope flag, for information (T4); the limit check covers it.

### 3. Limit

- **Means:** the highest speed at which moving adds no inaccuracy, for this weapon in its current mode. Rounded to the unit.
- **Source:** `0.34 × m_flMaxSpeed` (0.34: G2, finding 32). Max speed by item definition index from [`hud_weapon_speeds.generated.h`](../plugin/cs2-server-plugin/hud_weapon_speeds.generated.h), generated from the game's `weapons.vdata` (GameTracking-CS2); mode from `m_weaponMode` or `m_bIsScoped` ([`hud_weapon.h`](../plugin/cs2-server-plugin/hud_weapon.h)).
- **Tolerance:** exact. Checked by "limit", every tick within 0.01 u/s of max speeds measured from the corpus ([`validation/weapon_speeds.json`](../validation/weapon_speeds.json), [`tools/measure_weapon_speeds.py`](../tools/measure_weapon_speeds.py): the speed players settle at running with each weapon). Weapons with too little running (G1) are checked against the game's data only.

### 4. Speed

- **Means:** horizontal speed on the tick shown, in u/s, rounded to the unit. In slow motion, blended between the tick before and this one (15).
- **Source:** horizontal length of the networked `m_vecServerVelocity`; on demos without it, position change over at least 6 ticks ([`hud_velocity.h`](../plugin/cs2-server-plugin/hud_velocity.h)).
- **Tolerance:** against the reference's `m_vecVelocity` (finding 32): 1 u/s or 1% (networked), 3% (position change), on at least 99% of ticks; no tick above 400 u/s.

### 5. State word and colours

- **Means:**

  | Word | When | Colour |
  | --- | --- | --- |
  | ACCURATE | on the ground, under the limit | green |
  | AT LIMIT ("may be inaccurate") | within 0.05 u/s of the limit either way | yellow |
  | MOVING | on the ground, above it | amber; red above 0.95 of max speed |
  | IN AIR | not on the ground | red |
  | SPEED | weapons without a limit (knife, grenades, C4, Zeus) | |
  | UNKNOWN | ground state unreadable (below) | grey |

- **Source:** ground = `m_hGroundEntity` set. Speed rule: `HudSpeedAccuracyFor` ([`hud_weapon.h`](../plugin/cs2-server-plugin/hud_weapon.h)). The ±0.05 u/s band is the demo's precision (findings 10, 32, 33). Borderline shots get AT LIMIT, no timing, and stay out of the first-shot count.
- **Tolerance:** at least 99.5% against the reference's speed, ground flag and own limit (3), ignoring 1 tick either side of a crossing, jump or landing.
- **Unknown:** ground flag unreadable (e.g. a field a CS2 update renamed): UNKNOWN in grey, line "can't tell if in the air"; shots UNKNOWN, no timing, out of the first-shot count (G5). In-game check: `validate.ps1 -ForceGroundUnknown`. Scope unreadable for a gun with a scoped speed: "limit unknown", UNKNOWN, "can't tell if scoped" (finding 49).
- **Open:** a player on a ladder has no ground entity, so should read IN AIR; not yet seen in a log (G7).

### 6. Distance to the limit

- **Means:** how far the speed is from the limit, in whole units, by the word (`HudFormatLimitDistance`, [`hud_panel_model.cpp`](../plugin/cs2-server-plugin/hud_panel_model.cpp)):
  - Accurate: "N under limit"; "just under limit" within 1 unit.
  - At the limit: "may be inaccurate".
  - Moving: "N over limit"; "just over limit" within 1 unit.

  Whole units cut towards the limit, so "N" means at least N. Accurate never reads "over", moving never "under" (G14).
- **Checked:** "panel text": the logged word and line follow from the logged speed, limit and ground state, by a separate Python version of both rules.

### 7 and 8. Bar and graph

- **Means:** speed as a share of the weapon's max speed, limit marked (no limit: scaled to 250 u/s); the graph shows the last 2 to 10 s (`hud_graph_seconds`, default 2 s, 128 ticks), with shots on the curve. The numbers are checked (4), the drawing isn't (G11).
- **Zoom:** the mouse wheel over the graph shows fewer ticks across the same width (1.25 times a notch, down to 0.25 s), the newest at the right edge. It changes no value.
- **Tick numbers:** under the graph, the tick shown at the right edge, and a line with its number at each tick dividing by 50, closer when zoomed in (`HudGraphGridTicks`). "Every tick on the graph" draws a faint line at every tick. The numbers are the demo's ticks, as `demo_gototick` takes them; while the panel follows the player's clock, the player's tick.

### 9. Keys

- **Means:** the keys of the user command the server ran on the tick shown.
- **Source:** each command kept by its `server_tick_executed` ([`hud_keys.cpp`](../plugin/cs2-server-plugin/hud_keys.cpp), finding 1).
- **Tolerance:** against the reference's user commands, at least 99% per key for W, A, S, D, crouch, walk and jump, 95% for fire; same tick as the speed, within 1.
- **Undrawn ticks:** a tick the game drew no frame on gets its keys from the decoder (which keeps each player's last 64 ticks) and a faint mark under the graph; the curve passes over it (G13, checked as "filled keys"). With nothing in the decoder, the lanes hold the previous keys for up to 4 ticks.

### 10. Shots

- **Means:** each gun shot the spectated player fired, on its tick.
- **Source:** the active weapon's `m_iClip1` going down, read after the network update ([`hud_shots.h`](../plugin/cs2-server-plugin/hud_shots.h)), plus any FireBullets record no magazine drop matched, 8 ticks after its tick (`kHudRecordOnlyDelayTicks`). Such a shot by a now dead shooter is taken as fired on the death tick, with the tick before's state, only if its tick was read; otherwise it gets no speed and is UNKNOWN (finding 67).
- **Several shots in one network update** (fast playback; the weapon keeps only the newest `m_fLastShotTime`, finding 29): the fire interval is the weapon's next attack time minus its last shot time. Each earlier shot lies at most one interval per later shot before the newest, and at least one interval per shot up to it after the last shot counted before the update. Fire held from the earliest possible tick through the newest shot is a spray: exact. Else a single press on one possible tick settles the oldest. Else a shot keeps its possible ticks and the verdict they all give, else UNKNOWN. Not for burst fire (FAMAS, Glock) or the R8.
- **Tolerance:** at least 99% found and 99% real, within 2 ticks, paired one to one, against `weapon_fire` events, which the HUD doesn't use (coverage: G8).
- **Game records:** the reference, the history file and the shot report take shots from the game's records (finding 40): one `CMsgTEFireBullets` per trigger pull, on the tick its packet brings, the shooter from its pawn handle. That includes shots on the tick the shooter died and Glock burst bullets 2 and 3, and no empty-magazine clicks.

### 11. Shot verdict

- **Means:** ACCURATE: no movement inaccuracy, and a burst's first shot had recovered from any fresh penalty. MOVING: movement inaccuracy. RECOVERING: a burst's first shot without it, fired while a landing, a re-draw or a scope change still held the gun over the line. IN AIR: not on the ground. AT LIMIT and UNKNOWN: below. Spray recoil (13) and crouching are never a cause.
- **Rule V** (with the game's record; every corpus shot has one): the shot's `CMsgTEFireBullets` record, joined by pawn and tick ([`hud_fire_bullets.h`](../plugin/cs2-server-plugin/hud_fire_bullets.h); rules in [`hud_game_shot.h`](../plugin/cs2-server-plugin/hud_game_shot.h) and the report's [`firebullets.go`](../tools/shotreport/firebullets.go)).
  - Not on the ground: IN AIR.
  - On the ground, the movement term decides: the record's `inaccuracy_move` (`Extra`, matchmaking demos), else its inaccuracy minus the gun's `m_fAccuracyPenalty` of the tick before (finding 40). Negative means the shot tick's recovery ran first: the penalty is taken one recovery tick on (the shot tick's stance, the recoil index of the tick before).
  - Term over 1e-6: MOVING, else ACCURATE. No AT LIMIT (finding 33).
- **Speed rule (the rule of 5),** for a shot without a record and a landing tick without `Extra` (finding 42): speed and ground at the shot's tick, AT LIMIT included.
  - The limit is that of the mode the record says the shot was fired in, a scope-in on the shot's tick too (finding 49). Without a record, the tick before's weapon and scope (finding 17). In fast playback, the limits of the readings it's judged from.
  - Scope unreadable: UNKNOWN for a gun with a scoped speed, and the record's verdict stands (finding 49).
- **Rule F** (RECOVERING), for a burst's first shot accurate by Rule V:
  - X: the penalty the shot used, over the gun's standing floor for its mode (`m_flInaccuracyStand`), whatever the stance.
  - The penalty used: with `Extra`, the inaccuracy less the movement and air terms; else the tick before's, one recovery tick on when the shot tick's recovery ran first (finding 46).
  - Reference: what the shot before of the same gun in this life left, its penalty plus `m_flInaccuracyFire`, over its floor, in the mode it fired in; not the networked penalty after it (an AWP or SSG 08 ends on the unscoped floor). After another gun's shot, one in another life, or none: one `m_flInaccuracyFire`.
  - RECOVERING when X is over a tenth of the reference, by more than 1e-7, and an event lies after the shot before and within 4 s (256 ticks): `landing` (on the ground, not on the tick before), `drew` (the gun drawn) or `scoped` (its mode changed, either way). The shot's own tick counts in its firing mode, so unscoping as it fires is no event. A tick whose tick before the demo lacks (a respawn, a dropped frame) has none. No clock on the event: the penalty decides.
  - Cause: the latest event; on one tick, drew comes before scoped, both before landing. The shot row says "landed/drew/scoped N ms before".
  - A life ends at a death, a new pawn, or more than 32 ticks unseen (finding 45). A draw or mode change needs a weapon held on both ticks (nothing held is unknown), in the shot's life (finding 48).
  - Mode unreadable (a CS2 update hides the scope fields) or ticks not read (fast playback): a mode change can't be seen. Only a gun with a second mode (zoom, burst, a detachable silencer, the R8) hides one, and only for a shot in the mode with the lower floor (a scope-in). Then the row names no cause, and with no event seen the shot is UNKNOWN; an AWP or SSG 08 shot fired scoped is RECOVERING (finding 51).
  - Limit: a crouched shot after a landing whose penalty is under the line above the standing floor counts as accurate, though above the crouched floor.
- **Facts:** from the history file's shot table once it lines up; before that, the ticks the HUD read, where TrueView can put the attack time a tick off, moving only the punch size (finding 42).
- **Fast playback:** a shot on a tick the game skipped gets a verdict only when the readings around it prove it, else UNKNOWN, "too fast to judge: play slower" (G15). Facts the HUD didn't read leave the record unused: the speed rule decides.
- **Tolerance:** at least 99% of paired shots, ignoring shots 1 tick from a change (G9). Against the reference's own reading of the record and the gun's penalty; without a record, its speed against its own limit (3) of the tick before.

### 12. Shot timing

- **Means:** accurate shot: how long the player had been accurate when they fired. Moving shot: how long until they became accurate. Whole ticks × tick length (15.6 ms at 64 ticks), from `HudShotTracker` ([`hud_shots.cpp`](../plugin/cs2-server-plugin/hud_shots.cpp)). Each tick is judged by its own limit while the gun is in hand; once the player holds another item, by the gun's limit of the tick before the shot (finding 73).
- **Shown:** only in the shot row (`HudFormatShotTiming`, G10), first, large, in the verdict's colour. It replaces the verdict word when it says it ("stopped …", "… too early", "no stop within 0.5 s"); IN AIR and RECOVERING keep their word. The row is folded away by default (`hud_shot_info`, INFO).
- **Tolerance:** "shot timing": within 1 tick on at least 99% of bursts whose verdict agrees (the same-tick share is reported too); "timing text": 100%. They check the log's `burst_tick`, `timing_ticks` and `timing_text` against ticks worked out from the reference's own shot tick, speed, limit and ground flag, and a text formatted from them in Python (finding 13). The cause ("landed …") is checked against the reference's own events.
- **"tagged":** an accurate shot whose accurate stretch began on a tick the player was hit (16): "tagged 47 ms before", pink. Checked by "hit stop" (`burst_by_hit` against whether the reference's stretch starts on a drop of its modifier) and "timing text".
- **"punched" (Rule P):** "punched 1.4°" in pink on the details line when the hit punch moved the bullet further than the gun's cone, atan(inaccuracy + spread) of the record. The bullet moves by twice the punch (pitch and yaw) at the shot's attack time. It doesn't change the verdict.
  - Model (finding 41): each part (own recoil, hit punch) steps every half tick (1/128 s): × exp(−8/128), then shortened by 18/128° (to 0 if less is left), linear between steps. The own recoil also has a velocity, × exp(−4.5/128) a step; the hit punch has none. A part under 1/32° reads 0, as does a step past the model's end (3,000 half ticks) or not a number (finding 45).
  - Hit punch: `m_pAimPunchServices.m_unpredictableBaseAngle` from its base time, `m_unpredictableBaseTick` in its unit. The own recoil's base time adds `m_predictableBaseTickInterpAmount`.
  - Base unit: half ticks in the demos and in CS2 up to 1.41.9.5, ticks in 1.41.9.6 (finding 52). Live, the shot tick's own-recoil base within 2 ticks of the shot's tick is in ticks, within 2 ticks of twice it in half ticks. Neither, no shot tick read, or a tick up to 6: punch unknown, no mark.
  - Attack time: `Extra`'s, else the shot tick's own-recoil base time less half a tick (a shot writes it half a tick after its attack, finding 41).
  - Hit inside the shot's own tick: the smaller of the two punches (before and after the tick), so a hit before the shot in that tick is missed.
  - "clean in 60 ms": how much later, at the same inaccuracy, the punch would have been inside the cone. The strip along the row's bottom edge runs from the hit to when the punch reads 0, solid until inside the cone, with a tick at the shot. Both times are found by halving.
  - Checked by "punch" and "punch time" (finding 44).

### 13. Shot details

- **Means:** speed at the burst's first shot ("~" before it when its tick wasn't read), shots in the burst ("1st of 4", "single shot"), and how long ago ("just now"). Not checked.
- **Bursts** ([`hud_recovery.h`](../plugin/cs2-server-plugin/hud_recovery.h), finding 39): a shot starts a burst once the gun has recovered from the shot before, by CS2's recovery from the game's weapon data:
  - Firing inaccuracy falls by a factor of 10 every recovery time. Recovered: the ticks since the shot before, each counted as a share of its own recovery time, add up to one.
  - A tick's recovery time: standing or crouched (the tick's `FL_DUCKING`); between the gun's transition bullets it moves linearly to the final time, by the tick before's recoil index rounded down.
  - The recoil index goes up 1 a shot and, from a tick after the gun could fire again, falls to a hundredth a second (2 ln 10 a second); worked out from the shots.
  - Air ticks count as ground ticks.
  - A gun not in the table: 250 ms.
  - AK-47 tap: 24 ticks standing (0.37 s), 20 crouched, 30 after ten shots.
- **Stance:** the pawn's `m_fFlags`, read at the network update like the ground state (TrueView re-simulates it). Missing after a CS2 update: every tick standing, logged, no panel note.
- **Checked:** the burst rule against the demos' firing penalty (`m_fAccuracyPenalty`, finding 39). A CS2 update could change the decay: the weapon table is regenerated nightly, the rule isn't.

### 14. First shots

- **Means:** the spectated player's accurate first shots out of all their bursts: this round, the demo so far, and the verdicts of their last 12 bursts, up to the tick shown. ACCURATE out of all first shots except UNKNOWN and AT LIMIT; RECOVERING counts against, like MOVING. No longer drawn on the panel: `hud-ticks.csv` logs it, and "first shots" checks it.
- **Source:** [`hud_tally.h`](../plugin/cs2-server-plugin/hud_tally.h). Every player's shots are kept for the whole demo (the spectated one's from the shot row, the others' read at each network update): a player switch or a seek back keeps them, and a shot watched twice counts once. Rounds from `m_nRoundStartCount`.
- **Bursts:** each shot carries whether it starts a burst, from a recovery clock per player fed at every network update. The first shot after a seek, a player switch or fast-forward goes by the shot kept before it: a new burst when that's further back than the gun's recovery. A burst counts only when that long before its first shot was watched (0.51 s for an AK-47).
- **"partial":** part of the round up to the tick shown wasn't watched (a seek past it, fast-forward). Watching from the round's start or its freeze time is complete.
- **Fast playback:** shots on ticks the game didn't read count only with a proven verdict (G15; the rest accepted).
- **Checked:** against the reference's shots, verdicts, stance and round starts, over the stretches watched: "first shots"; every player's shots by "tally found", "tally real", "tally verdict" and "tally speed", record and cause by "tally source" and "tally cause"; rounds by "round".

### 15. Slow-motion glide

- **Means:** at 0.5x and below, number, word and bar glide from the previous tick's speed to this one's, like the game's view; the word changes only between ticks on different sides of the limit.
- **Checked:** "glide" (G4): `hud-frames.csv` has a row per slow-motion frame with the drawn speed, word and line; every speed lies between the reference's speeds of the two ticks, and word and line follow from it.

### 16. Hit marks

- **Means:** a hit cut the spectated player's speed ("tagging"): a pink drop into the tick the cut shows on, and a small impact burst on the tick after the damage, the first whose bullets the hit's aim punch moves. The server cuts the speed a tick later, 2 after the damage (finding 59). While the modifier is under 1, the readout's left says TAGGED and "slowed to N%": the modifier on the tick shown in whole percent, the share of the weapon's max speed the player can reach.
- **Source:** the pawn's `m_flVelocityModifier`, read when a network update ends ([`hud_hits.h`](../plugin/cs2-server-plugin/hud_hits.h)); the drop marks the hit, not the damage events (finding 37). A hit sets it to 0.2 to 0.9, the speed is capped at that fraction of max speed, and it recovers 0.00625 a tick.
- **Hit** (`HudHitDetector`): each reading goes with its own state's tick (the pawn's simulation time), as TrueView hands over states ahead and back. A hit is a reading more than 0.001 under the recovery line through the newest reading, and under the reading of the state before it. Readings on the line move nothing; readings above it, states from before the newest hit, are skipped. A modifier holding still under the line isn't a new cut: the line moves to it.
- **Impact mark** (`HudHitImpactBack`, finding 59): on the tick after the hit's kick (18), which CS2 writes on the damage tick; a hit without a kick (arms, legs, a helmeted head) has its damage 2 ticks before the cut, so the mark goes on the tick before the cut.
- **TAGGED's value** (`HudHitDetector::ModifierAt`, finding 53): from the newest accepted reading at or before the tick shown, carried on at the recovery rate, never past a later reading; a hit can also hold it still for a few ticks. With a hit after that reading, or no reading before, the line is taken back from the newest reading. The readings run up to 6 ticks ahead of the tick shown. While the panel follows the player's clock: the history file's modifier on that tick (version 8).
- **Checked:** "hits real" and "hits found" (each HUD hit is a reference drop and vice versa, within a tick); "hit impact" (the impact mark against `player_hurt`, at least 99%, finding 59); "hit cause" (each has a `player_hurt` 0 to 3 ticks before, `tools/reference -hurts`); "slowed" (`shown_modifier` within 0.0002 of the reference's, within a tick; finding 53). After a seek the hits come from the history file's hit flag (version 2, finding 37).

### 17. Shots that did damage

- **Means:** the bullet took health from an enemy, whatever the verdict: the shot's mark is green instead of white.
- **Source:** the history file's shot table (version 7, shot flag bit 3): [tools/history](../tools/history) pairs each gun's `player_hurt` with a shot by the shot report's rule ([shot-report.md](shot-report.md), Hits) and marks the shot when the victim was on the other team. The HUD doesn't read the events: without the file, or before it lines up, the mark stays white.
- **Checked:** offline against the shot report's hits (finding 54); in game by "connected", `shot_hits_enemy` against the reference's `player_hurt` events with teams (`tools/reference -hurts`), within a tick, target 99%.

### 18. Hit punch time

- **Means:** how long a hit's aim punch moved the player's bullets, from the tick after the damage until the model (Rule P, 12) reads 0, in whole ms over the hit's impact mark ("+42 ms"). "+0 ms": no punch (arms, legs, a helmeted head). Nothing: not known (after a seek with a history file before version 9, or ticks not read live). A hit adds no inaccuracy or spread (finding 56).
- **Source:** the kick is a tick on which `m_pAimPunchServices.m_unpredictableBaseTick` changed to a value other than 0, with `m_unpredictableBaseAngle` then; only the change counts, the value is on the pawn's own clock. Looked for 2 ticks before the speed cut, then 1 (`kHudHitPunchBefore`): live from the ticks kept at each network update (`HudHitPunchMsAt`), after a seek from the history file's kick table (version 9, `HudFileHitPunchMs`).
- **Time:** CS2 writes the kick on the damage tick with its base 2 ticks on. Bullets get the whole kick from the tick after the damage, and it shrinks from the base (finding 59): `HudHitPunchTicksUntil(angle, 0)` plus that one tick (`kHudHitPunchHeldTicks`).
- **Checked:** against the reference's own punch fields, by the same model (finding 41); the kick table against a frame-by-frame extractor ([history.md](history.md), kick table); `compare_graph.py` compares `hit_punch_ms` between the watched and the rebuilt graph; in game: finding 56.

### 19. Latency

- **Means:** how far ahead of the server the spectated player's client ran when it made the command the server ran on the tick shown, in ms and ticks. It is what the player's own view led the server by, and what TrueView replays by. The scoreboard's ping is lower: it leaves out the client's buffering. Off by default ("Latency" in the menu).
- **Source:** `CBaseUserCmdPB.prediction_offset_ticks_x256` of that command, kept with its keys by `server_tick_executed` ([`hud_keys.h`](../plugin/cs2-server-plugin/hud_keys.h)). ms = ticks × the demo's tick length. Nothing shown when the demo doesn't carry it.
- **Checked:** `latency_ticks` in the log against the reference's own reading of the field (finding 60).

### 20. The killer on the victim's screen

- **Means:** on a death or duel step that lands in the victim's eyes, two speeds of the killer. "fired at": on the tick of the shot that killed. "on screen": on the tick the victim's screen was drawing when the victim made the command the server ran on that shot's tick, with how far behind that was in ms. It is the picture the victim's last counted move was made on, not the frame that showed their death, which came later.
- **Source:** the shot is the killer's last by the kill's tick, at most a tick before it (`HudKillShotOf`). The screen's tick is the shot's tick minus the victim's latency (19) on it (`HudSeenTick`): a player's screen draws the others their latency behind the player's own time (finding 69). Both speeds are the history file's, the second between two ticks (`HudFileSpeedAt`). Red is over the limit of the gun and mode the shot was fired with: its record's, without one the tick before's (finding 81).
- **Not shown:** kills without a shot (grenade, knife), and demos without latency.
- **Checked:** the log's line against the demo read by two other parsers (finding 69).

### 21. Bad shots

- **Means:** the control panel's ◁ BAD SHOT ▷ visits the player on screen's burst first shots that were MOVING, IN AIR or RECOVERING, fired in the match with a rifle or the Deagle, at most 2 s before a kill or death of that player by another player. Each jump plays the 1.5 s before the shot and pauses 0.5 s after it.
- **Source:** the whole history file through the HUD's rules ([`hud_shot_index.h`](../plugin/cs2-server-plugin/hud_shot_index.h), [`hud_kills.h`](../plugin/cs2-server-plugin/hud_kills.h)); the gun is the shot record's, not the item in hand (finding 72).
- **Checked:** the rule written again in Python on every CS2 corpus demo, agreeing on all 4,967 bad shots, and in game (finding 66).

## Gaps

| Gap | Open | How to close |
| --- | --- | --- |
| G7 | Ladders read as IN AIR | Find ladder ticks in the corpus (move type in the reference); decide what to show |
| G8 | Shots and verdicts are covered for few weapons and situations | Coverage table from the reference: ticks and shots per weapon, mode and situation, flagging thin ones |
| G9 | Ticks and shots next to a crossing are left out of the checks | Score them separately, at the same-tick standard |
| G11 | What's drawn isn't checked | Reference images of [`tools/hud_preview`](../tools/hud_preview) for fixed frames, compared in CI |

All four can be closed offline, without CS2.

| Gap | Closed | Now |
| --- | --- | --- |
| G1 | Checking the limit | Against corpus max speeds (3). Left: 12 weapons and the scoped SCAR-20, with too little running in the corpus |
| G2 | 0.34, 0.95, horizontal speed and sub-tick timing in CS2 | Moving costs accuracy above exactly 0.34 of max speed, by the horizontal speed of the shot's tick (finding 32); AT LIMIT where the demo can't tell (5, finding 33); the jump's penalty after landing is RECOVERING (Rule F; findings 34, 42) |
| G3 | Checking shot timing | 12, finding 13. Left: frame rates well under 64 fps |
| G4 | Logging the slow-motion glide | "glide" (15) |
| G5 | An unknown ground flag | UNKNOWN (5) |
| G6 | A verdict beyond speed | Bursts by the gun's recovery (13), Rule V and Rule F (11); findings 39, 40, 42 |
| G10 | Two implementations of the accuracy rule and the timing text | One each: `HudSpeedAccuracyFor` (with `HudLiveStateFor`, 5) and `HudFormatShotTiming` (12) |
| G12 | First shots across seeks and player changes | Per round and player, with the demo so far and "partial" (14; findings 15 to 17) |
| G13 | Keys on ticks without a frame | From the decoder (9) |
| G14 | "at the limit" next to MOVING | The line follows the word (6) |
| G15 | Shots above 1x, which took the frame's tick and speed | Shots on their own tick (`m_fLastShotTime`, 10); a skipped tick's shot gets a proven verdict or UNKNOWN, no timing (11). The rest at fast playback is accepted |

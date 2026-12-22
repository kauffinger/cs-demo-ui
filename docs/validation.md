# Validation

The HUD's numbers checked tick by tick against an independent demo parser, and its shot rules against the game's own
per-shot values. What each number means and what checks it: [measurement-spec.md](measurement-spec.md).

## Status

22 Dec 2026.

- **Corpus:** the 15 demos that play on current CS2 (5 HLTV, 5 matchmaking, 5 FACEIT) pass every check: 64 segments,
  217,102 eligible ticks (3 Nov 2026, CS2 1.41.9.4 and 1.41.9.5). Later rules were checked on segments of the same
  demos; each finding gives its run.
- **CS2 1.41.9.7** (11 Nov 2026): plays with CSDM's fix; two demos rechecked ([58](#58-cs2-14197-crashed-with-the-plugin)).
- **CS2 1.42.0.1** (7 Dec 2026): needs no change; the same two demos rechecked ([68](#68-cs2-14201-needs-no-change)).
- **CS2 1.42.0.2** (16 Dec 2026): needs no change; the same two demos rechecked ([76](#76-cs2-14202-needs-no-change)).
- **Hit marks** (17 Dec 2026, CS2 1.42.0.2, a Linux build and a Windows run): segments of four matchmaking demos pass every check but one limit tick ([78](#78-a-state-read-ahead-gave-the-detector-false-hits)).
- **Tests:** T3, T5, T6, T8 pass. T10 isn't covered ([9](#9-no-corpus-demo-tests-t10)).
- **Open:** [38](#38-in-slow-motion-the-word-reads-in-air-a-fraction-of-a-tick-early) IN AIR a frame early in slow motion; [44](#44-how-long-a-punch-costs-the-shot) first-shot count after the camera leaves a dead
  player (also in v1.5.0); [52](#52-on-cs2-14196-the-hud-misread-the-aim-punch-of-live-judged-shots) state shown 4 ticks off on a FACEIT segment; [55](#55-the-panel-on-the-players-own-clock) hits and deaths early on
  the graph, panel trails at 2x; [56](#56-a-hits-aim-punch-time-over-each-hit) no player on a local-server demo.
- **Accepted** (fast playback, G15): [43](#43-at-4x-a-hit-mark-can-show-without-a-hit) a hit mark without a hit at 4x; a shot on the update its shooter dies
  in; 2 of 227 watched shots a tick early on MM_4 at 4x, cause unknown.

## Method

1. **Reference.** [`tools/reference`](../tools/reference/main.go) reads the demo with
   [demoinfocs-golang](https://github.com/markus-wa/demoinfocs-golang) at commit `3818448a5324` (pinned in `go.sum`, [62](#62-demos-from-cs2-14197-had-no-history-file)). One row per
   server tick and player: position, velocity (networked `m_vecVelocity`; position deltas before protocol 14089), weapon,
   mode, scope, accuracy penalty, the keys of the user command the server ran that tick, ground state
   (`m_hGroundEntity`).
   - `-shots`: every gun shot from `weapon_fire` events, else `m_fLastShotTime` changes; the HUD counts `m_iClip1`
     going down instead. Empty-magazine clicks are marked `dry` and left out ([15](#15-the-reference-counted-empty-magazine-clicks-as-shots)).
   - `-rounds`: round start ticks (demoinfocs' `RoundStart`). The HUD counts `m_nRoundStartCount`.
   - `-hurts`: `player_hurt` events, both teams, and whether a gun did it ([37](#37-hit-marks-and-tagged), [54](#54-graph-zoom-and-a-mark-at-a-shot-that-did-damage)).
2. **In-game log.** [`tools/testbench.ps1`](../tools/testbench.ps1) `-Csv` plays the demo in the CS2 test copy with
   `HUD_CSV=1`. The plugin writes `hud-ticks.csv`, one row per demo tick shown, for the watched player, as the panel
   shows it; also `hud-frames.csv` (every frame), `hud-undrawn.csv` (ticks without a frame), `hud-shots.csv` (every
   player's shots).
3. **Comparison.** [`tools/compare_reference.py`](../tools/compare_reference.py) joins the two on player and server
   tick and applies the checks below. [`tools/validate.ps1`](../tools/validate.ps1) runs all three for one demo.

### Checks

| Check | Pass |
| --- | --- |
| Speed | Within 1 u/s or 1% (networked), 3% (position deltas), on ≥99% of eligible ticks |
| Limit | 0.34 of the weapon's measured max within 0.01 u/s, 100% of ticks, ignoring 3 ticks either side of a weapon or scope switch |
| Threshold | Accurate, at limit or over agrees on ≥99.5%, ignoring 1 tick either side of a crossing |
| Weapon | 100%, ignoring 2 ticks either side of a switch |
| Keys | ≥99% per key for W, A, S, D, crouch, walk, jump; fire ≥95% |
| Key timing | Keys from the same tick as the speed, within 1 tick |
| Spikes | No speed over 400 u/s the reference doesn't have within a tick ([26](#26-the-comparison-lined-a-fast-playback-log-up-by-its-demo-tick)) |
| Ground | ≥99.9%, within a tick ([21](#21-with-trueview-jumps-and-landings-showed-2-ticks-early)) |
| Shots found, shots real | ≥99% of reference gun shots have a HUD shot within 2 ticks, paired one to one, and the other way round |
| Shot verdict | ≥99% of paired shots, ignoring shots 1 tick from a change |
| Shot timing | The shot row's ticks (accurate how long before, or how early) within 1 tick of the reference's own, ≥99% of bursts whose verdict agrees |
| Timing text | The shot row's text says what its ticks give ("stopped 47 ms before", "31 ms too early"), 100% of bursts |
| Panel text | The word and the line under it follow from the speed, limit and ground shown, 100% of ticks |
| Glide | In slow motion every frame's drawn speed lies between the reference's of the tick before and the tick shown, and the word agrees, 100% of frames |
| Filled keys | Lane keys on ticks without a frame agree with the reference, all keys at once, ≥99% |
| Round | Each change of the round counter within 2 ticks of a reference round start, and each start watched across has one, 100% |
| Tally found, tally real | Every player's tally shots against every player's reference shots in the stretches watched, ≥99% both ways |
| Tally verdict, tally speed | Verdict ≥99%, ignoring shots 1 tick from a change; speed within 1 u/s or 1% on ≥99% |
| First shots | The panel's counts (round and demo, accurate of all, "partial") equal the reference's for the stretches watched, 100% of ticks; where the HUD's tick may differ by one, either answer passes |
| Reference | The reference has ≥99% of the log's ticks: fewer means a file cut short ([84](#84-the-checks-passed-with-values-missing)) |
| Ground read | The log has the player's ground state on ≥99% of ticks (left out with `-ForceGroundUnknown`) |
| Shot known, tally known | No "unknown" where the log has the ground, speed and one limit around the shot, ≥99% |
| Slowed | The modifier shown within 0.0002 of the reference's, within a tick, ≥99% ([53](#53-tagged-and-hit-lines-on-the-panel)) |
| Connected | `shot_hits_enemy` against the reference's `player_hurt`, within a tick, ≥99% ([54](#54-graph-zoom-and-a-mark-at-a-shot-that-did-damage)) |

Also, thresholds in `compare_reference.py`: hits real, hits found, hit cause, hit stop ([37](#37-hit-marks-and-tagged)); shot source, fresh
penalty, shot cause, punch, tally source, tally cause ([42](#42-shots-are-judged-by-the-games-record-and-a-bursts-first-shot-must-have-recovered)); punch time ([44](#44-how-long-a-punch-costs-the-shot)). The player's-clock columns:
[`tools/check_player_clock.py`](../tools/check_player_clock.py) ([55](#55-the-panel-on-the-players-own-clock)). Matches within a tick pass; the same-tick
figure is reported beside them.

### Judging rules

Both sides judge the same way:

- **A shot's limit** is that of the mode the game's record says it was fired in, else the tick before's ([17](#17-shots-on-a-weapon-switch-tick-were-lost-and-sniper-shots-were-judged-unscoped),
  [49](#49-the-limit-when-the-scope-changes-or-cant-be-read)).
- **AT LIMIT:** within 0.05 u/s of the limit either way ([32](#32-the-threshold-is-exactly-034-with-no-margin), [33](#33-full-speed-crouch-walking-reads-at-limit)).
- **The record's rules** (verdict, RECOVERING, punch) and bursts by recovery: the comparison has its own code of them
  ([39](#39-bursts-by-the-guns-recovery), [42](#42-shots-are-judged-by-the-games-record-and-a-bursts-first-shot-must-have-recovered)).
- **Unknown ground** (`on_ground` -1) must read "unknown" in the word, the line under it and the verdicts. Such shots
  are counted on their own line, outside the verdict checks and the first-shot count.
- **The reference's own limit:** max speeds from [`validation/weapon_speeds.json`](../validation/weapon_speeds.json),
  measured by [`tools/measure_weapon_speeds.py`](../tools/measure_weapon_speeds.py) (the most common speed per weapon,
  mode and scope), not the game's weapon data the HUD uses. Weapons with under 200 ticks at max go on an "unmeasured"
  line. The 0.34 is shared (measurement spec G2).
- **Eligible ticks:** not paused or fast-forwarding, the player alive 16 ticks, 32 ticks clear of a seek. Shot checks
  count shots with a gun out inside a stretch the log covers. The test bench turns `engine_no_focus_sleep` off and
  restores the account's value; runs before 3 Nov 2026, 21:00 logged about every other tick (CS2 slept while
  unfocused, ~35 fps), since then every tick has a row (135–170 fps).

### Alignment

- The demo tick runs a fixed lead ahead of the server tick (2 on these demos), found per log from ticks where the
  player moves.
- Rows are lined up by the tick they show (`keys_tick` less the log's usual lead), not their demo tick ([26](#26-the-comparison-lined-a-fast-playback-log-up-by-its-demo-tick)).
  The row's shots, burst and first-shot count go with it. The tally and round counter keep the demo's counter, with an
  offset of their own.
- Keys are compared at their own offset, so a shift between keys and speed shows once, as "key timing".
- Reference keys sit on the tick the server ran them (`server_tick_executed`), so speed rises a tick after a key press.

## Running it

Build the reference parser (`out/reference/reference.exe`) with the pinned Go:

```bash
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build.ps1 -Ci
```

```bash
powershell -NoProfile -File tools/validate.ps1 -Demo ../demos/match.dem -OutDir ../m4/match -Segments 7919:1,34098:4
```

- **`-Segments tick:player`:** seek to the demo tick, spectate the player, log for the set time. The player is the
  number `spec_player` takes: the controller entity index (the shot report's `slot`), past 10 on HLTV demos; names read
  as 0. A player dead at the seek isn't switched to, so seek to a round start (the reference's `freezetime` column).
  `spec_player` runs 16 ticks after the seek from an actions file beside a hard link of the demo in `-OutDir\demo`
  ([27](#27-spec_player-ran-before-the-seek-landed)).
- **Output** in `-OutDir`: logs, `report.txt` and `summary.json` (the tick on screen), `clock.txt` (the panel on the
  player's own tick, with `-HistoryFile` and `-GameArgs '+cl_demo_predict','2'`). Exit code 1 when either fails.
- **TrueView off (T3):** `-GameArgs '+cl_demo_predict','0'`. **Slow motion:** `-AfterSeek 'demo_timescale 0.1'`, or a
  sequence file (`<demo>.dem.json`).
- A seek into a pause or the freeze time after the last round gives "no data" ([6](#6-a-pause-or-freeze-time-gives-no-movement-to-line-up)).

## Corpus

[`validation/corpus.json`](../validation/corpus.json) lists the demos by SHA-256, with map, protocol and build. The
demos aren't in the repository. All run at 64 ticks.

| Category | Needed | Have |
| --- | --- | --- |
| Matchmaking | 4 | 5, Aug to Oct 2026: MM_1 Dust2, MM_2 Ancient, MM_3 to MM_5 Mirage |
| FACEIT | 3 | 5: faceit1 Nuke, faceit2 Inferno, faceit3 to faceit5 Cache |
| HLTV, last 60 days | 3 | 5, IEM Beijing 2026: NaVi vs Falcons (Ancient, Mirage), FURIA vs NaVi (Ancient, Nuke, Cache; two to overtime) |
| POV | Dropped | CS2 matches don't produce them |
| Before protocol 14089 | Dropped | G2 vs NaVi (2 demos) needs a CS2 build before 28 Jul 2025. The position fallback was tested by hiding the networked velocity (T2) |

- Offline checks over "17 demos" are these 15 plus the two G2 vs NaVi demos, which the parsers still read.
- A demo newer than the test copy doesn't play: FURIA vs NaVi (protocol 14195) needed CS2 1.41.9.5.
- Matchmaking demos encrypt some net messages (chat among them). The reference skips them; none feed the checks.

## Results

Test runs that aren't a finding's proof.

| Test | Date, build | Coverage | Result | Data |
| --- | --- | --- | --- | --- |
| Baseline, NaVi vs Falcons | 3 Nov, `server.dll` `0d83ee99…` | Ancient and Mirage, 100 s segments at round starts, 7 players | Speed ≥99.99% on 20,028–20,140 ticks a map (same tick ≥91.72%), threshold and weapon 100%, keys ≥99.96% | |
| Baseline, MM and FACEIT | 3 Nov | 10 demos × 4 segments, each on another player, 12,909–14,170 ticks a demo | Speed ≥99.95%, threshold ≥99.98%, weapon 100%, keys ≥99.97% | |
| Baseline, FURIA vs NaVi | 3 Nov, CS2 1.41.9.5 | 3 maps × 4 segments, overtime on Ancient and Nuke | Speed 100%, threshold ≥99.99%, weapon 100%, keys ≥99.95% | |
| Shots and ground | 3 Nov, CS2 1.41.9.5 | 1 segment per corpus demo | Shots found 274 of 274, real 275 of 275, verdict 258 of 258; ground 100% of 58,976 ticks; speed 99.98% of 59,516 | |
| Shot timing, panel text, glide (G3, G4, G10, G14) | 3 Nov | MM_1 player 7: 65487 at 1x, 67721 at 0.1x | Shot timing and timing text 15 of 15 bursts, exact tick; panel text 100% of 5,446 ticks; glide 100% of 9,978 frames | `m4/batch1/x1b`, `slowb` |
| T3, TrueView | 3 Nov | Ancient 56243, `cl_demo_predict` 0 and 2 | Every check passes; speed 100% of 3,073 and 2,912 ticks | |
| T5, keys after seeks | 3 Nov | 66 segments | Keys from the first tick after the seek on ≥99.9% of ticks | |
| T6, accuracy penalty | 3 Nov | 18,638 ticks with a gun | `m_fAccuracyPenalty` within 0.001 of the reference on 99%, median difference 0.0003 | |
| T8, capture | 3 Nov, OBS 33.0.0 | MM_1 from 65487, player 7, 1x, windowed 1280x720, Game Capture | Panel in all 20 capture screenshots and 4 output frames; 32 s of x264, 1,927 of 1,953 frames; OBS costs ~1 fps | `m4\obs` |
| Slow motion | 3 Nov | MM_1 at 0.1x and 0.01x, faceit2 at 0.1x: 1,608 ticks, 34 shots | Every check 100%, same tick too; no spikes | |
| Weapon limits | 3 Nov | 15 demos | Measured max speed equals the HUD's table on all 52 weapon, mode and scope combinations with enough running; crouch-walking exactly 0.34 of max (26), walking 0.52 (47) | `m4/weapon_speeds.txt`, `m4/g1` |
| Unknown ground, first shots, undrawn ticks (G5, G12, G13) | 4 Nov | MM_1 player 7 | Round 9: every check (tally 90 of 90, first shots 100% of 694 ticks). Ground forced unknown: UNKNOWN on all 3,592 ticks, all 93 shots unknown, none counted. 4x: filled keys 100% of 4,355 undrawn ticks | `m4/g12` |
| Unread ticks at 4x (G15) | 4 Nov | MM_1 player 7 | Shot verdict 80 of 80, tally verdict 349 of 349, tally speed 117 of 117; 151 tally shots unknown | `m4/g15` |
| Shot checks, 19 segments | 4 Nov, after [31](#31-a-shot-a-float-step-after-a-tick-went-on-the-tick-before) | MM, FACEIT, pro; pistol rounds, sprays, AWP, a bot; 1x and 4x; TrueView on | Every check passes on every segment: shots 1,209 of 1,209, verdicts 1,015 of 1,015, tally 5,597 of 5,601 | `m4/corpus-g22` to `corpus-g25` |
| G2 server: the game's own inaccuracy | 4 Nov | Local server, 16 bots, Dust II; free play, pistol rounds, speed sweeps; 2,736 shots | Proof of [32](#32-the-threshold-is-exactly-034-with-no-margin); records of [40](#40-every-demo-carries-the-games-own-record-of-each-shot) | `m4/g2` |
| G2 client: crouch-walking, scoped, in the air | 4 Nov | Same server, the test copy as a scripted client, 440 shots, every gun but the R8 and USP-S | Proof of [33](#33-full-speed-crouch-walking-reads-at-limit), [34](#34-standing-still-just-after-landing-isnt-accurate); scoped, the threshold is 0.34 of the scoped max; in the air never accurate | `m4/g2/client1` |

- **T8:** not covered: Window and Display Capture, fullscreen, other OBS versions. OBS 33 refuses NVENC on NVIDIA driver
  560.94. `startmovie` leaves the panel out ([7](#7-startmovie-wrote-frames-into-a-folder-the-launcher-deletes)).
- **Weapon limits:** not measured (too little running): MP5-SD, Negev, Sawed-Off, Nova, SG 553, scoped SCAR-20, R8;
  none: AUG, G3SG1, M249, UMP-45, PP-Bizon, CZ75. Those are checked against weapon data only. The Zeus runs at 230 u/s
  against a table speed of 1.0; the HUD shows no limit for it.
- **Unread ticks:** a verdict only when the readings around the tick prove it (G15); simulated on MM_1's 2,756 shots,
  never wrong.
- **19 segments:** the 4 tally misses are shots on the update their shooter died in.
- **G2:** the test copy as a dedicated server ([`run_server.ps1`](../tools/g2/run_server.ps1)), a stand-in `server.dll`
  unhiding `weapon_accuracy_logging` ([`shim`](../tools/g2/shim/g2shim.cpp)), the demo's state at each shot
  ([`match`](../tools/g2/match/main.go)) joined by shot time ([`analyze.py`](../tools/g2/analyze.py)), speed sweeps by
  `sv_maxspeed` ([`sweep.ps1`](../tools/g2/sweep.ps1)). Strafing and turning inaccuracy are off by default.

## Findings

| No. | Finding | State | Code |
| --- | --- | --- | --- |
| [1](#1-keys-ran-4-ticks-ahead-of-the-speed) | Keys ran ahead of the speed | Fixed | `hud_keys.cpp` |
| [2](#2-keys-stayed-unknown-for-minutes-after-some-seeks) | Keys unknown after some seeks | Fixed | |
| [3](#3-the-demo-tick-runs-2-ticks-ahead-of-the-server-tick) | Demo tick 2 ahead of the server tick | Fact | |
| [4](#4-trueview-re-simulates-only-the-spectated-player) | TrueView re-simulates only the spectated player | Fact | |
| [5](#5-spec_player-takes-a-number-not-a-name) | `spec_player` takes a number | Fact | |
| [6](#6-a-pause-or-freeze-time-gives-no-movement-to-line-up) | Pauses and freeze time give no data | Fact | |
| [7](#7-startmovie-wrote-frames-into-a-folder-the-launcher-deletes) | `startmovie` frames in a deleted folder | Fixed | launcher |
| [8](#8-on-two-faceit-demos-the-panel-showed-the-next-weapon-for-a-frame) | Next weapon for a frame on FACEIT demos | Fixed | `hud_state.cpp` |
| [9](#9-no-corpus-demo-tests-t10) | No corpus demo tests T10 | Fact | |
| [10](#10-crouch-walking-read-as-moving) | Crouch-walking read as moving | Superseded by 32, 33 | `hud_weapon.h` |
| [11](#11-the-reference-parser-sometimes-reads-two-ticks-in-one-frame) | Reference reads two ticks in one frame | Fact | |
| [12](#12-a-bigger-panel-frame-crashed-the-game) | Bigger panel frame crashed the game | Fixed | `hud_panel.cpp` |
| [13](#13-the-shot-rows-timing-was-a-tick-off-on-every-burst) | Shot timing a tick off | Fixed | `hud_state.cpp` |
| [14](#14-the-line-under-the-word-didnt-add-up-with-the-numbers-shown) | Line under the word didn't add up | Fixed | |
| [15](#15-the-reference-counted-empty-magazine-clicks-as-shots) | Reference counted empty-magazine clicks | Fixed | `tools/reference` |
| [16](#16-other-players-shots-were-a-tick-early) | Other players' shots a tick early | Fixed | |
| [17](#17-shots-on-a-weapon-switch-tick-were-lost-and-sniper-shots-were-judged-unscoped) | Switch-tick shots lost, snipers judged unscoped | Fixed | |
| [18](#18-shots-on-a-frame-repeating-its-tick-a-second-time-were-lost) | Shots lost on a twice-repeated tick | Fixed | |
| [19](#19-a-runs-fps_max-40-capped-the-main-install) | `+fps_max 40` capped the main install | Fixed | `testbench.ps1` |
| [20](#20-with-trueview-the-spectated-players-shots-counted-up-to-3-times) | TrueView counted shots up to 3 times | Fixed | |
| [21](#21-with-trueview-jumps-and-landings-showed-2-ticks-early) | TrueView: jumps and landings 2 ticks early | Fixed | |
| [22](#22-a-shot-fired-within-a-tick-got-the-tick-before) | Shots within a tick got the tick before | Fixed | |
| [23](#23-after-a-seek-at-fast-playback-the-round-read-partial-to-its-end) | Round "partial" after a seek at 4x | Fixed | |
| [24](#24-a-shot-on-the-update-where-the-camera-switched-to-the-shooter-was-lost) | Shot lost as the camera switched to the shooter | Fixed | |
| [25](#25-at-4x-an-update-spanning-more-than-8-ticks-lost-its-shots) | Updates over 8 ticks lost shots at 4x | Fixed | |
| [26](#26-the-comparison-lined-a-fast-playback-log-up-by-its-demo-tick) | Comparison aligned 4x logs by demo tick | Fixed | `compare_reference.py` |
| [27](#27-spec_player-ran-before-the-seek-landed) | `spec_player` before the seek landed | Fixed | `validate.ps1` |
| [28](#28-other-players-shots-could-be-filed-a-tick-late) | Other players' shots a tick late | Superseded by 30 | |
| [29](#29-several-shots-in-one-network-update-went-on-the-newest-ones-tick) | Several shots in one update | Fixed | |
| [30](#30-the-tally-filed-shots-by-each-frames-own-lead) | Tally filed shots by each frame's lead | Fixed | |
| [31](#31-a-shot-a-float-step-after-a-tick-went-on-the-tick-before) | A float step after a tick read as the tick before | Fixed | |
| [32](#32-the-threshold-is-exactly-034-with-no-margin) | Threshold exactly 0.34, slack too wide | Fixed | `hud_weapon.h` |
| [33](#33-full-speed-crouch-walking-reads-at-limit) | Full-speed crouch-walking: AT LIMIT | Fixed | `hud_weapon.h` |
| [34](#34-standing-still-just-after-landing-isnt-accurate) | Standing still after landing isn't accurate | Fixed by 42 | |
| [35](#35-the-graphs-key-lanes-ran-a-tick-early-on-7-of-ticks) | Graph key lanes a tick early | Fixed | |
| [36](#36-the-graph-after-a-seek-is-rebuilt) | Graph rebuilt after a seek | Added | [history.md](history.md) |
| [37](#37-hit-marks-and-tagged) | Hit marks and "tagged" | Added | `hud_hits.h` |
| [38](#38-in-slow-motion-the-word-reads-in-air-a-fraction-of-a-tick-early) | IN AIR a frame early in slow motion | Open | |
| [39](#39-bursts-by-the-guns-recovery) | Bursts by the gun's recovery | Added | `hud_recovery.h` |
| [40](#40-every-demo-carries-the-games-own-record-of-each-shot) | The game's own record of each shot | Fact | |
| [41](#41-aim-punch-from-the-games-own-value-at-each-shot) | Aim punch model | Fact | |
| [42](#42-shots-are-judged-by-the-games-record-and-a-bursts-first-shot-must-have-recovered) | Shots judged by the game's record | Added | `hud_game_shot.h`, `hud_fire_bullets.h` |
| [43](#43-at-4x-a-hit-mark-can-show-without-a-hit) | Hit mark without a hit at 4x | Accepted (G15) | |
| [44](#44-how-long-a-punch-costs-the-shot) | How long a punch costs the shot | Added | |
| [45](#45-same-life-means-one-thing-in-the-hud-the-report-and-the-comparison) | One meaning of "same life" | Fixed | |
| [46](#46-an-air-shots-penalty-is-the-records) | An air shot's penalty | Fixed | |
| [47](#47-the-csv-log-has-the-shots-the-panel-took) | CSV log has the panel's shots | Fixed | |
| [48](#48-the-weapon-held-and-the-life-for-rule-fs-events) | Weapon held and life for Rule F | Fixed | |
| [49](#49-the-limit-when-the-scope-changes-or-cant-be-read) | Limit on a scope change or unreadable scope | Fixed | |
| [50](#50-the-tick-on-screen-one-rule-for-the-frame-and-the-network-update) | One rule for the tick on screen | Fixed | |
| [51](#51-rule-f-with-the-guns-mode-unreadable) | Rule F with the mode unreadable | Fixed | |
| [52](#52-on-cs2-14196-the-hud-misread-the-aim-punch-of-live-judged-shots) | Punch base ticks in ticks on CS2 1.41.9.6 | Fixed | `hud_game_shot.cpp` |
| [53](#53-tagged-and-hit-lines-on-the-panel) | TAGGED and hit lines on the panel | Added | `hud_hits.h` |
| [54](#54-graph-zoom-and-a-mark-at-a-shot-that-did-damage) | Graph zoom and a mark at damage | Added | `tools/history` |
| [55](#55-the-panel-on-the-players-own-clock) | The panel on the player's own clock | Added | `hud_player_clock.h`, `hud_history_store.h` |
| [56](#56-a-hits-aim-punch-time-over-each-hit) | Hit punch time "+N ms" | Added | |
| [57](#57-cs2-crashes-after-loading-some-demos-faceits-among-them) | CS2 crash on some demos | Worked around | `tools/history/repair.go` |
| [58](#58-cs2-14197-crashed-with-the-plugin) | CS2 1.41.9.7 crashed with the plugin | Fixed | CSDM `63257efa` |
| [59](#59-a-hit-punches-from-the-tick-after-the-damage-and-slows-from-the-one-after-that) | A hit punches a tick after the damage, slows two after | Fixed | `hud_game_shot.h` |
| [60](#60-the-players-latency-from-their-own-commands) | The player's latency | Added | `hud_keys.h` |
| [61](#61-cs2-pauses-between-two-ticks-the-tick-steps-stop-on-one) | Tick steps stop on a tick | Added | `hud_playback.h` |
| [62](#62-demos-from-cs2-14197-had-no-history-file) | Demos from CS2 1.41.9.7 had no history file | Fixed | demoinfocs `3818448a5324` |
| [63](#63-the-csgo-panel-against-the-demo) | The CS:GO panel against the demo | Fixed | `csgo-plugin/hud_csgo.cpp` |
| [64](#64-csgo-demos-with-a-snapshot-every-other-tick) | CS:GO demos with a snapshot every other tick | Fixed | `hud_csgo.cpp`, `hud_recovery.cpp`, `hud_shots.cpp` |
| [65](#65-csgos-limit-is-034-of-max-speed-measured) | CS:GO's limit is 0.34 of max speed, measured | Checked | |
| [66](#66---visits-only-the-bad-shots-in-duels) | ◁ ▷ visits only the bad shots in duels | Checked | `hud_kills.h` |
| [67](#67-a-shot-whose-tick-wasnt-read-is-not-a-death-tick-shot) | A shot on a skipped tick is not a death-tick shot | Fixed | `hud_fire_bullets.h` |
| [68](#68-cs2-14201-needs-no-change) | CS2 1.42.0.1 needs no change | Checked | |
| [69](#69-what-the-victims-screen-showed-of-the-killer) | What the victim's screen showed of the killer | Added | `hud_kills.h` |
| [70](#70-on-cs2-14197-the-check-not-the-panel-fell-a-tick-behind) | The check, not the panel, a tick behind on 1.41.9.7 | Fixed | `tools/check_player_clock.py` |
| [71](#71-the-report-page-reads-a-demo-in-the-browser) | The report page reads a demo in the browser and shows what the native tools do | Added | `tools/webreport` |
| [72](#72-demo-report-scores-missing-speeds-and-the-duel-gun) | Demo report: scores, missing speeds and the duel gun | Fixed | `hud_shot_index.cpp`, `summary.cpp` |
| [73](#73-after-a-switch-the-stop-is-timed-by-the-gun) | After a switch, the stop is timed by the gun | Fixed | `hud_shots.cpp` |
| [74](#74-after-a-death-the-graph-lost-its-limit-line-and-a-step-back-lost-the-graph) | After a death the graph lost its limit line, and a step back lost the graph | Fixed | `hud_panel_model.cpp`, `hud_history_store.cpp` |
| [75](#75-fullscreen-windowed-below-the-monitors-resolution-hid-the-panel) | Fullscreen Windowed below the monitor's resolution hid the panel | Fixed | `overlay_windows.cpp` |
| [76](#76-cs2-14202-needs-no-change) | CS2 1.42.0.2 needs no change | Checked | |
| [77](#77-with-a-knife-or-grenade-out-the-graph-lost-its-limit-line) | With a knife or grenade out the graph lost its limit line | Fixed | `hud_panel_model.cpp`, launcher `main.cpp` |
| [78](#78-a-state-read-ahead-gave-the-detector-false-hits) | A state read ahead gave the detector false hits | Fixed | `hud_hits.cpp` |
| [79](#79-steams-activeuser-reads-0-while-signed-in) | Steam's ActiveUser reads 0 while signed in | Fixed | launcher `core/player.cpp` |
| [80](#80-a-step-played-on-after-30-s-or-went-to-the-wrong-player) | A step played on after 30 s, or went to the wrong player | Fixed | `hud_shot_index.cpp`, `hud_review.cpp` |
| [81](#81-a-kills-limit-came-from-the-state-after-the-shot) | A kill's limit came from the state after the shot | Fixed | `hud_kills.cpp` |
| [82](#82-a-second-demo-got-the-first-demos-graph) | A second demo got the first demo's graph | Fixed | `hud_state.cpp` |
| [83](#83-quit-saved-the-huds-camera-setting) | `quit` saved the HUD's camera setting | Fixed | `hud_convars.cpp` |
| [84](#84-the-checks-passed-with-values-missing) | The checks passed with values missing | Fixed | `tools/compare_reference.py`, `tools/check_player_clock.py` |
| [85](#85-the-csgo-panel-kept-a-player-it-no-longer-showed) | The CS:GO panel kept a player it no longer showed | Fixed | `csgo-plugin/hud_csgo.cpp` |

### 1. Keys ran 4 ticks ahead of the speed

Fixed.

- **Cause:** the game decodes user commands a few ticks before it shows the snapshot they produced, and the HUD showed
  the newest: ~60 ms early on a counter-strafe.
- **Fix:** keys by the command's `server_tick_executed`, for the tick on screen
  ([`hud_keys.cpp`](../plugin/cs2-server-plugin/hud_keys.cpp)).

### 2. Keys stayed unknown for minutes after some seeks

Fixed.

- **Cause:** the decoder was cleared on every demo tick jump, dropping the full commands a seek's last jump had
  decoded; only deltas followed (2 of 11 segments).
- **Fix:** no clear. A delta that doesn't follow its predecessor (command numbers step by 1 on 99.999%) marks keys
  unknown until a full command arrives.

### 3. The demo tick runs 2 ticks ahead of the server tick

Fact, on these demos.

- On 5–8% of frames the values belong to the tick before or after, and match that tick: only the label is off.

### 4. TrueView re-simulates only the spectated player

Fact.

- Ahead of the snapshot by up to 3 ticks on HLTV demos and LAN, 3 to 7 on FACEIT, 5 to 7 on matchmaking ([55](#55-the-panel-on-the-players-own-clock)),
  so the HUD takes the tick shown from the other players. The networked speed is unaffected; the weapon isn't
  ([8](#8-on-two-faceit-demos-the-panel-showed-the-next-weapon-for-a-frame)).

### 5. `spec_player` takes a number, not a name

Fact.

- The controller entity index. A player dead at the seek isn't switched to ([27](#27-spec_player-ran-before-the-seek-landed)).

### 6. A pause or freeze time gives no movement to line up

Fact.

- Such a log is "no data": a pause, a timeout, or the freeze time after the last round (over 12,000 ticks on Nuke).

### 7. `startmovie` wrote frames into a folder the launcher deletes

Fixed.

- **Cause:** under the launcher CS2 writes them to `game/csgo/cs_demo_ui/movie/`, which goes when CS2 closes.
- **Fix:** the launcher moves recordings to `Videos\cs-demo-ui` first ([launcher/README.md](../launcher/README.md)).

### 8. On two FACEIT demos the panel showed the next weapon for a frame

Fixed.

- **Cause:** TrueView re-simulates the spectated player at frame start, where a switch can show 5–8 ticks before the
  demo has it, and the HUD read the weapon before the network update restored it: 0.1–0.3% of ticks failed the weapon
  check on faceit2 and faceit5.
- **Fix:** the weapon is read after the network update (`FRAME_NET_UPDATE_POSTDATAUPDATE_END`,
  [`hud_state.cpp`](../plugin/cs2-server-plugin/hud_state.cpp)).
- **Proof:** read there, it matched the reference on every tick of a faceit2 segment with TrueView on.

### 9. No corpus demo tests T10

Fact.

- Every corpus demo has an entity update on every tick. T10 needs a 128-tick demo or a lower `tv_snapshotrate`.

### 10. Crouch-walking read as moving

Superseded by [32](#32-the-threshold-is-exactly-034-with-no-margin) and [33](#33-full-speed-crouch-walking-reads-at-limit).

- Crouch-walking runs at the threshold, 0.34 of max, and the networked speed rounds to either side of it each tick. A
  slack of 0.2% of max ended the flicker; it is now 0.05 u/s ([32](#32-the-threshold-is-exactly-034-with-no-margin)), and within it is AT LIMIT ([33](#33-full-speed-crouch-walking-reads-at-limit)).

### 11. The reference parser sometimes reads two ticks in one frame

Fact.

- It has no row for the first, so shot checks don't need a reference row on the HUD's tick.

### 12. A bigger panel frame crashed the game

Fixed.

- **Cause:** at 4.9 KB, MSVC 14.51's LTCG put the static `publishedFrame` in read-only `.rdata`, and the game thread's
  first `memcpy` into it faulted.
- **Fix:** the frames handed between threads are on the heap
  ([`hud_panel.cpp`](../plugin/cs2-server-plugin/hud_panel.cpp)). A scan of the DLL finds no other copy into a
  read-only section.

### 13. The shot row's timing was a tick off on every burst

Fixed.

- **Cause:** above 64 fps a shot showing on a tick's second frame belongs to the next tick, but the tracker took the
  tick on screen (18 of 18 bursts off).
- **Fix:** such shots are held until the tick moves on ([`hud_state.cpp`](../plugin/cs2-server-plugin/hud_state.cpp),
  [18](#18-shots-on-a-frame-repeating-its-tick-a-second-time-were-lost)).
- **Proof:** 15 of 15 bursts on the exact tick (Results, shot timing).

### 14. The line under the word didn't add up with the numbers shown

Fixed.

- It subtracted exact speeds: 156.1 against 73.1 read "82 over limit" beside 156 and "limit 73". It now subtracts the
  numbers shown.

### 15. The reference counted empty-magazine clicks as shots

Fixed in the reference.

- **Cause:** a dry click sends `weapon_fire` and moves `m_fLastShotTime`; the magazine doesn't move. MM_1 has 22.
- **Fix:** the reference marks them `dry`; the comparison leaves them out.

### 16. Other players' shots were a tick early

Fixed; refined by [30](#30-the-tally-filed-shots-by-each-frames-own-lead).

- **Cause:** read at the network update, they took its demo tick, one before the tick it brings (96 of 96).
- **Fix:** they take the next frame's tick, like the shot row's ([13](#13-the-shot-rows-timing-was-a-tick-off-on-every-burst)). 90 of 90 exact.

### 17. Shots on a weapon-switch tick were lost, and sniper shots were judged unscoped

Fixed; the limit rule refined by [49](#49-the-limit-when-the-scope-changes-or-cant-be-read).

- **Cause:** the HUD read only the active weapon's magazine and judged by the shot tick's limit. Snipers unscope on the
  tick they fire, so a scoped AWP shot at 50 u/s read accurate.
- **Fix:** the put-away weapon is read once more on a switch, and a shot is judged by the limit it was fired with.

### 18. Shots on a frame repeating its tick a second time were lost

Fixed.

- [13](#13-the-shot-rows-timing-was-a-tick-off-on-every-burst)'s hold dropped them on a tick's third frame: 11 of 55 shots at 165 fps. Now held until the tick moves on.

### 19. A run's `+fps_max 40` capped the main install

Fixed in the test bench.

- CS2 saves `fps_max` in the account's `cs2_machine_convars.vcfg`, which both installs share. The test bench saves and
  restores it with `engine_no_focus_sleep`.

### 20. With TrueView, the spectated player's shots counted up to 3 times

Fixed, 4 Nov 2026.

- **Problem:** FURIA vs NaVi Cache: 36 shot-row shots for 12 fired.
- **Cause:** with TrueView the state of the spectated and dead players, weapon included, goes back and forth by up to 3
  ticks, so the magazine read down, up, down. With `cl_demo_predict 0` every check passed.
- **Fix:** a drop counts only with a newer last shot time than the weapon's newest counted; the state history skips
  stale readings instead of restarting.
- **Proof:** Cache 55322 player 4, 1x: every check passes, shots 12 of 12, all exact tick (`m4/corpus-g15`).

### 21. With TrueView, jumps and landings showed 2 ticks early

Fixed, 4 Nov 2026.

- **Cause:** as [20](#20-with-trueview-the-spectated-players-shots-counted-up-to-3-times): the panel took the newest update's ground state, up to 3 ticks ahead (50 ticks wrong in
  100 s on Cache). The ground check skipped 2 ticks either side of a jump and missed it; it now allows one.
- **Fix:** while the state goes back and forth, the networked vertical velocity decides, which doesn't run ahead and is
  never vertical on the ground (2.2 million ticks).
- **Proof:** ground 99.98% on the exact tick on Cache (`m4/corpus-g15`).

### 22. A shot fired within a tick got the tick before

Fixed, 4 Nov 2026; the rule as corrected by [31](#31-a-shot-a-float-step-after-a-tick-went-on-the-tick-before).

- **Cause:** the tick was the whole part of `m_fLastShotTime`, but a shot partway through a tick shows from that tick
  on: 60 of 99 MM_1 shots at 4x on the tick before.
- **Fix:** the last shot time rounded up ([31](#31-a-shot-a-float-step-after-a-tick-went-on-the-tick-before)).
- **Proof:** MM_1 at 4x, shots on the exact tick 104 of 104 (was 39%), build `07f3e57e…` (`m4/corpus-g16` to
  `corpus-g21`).

### 23. After a seek at fast playback, the round read "partial" to its end

Fixed, 4 Nov 2026.

- **Cause:** the game stepped back to a freeze tick the watching never reached again, and the tally took it for the
  round start.
- **Fix:** any freeze tick the watching since reaches is the start.
- **Proof:** MM_1 at 4x: first shots 39% → 100% of 8,021 ticks.

### 24. A shot on the update where the camera switched to the shooter was lost

Fixed, 4 Nov 2026.

- **Cause:** the new pawn's first reading was the detector's baseline, and the background reader had just dropped that
  player. MM_1 at 4x: the first-shot count a burst short for the rest of the round (99.09%).
- **Fix:** every pawn, the spectated one too, is followed in the background.

### 25. At 4x, an update spanning more than 8 ticks lost its shots

Fixed, 4 Nov 2026.

- **Cause:** the magazine reader took a forward step over 8 ticks for a seek; at 4x the tick on screen steps up to 26.
- **Fix:** it follows up to 32 ticks, the HUD's seek rule (`kHudMaxTickJump`).

### 26. The comparison lined a fast-playback log up by its demo tick

Fixed in the comparison, 4 Nov 2026.

- **Cause:** at 4x the state shown drifts 1–3 ticks from the demo's counter, so "same tick" figures measured the drift
  and hid [22](#22-a-shot-fired-within-a-tick-got-the-tick-before).
- **Fix:** rows are lined up by the tick they show (Alignment); the spike check ignores speeds the reference has within
  a tick.
- **Proof:** an old 4x log, same tick: speed 93.3% → 100%, tally 14% → 84%.

### 27. `spec_player` ran before the seek landed

Fixed in the test tooling, 4 Nov 2026.

- **Cause:** test commands are queued together at the demo's start, so the camera stayed on the default player.
  Results held for whoever was watched.
- **Fix:** `validate.ps1` runs `spec_player` 16 ticks after the seek from an actions file (`sequences.cpp`) beside a
  hard link of the demo.
- **Proof:** the camera then followed the requested player on 6,238 of 6,250 rows.

### 28. Other players' shots could be filed a tick late

Superseded by [30](#30-the-tally-filed-shots-by-each-frames-own-lead).

- A player's state can be a tick behind the others' at the update (1 shot in 134 on Cache at 1x). The fix still moved
  with the frame's lead at 4x.

### 29. Several shots in one network update went on the newest one's tick

Fixed, 4 Nov 2026.

- **Cause:** at fast playback an update can bring several shots, and the weapon keeps only the newest
  `m_fLastShotTime`: 2 shots in ~1,100 at 4x, 4–6 ticks late.
- **Fix:** earlier shots are placed by the gun's fire interval (the next attack time, `m_nNextPrimaryAttackTick`,
  minus the last shot time) and the fire key; a shot that can't be placed keeps its possible ticks and the verdict they
  share, else unknown. Not for burst fire or the R8.
- **Proof:** the interval read so is each gun's exactly on 2,885 MM_1 shots. In game every split shot of the 19-segment
  run landed on the reference's tick.

### 30. The tally filed shots by each frame's own lead

Fixed, 4 Nov 2026.

- **Cause:** at 4x a frame's lag behind the tick shown varies by 1–3 ticks, so 4–7% of tally shots were a tick or more
  off.
- **Fix:** one steady lead: the most common, one sample per demo tick, since the last seek or speed change.
- **Proof:** tally on the exact tick 100% at 1x (Cache 134 of 134, MM_3 156 of 156), 99.8% at 4x.

### 31. A shot a float step after a tick went on the tick before

Fixed, 4 Nov 2026.

- **Cause:** [22](#22-a-shot-fired-within-a-tick-got-the-tick-before)'s margin treated a time within a float step of a tick as on it. Late in a match a step is 1/32
  of a tick: on Nuke into overtime 6 of 66 shots went a tick early.
- **Fix:** the time rounded up, exact since the tick interval is a power of two. Only a time exactly on a tick is
  settled by a reading of that tick.
- **Proof:** 28,784 gun shots in 9 demos against the tick each first shows on: within a tick the time rounded up on
  22,027 of 22,032 (the other 5 reached the demo late), a step above a tick the next tick on 110 of 110. In game Nuke
  66 of 66.

### 32. The threshold is exactly 0.34, with no margin

Fixed, 4 Nov 2026.

- **Fact** (G2 server, 2,736 shots): moving costs accuracy above exactly 0.34 of the weapon's max for its mode, by the
  shot tick's horizontal speed, and at once: 0.0022 u/s over cost an M4A4 over twice its standing inaccuracy. All 147
  ground shots more than 0.001 u/s over had a movement term, none of the 283 under.
- **Problem:** the slack of 0.002 of max ([10](#10-crouch-walking-read-as-moving)) called 23 sweep shots accurate that the game made 2–6 times less
  accurate.
- **Fix:** 0.05 u/s (`kHudThresholdSlack`, [`hud_weapon.h`](../plugin/cs2-server-plugin/hud_weapon.h)): the demo's
  speed is within 0.0205 u/s of the game's, the HUD's within 0.03 u/s of the demo's.
- **Proof:** against the game's log 18 shots still read accurate, each ≤0.011 u/s over. In game MM_5's pistol round
  passes every check (`m4/slack`).

### 33. Full-speed crouch-walking reads AT LIMIT

Fixed, 4 Nov 2026.

- **Fact** (G2 client): full crouch speed is the threshold give or take float rounding, and one float step over is
  penalised in full: on 278 such shots a movement term exactly when the speed was above `0.34f × max` (208 of 208
  above, 0 of 70 at).
- **Problem:** the demo's speed is up to 0.018 u/s off the game's, so it can't show the step; the slack called all 278
  accurate.
- **Fix:** within the slack either way reads AT LIMIT ("may be inaccurate", no timing, out of the first-shot count;
  `HudSpeedAccuracyFor` in [`hud_weapon.h`](../plugin/cs2-server-plugin/hud_weapon.h)).
- **Proof:** against every G2 log (3,176 shots) no shot the game penalised reads accurate (226 before). In game
  (`m4/borderline`) the three saved segments with the most ticks in the band pass every check, shot verdicts 141 of
  141.

### 34. Standing still just after landing isn't accurate

Fixed by [42](#42-shots-are-judged-by-the-games-record-and-a-bursts-first-shot-must-have-recovered) (RECOVERING).

- **Fact:** the jump's inaccuracy stays in `m_fAccuracyPenalty` for about a second after landing: two standing AK-47
  shots had 23 and 13 times the standing inaccuracy. The demo has the penalty.

### 35. The graph's key lanes ran a tick early on 7% of ticks

Fixed.

- **Cause:** the graph kept each tick's last frame, and above 135 fps a later frame can hold the next tick's keys.
- **Fix:** the graph keeps each tick's first frame, as the per-tick log does (1,821 of 1,821 ticks right on FURIA vs
  NaVi Ancient, where the graph had 1,638 of 1,760).

### 36. The graph after a seek is rebuilt

Added, 5 Nov 2026.

- **Fix:** from what was watched in the last 32 s and the history file ([history.md](history.md)).
- **Proof:** from what was watched, the screen bit for bit on 2,422 of 2,422 ticks. From the file, a straight-through
  run on 4,433 of 4,480 ticks, the rest weapon switches ([8](#8-on-two-faceit-demos-the-panel-showed-the-next-weapon-for-a-frame)) or dropped frames.

### 37. Hit marks and "tagged"

Added, 5 Nov 2026.

- **Problem:** a shot right after an enemy hit cut the player's speed read "stopped 219 ms before".
- **Fact:** a hit sets `m_flVelocityModifier` to 0.2–0.9, capping speed at that fraction of max, and it recovers
  0.00625 a tick. Over 17 demos ([`tools/measure_hits.py`](../tools/measure_hits.py), `validation/hits.json`) all
  6,441 drops came 0 to 2 ticks after a `player_hurt` for that player, none without one, and on the ground speed stayed
  ≤ modifier × max on 232,730 of 232,732 slowed ticks. Fire, falls and the bomb never drop it.
- **Fix:** the HUD marks the modifier's drop on the graph, and an accurate shot whose stretch began on a hit says
  "tagged N ms before" ([`hud_hits.h`](../plugin/cs2-server-plugin/hud_hits.h)). A hit is a reading below the
  recovery line of the state it came from, as TrueView hands over states ahead and back.
- **Proof** (`m4/hits`, 5 segments, DLL `DFD30D89`): hits real, found and cause 22 of 22, hit stop 10 of 10. Before
  the recovery-line rule, "hits real" was 13 of 93 on FURIA vs NaVi.

### 38. In slow motion the word reads IN AIR a fraction of a tick early

Open.

- At 0.25x a tick's later frames can hold the next tick's ground state: 59 of 10,812 frames fail the glide check, each
  at a jump, landing or death (MM_2). The per-tick log is right.

### 39. Bursts by the gun's recovery

Added, 5 Nov 2026 (G6).

- **Problem:** a burst started after 250 ms without a shot, but an AK-47 recovers in 0.37 s: 1,187 of the 5,564
  bursts the 250 ms rule started after a shot of the same gun came before it had (21%).
- **Fact:** the penalty falls towards the stance's floor by a factor of 10 every recovery time in the weapon data
  (median of 631,728 decaying ticks exactly 1.0000), by the tick's stance and, late in a spray, the final time by the
  recoil index.
- **Fix:** a burst starts once the shot before's penalty is down to a tenth
  ([`hud_recovery.h`](../plugin/cs2-server-plugin/hud_recovery.h)).
- **Proof:** with the demo's own recoil index, the same call on 99.94% of 38,197 shots (250 ms: 96.53%). In game
  (`m4/recovery`, DLL `6B571ACC`) rounds of Dual Berettas, an AK-47 spray and a Glock pass every check. With the stance
  unreadable every tick counts as standing: 99.7% of the corpus's burst calls stay the same.

### 40. Every demo carries the game's own record of each shot

Fact, 5 Nov 2026.

- `CMsgTEFireBullets`, one per trigger pull: inaccuracy, spread, recoil index, seed, angles. Matchmaking demos add
  `Extra`: the aim punch, the sub-tick attack time, the movement and air terms. `player_inair` and `player_scoped` are
  always 0.
- **The game's values:** 3,512 of 3,512 records equal the G2 server's console log.
- **Inaccuracy = the tick before's `m_fAccuracyPenalty` + movement + air:** exact on 14,559 of 14,945 matchmaking
  records, 369 more after the shot tick's own recovery. So without `Extra`, inaccuracy less that penalty shows the
  movement term exactly: 14,726 of 14,726 ground shots.
- **The existing rules hold** (17 demos): the shot tick's speed (14,365 of 14,365), the shot tick (47,211 of 47,220
  inside a tick), bursts (40,936 of 40,949 shot pairs), max speed by mode (14,920 of 14,922). Of the AT LIMIT shots the
  game resolves, it penalised 86%.
- **Shots missed by events:** 105 fired on the tick the shooter died, 14 Glock burst bullets; 34 clicks counted.
- **What speed can't see:** of 6,849 first shots called accurate, 3,220 (47.0%) were at the gun's best accuracy.

### 41. Aim punch, from the game's own value at each shot

Fact, 5 Nov 2026.

- **Decay:** every half tick the punch shrinks by exp(−8/128), then by 18/128° of its length; the own-recoil part also
  has a velocity decaying by exp(−4.5/128); under 1/32° it reads 0. Reproduced on 14,925 of 14,945 matchmaking shots;
  0.01 off any constant makes the error 200 to 1,400 times larger. A shot writes its own-recoil base half a tick after
  its attack time (14,945 of 14,945), which gives the attack time without `Extra`.
- **The bullet** goes to the eye angles plus twice the networked punch: all 2,514 hits lie within atan(inaccuracy +
  spread) of the record's angles.
- **Hit kick:** unarmored body 0.099° per damage point, armored 0.015° per damage before armor, unhelmeted head
  min(36°, 0.6° per damage) plus ±27° roll; helmeted head, arms and legs none. Gone after 20–37 ms armored, 101–147 ms
  unarmored, 376 ms for a bare head.

### 42. Shots are judged by the game's record, and a burst's first shot must have recovered

Added, 5 Nov 2026.

- **Fix:** Rule V (the verdict from the record's movement term), Rule F (RECOVERING) and Rule P (the punch mark) in the
  HUD ([`hud_game_shot.h`](../plugin/cs2-server-plugin/hud_game_shot.h),
  [`hud_fire_bullets.h`](../plugin/cs2-server-plugin/hud_fire_bullets.h)), the history file (version 5), the shot
  report ([`firebullets.go`](../tools/shotreport/firebullets.go)) and the comparison, their constants checked equal by
  `test_rules_in_sync.py`.
- **Proof:** Rule V gives `Extra`'s answer on 14,945 of 14,945 matchmaking shots. The HUD's index from the 15 demos'
  files has the report's 9,630 burst first shots with the same verdict, cause and punch mark; the comparison gives the
  report's verdict on 48,743 of 48,756 shots (the other 13 landing ticks without `Extra`). In game
  (`m4/game-accuracy`, DLL `8EDD5218`) MM_2, FURIA vs NaVi Cache with TrueView and MM_1 at 4x pass every check but
  [43](#43-at-4x-a-hit-mark-can-show-without-a-hit)'s.
- **Effect:** first-shot accuracy over the 15 demos 60.9% (5,863 of 9,629), was 64.5%.
- **Limits:** a hit inside the shot's own tick is missed, as the mark takes the smaller punch (6 of 31 matchmaking
  accurate first shots over the cone). A crouched shot after a landing, under the line above the standing floor,
  counts as accurate (4 of the 15 demos' first shots).

### 43. At 4x a hit mark can show without a hit

Accepted with fast playback (G15), 5 Nov 2026.

- MM_1 round 16 at 4x: 1 of 5 hit marks had no drop of the reference's modifier (tick 100946), on the build before too
  (`6B571ACC`). Readings 2 to 8 ticks apart can make another state tick's reading look like a cut.

### 44. How long a punch costs the shot

Added, 6 Nov 2026.

- **Fix:** a punched shot's details add "clean in N ms", when the punch would have been within the cone, and a strip to
  when it reads 0. The report adds `punch_shot_ms`, `punch_too_early_ms`, `punch_gone_ms`.
- **Proof:** the report's times equal the comparison's own model on all 325 punched shots of the 17 demos, and the
  HUD's index on all 98 punched burst first shots (within 0.02 ms). In game (`m4/punch-ms`) 3 of 3 punched first shots
  pass "punch time".
- **Open:** MM_1 round 13 fails "first shots" from tick 82875 (8 for 7, after the camera left a dead player); v1.5.0
  (`8705B1C0`) fails the same way.

### 45. "Same life" means one thing in the HUD, the report and the comparison

Fixed, 6 Nov 2026.

- **Cause:** Rule F pairs shots in one life only. The report missed a respawn on the same pawn within 32 ticks; the
  comparison missed gaps and trusted a scoreboard death count that can reset early (faceit3).
- **Fix:** both follow the HUD: a life ends at a death, a new pawn or more than 32 ticks unseen. A punch past the
  model's end (3,000 half ticks) or not a number reads 0 in all three.
- **Proof:** over 48,680 pairs of consecutive records the report and the comparison agree on all. The report's tables
  are unchanged (17 of 17).

### 46. An air shot's penalty is the record's

Fixed, 6 Nov 2026.

- **Cause:** in the air the HUD took the tick before's penalty for Rule F, which on a take-off tick isn't the one the
  game used ([40](#40-every-demo-carries-the-games-own-record-of-each-shot)).
- **Fix:** with `Extra` it takes the record's, on the ground or in the air, as the report and the comparison do.
- **Proof:** 7 of 213 matchmaking air shots change; no Rule F judgement does. The HUD's index is the same on all 17
  demos.

### 47. The CSV log has the shots the panel took

Fixed, 6 Nov 2026.

- **Cause:** the log held repeat frames' shots by a rule of its own and judged some the panel had dropped.
- **Fix:** each row has the shots the panel took on its tick, with the shot row's verdict.
- **Proof:** none of the 13 logs since [42](#42-shots-are-judged-by-the-games-record-and-a-bursts-first-shot-must-have-recovered) (74,764 rows) has a row with shots and no `shot_ticks`. The panel is
  unchanged.

### 48. The weapon held and the life, for Rule F's events

Fixed, 6 Nov 2026.

- **Cause:** the history file, the report and the comparison read nothing held as item 0, so a draw from nothing
  counted, and looked back past the shot's life.
- **Fix:** as the HUD: nothing held is unknown, a dead tick has no state, events lie in the shot's life.
- **Proof:** no alive tick in the references holds nothing (20,584,977); 1 of 48,850 records looked past its life's
  start, accurate both ways. The report's tables and the HUD's index are unchanged (17 of 17).

### 49. The limit when the scope changes or can't be read

Fixed, 6 Nov 2026.

- **Cause:** the speed rule took the tick before's limit ([17](#17-shots-on-a-weapon-switch-tick-were-lost-and-sniper-shots-were-judged-unscoped)), which before a scope-in on the shot's tick is
  the unscoped one, twice the scoped. With the scope fields unreadable, other players' shots took the unscoped limit.
- **Fix:** with a record, the limit of the record's mode. With the scope unreadable, UNKNOWN by speed for a gun with a
  scoped speed, the record's verdict standing.
- **Proof:** of 48,850 records, 3 are scope-ins on the shot's tick; the report changes on 2 rows (MM_1 73345 and
  74617). In game with the scope fields hidden (FURIA vs NaVi Nuke round 11 from 80400, slot 4, DLL `69ED96A4`), at
  1x with the history file every check passes.

### 50. The tick on screen, one rule for the frame and the network update

Fixed, 6 Nov 2026.

- **Cause:** two copies of the rule. The frame's left the spectated player out by Steam ID, so spectating a bot (all
  have 0) left out every bot; the network update's counted dead pawns, spectators and SourceTV.
- **Fix:** one rule: alive, not SourceTV, a finite time, the spectated pawn left out by pawn. Log columns
  `keys_tick_own` and `network_tick`.
- **Proof:** FURIA vs NaVi Nuke, 1x, no history file: the two ticks disagreed on 1,318 of 3,582 frames, after the fix
  on none of 3,583, and every check passes. The comparison can't check bots: the reference keys players by Steam ID.

### 51. Rule F with the gun's mode unreadable

Fixed, 6 Nov 2026.

- **Cause:** with the mode fields unreadable every tick before a shot read mode 0, so Rule F saw a mode change on every
  silenced M4A1-S and USP-S shot, and a scope-in only on the shot's tick.
- **Fix:** an unread mode is unknown, not 0; Rule F then names no cause, or says UNKNOWN
  ([measurement-spec.md](measurement-spec.md), Rule F). The weapon table gains `m_bUnzoomsAfterShot` and whether a gun
  has a second mode.
- **Proof:** with every tick's mode hidden, the verdicts of all 417 reference shots over Rule F's line agree; before, 32
  of 80 silenced shots read RECOVERING wrongly. In game (Nuke round 11 from 80400, slot 4, fields hidden, DLL
  `5A055372`, CS2 1.41.9.6) at 4x with the file all 111 tally verdicts agree.

### 52. On CS2 1.41.9.6 the HUD misread the aim punch of live-judged shots

Fixed, 7 Nov 2026.

- **Cause:** CS2 1.41.9.6 holds the punch base ticks in ticks, not the half ticks of earlier builds and of the demo
  files, and the HUD halved them. Only shots judged without the history file are affected: a tester's FACEIT shot read
  3.2° for the game's 2.7°, and with `Extra` every punch read 0.
- **Fix:** the unit comes from the shot tick's own recoil base, which the shot writes; neither unit fits, no mark
  ([`hud_game_shot.cpp`](../plugin/cs2-server-plugin/hud_game_shot.cpp)).
- **Proof** (`m4/punch-check/proof`, 1x, no history file, `E6159C26`): the FACEIT shot 2.7048°, clean in 48.21 ms;
  MM_2 punch 16 of 16 (was 15 of 16).
- **Open:** that FACEIT segment fails speed (91%), ground and limit in both builds: on 13% of ticks the state shown is
  4 ticks off the demo tick.

### 53. TAGGED and hit lines on the panel

Added, 7 Nov 2026.

- **Fix:** under "Hit marks", a pink line through the graph at each hit, and TAGGED with "slowed to N%" while the
  modifier is under 1: the value on the tick shown, carried along the recovery line from the newest reading at or
  before it ([`HudHitDetector::ModifierAt`](../plugin/cs2-server-plugin/hud_hits.h)).
- **Proof:** "slowed", replayed through the HUD's detector over 51 in-game logs: 5,445 of 5,446 slowed ticks
  (`m4/tagged-replay2`). In game 112 of 112 ticks on Nuke, 216 of 216 on MM_2.

### 54. Graph zoom, and a mark at a shot that did damage

Added, 7 Nov 2026.

- **Fix:** the wheel over the graph zooms it, 1.25× a notch, down to 0.25 s. A shot that took health from an enemy is
  marked, from the history file (version 7, shot flag bit 3), where [tools/history](../tools/history) pairs
  `player_hurt` with shots.
- **Proof:** the file's flag equals the shot report's `hit` on 43,419 of 43,419 shots of 15 demos
  (`m4/video-graph/hits-proof`). In game "connected" 26 of 26 shots on Nuke and 5 of 5 on MM_2 (DLL `D3A16AFF`); the
  wheel zooms only over the graph (`m4/video-graph/ux`).

### 55. The panel on the player's own clock

Added, 7 Nov 2026.

- **Problem:** with TrueView the spectated player is drawn ahead of the snapshot the panel read ([4](#4-trueview-re-simulates-only-the-spectated-player)), so the
  panel trailed the body on screen.
- **Fix:** once the history file lines up, the panel follows the player's own tick
  ([`hud_player_clock.h`](../plugin/cs2-server-plugin/hud_player_clock.h)), after they've run ahead on 4 ticks on
  screen in a row, with the file's values ([`HudFileFollower`](../plugin/cs2-server-plugin/hud_history_store.h)).
  Version 8 of the file adds the velocity modifier on every tick ([history.md](history.md)). The launcher turns
  TrueView on (`+cl_demo_predict 2`).
- **Proof** (19 runs over 16 demos, DLL `4278B593`, [`tools/check_player_clock.py`](../tools/check_player_clock.py),
  `m4/player-clock/proof/final`): on all 53,228 rows the panel followed, speed, keys and ground are the reference's on
  the player's tick, and TAGGED on all 1,487 slowed ticks. At 1x the player's tick is the drawn position's on 92.4% of
  29,884 moving rows, one past it on 7.0%. On 1.41.9.7 and 1.42.0.1 it is the position's on its frame on 20,117 of
  20,176, none off ([70](#70-on-cs2-14197-the-check-not-the-panel-fell-a-tick-behind)). Offline the file's modifier
  equals the reference's on all 18,772,362 alive ticks.
- **Live checks with TrueView on** fail where main's do (`m4/predict2`): `compare_reference.py` reads the tick on
  screen, which TrueView re-simulates.
- **Open:** the graph shows a hit or a death up to the lead before the picture. At 2x the panel trails the picture: 2
  ticks on 59% of moving rows on Nuke, 1 on 24%.

### 56. A hit's aim punch time over each hit

Added, 8 Nov 2026.

- **Fact:** a hit adds no inaccuracy: on matchmaking shots fired 0 to 3 ticks after the shooter was hurt, inaccuracy
  less penalty, movement and air is 0 on 606 of 614, the other 8 one recovery tick below. What it does to the bullets
  is the aim punch ([41](#41-aim-punch-from-the-games-own-value-at-each-shot)).
- **Fix:** "+N ms" over each hit: the punch's time from the kick (a change of `m_unpredictableBaseTick`, 2 ticks
  before the hit mark on 744 of 747 hits) until the model reads 0.
- **Proof:** the plugin's code against `compare_reference.py`'s own model over four version 9 files: the same whole ms
  on 1,020 of 1,020 kicks. In game (`m4/change-requests`), FURIA vs NaVi Cache from tick 14200: live and after seeks,
  each hit reads the file's value.
- **Open:** HOUNGOUNGAGNE's local-server demo shows no player: its SourceTV controller has no pawn.

### 57. CS2 crashes after loading some demos, FACEIT's among them

Worked around, 8 Nov 2026.

- **Problem:** HOUNGOUNGAGNE's FACEIT demo and faceit5 crash CS2 about 3 s after loading, and on a seek back into the
  first minute, with or without the plugin: an access violation at client.dll+0xb0206b (CS2 1.41.9.6, `m4/faceit-crash`).
- **Cause:** their first packet adds an `instancebaseline` entry, so the first full packet carries the table, and
  CS2's skip or seek back to it starts from the tables saved after sign-on, which lack the entry. Copies without that
  table play. 2 of the 20 demos here have it.
- **Fix:** the launcher plays a repaired copy: `hud-history.exe -repair-to` moves the full packet's `instancebaseline`
  into the saved tables ([`repair.go`](../tools/history/repair.go), [launcher/README.md](../launcher/README.md) step 4).
- **Proof:** the copies equal their demo outside the two messages; the 18 other demos get no copy. Through the launcher
  (`m4/faceit-crash/l7` to `l10`), no crash on HOUNGOUNGAGNE's demo through 78 seeks back, or on faceit5 through 10.

### 58. CS2 1.41.9.7 crashed with the plugin

Fixed, 12 Nov 2026.

- **Problem:** on CS2 1.41.9.7 (11 Nov 2026) the game dies with an access violation right after the plugin's first
  hooked frame, before the demo plays (`m4/cs2-nov11/repro`, v1.10.0's code, `9100266E`).
- **Cause:** the update removed three virtuals from `INetworkMessages` and moved others, moved three in the engine
  interface and gave `ExecuteClientCmd` two more parameters: the plugin called and hooked the wrong slots.
- **Fix:** CSDM's `63257efa` with s2sdk `21654ee`, pulled the day after it landed ([UPSTREAM.md](../UPSTREAM.md)).
  The FireBullets hook is re-applied on the new lookups.
- **Proof** (`m4/cs2-nov11`, 1x, `18A0A93B`): MM_2 from 86000 passes every check with and without the history file
  (1,415 and 1,416 ticks, 68 of 68 tally shots by their record); FURIA vs NaVi Nuke from 80400 the same (4,807 and
  4,799 ticks, 82 of 82). The history file lines up at the offsets of 1.41.9.6. A menu switch turns its part off and
  on (`session`).
- CS2's demo tick counter now reads one lower for the same state: the logs' server tick equals the demo tick, was
  one behind. The HUD measures that offset, nothing assumes it.
- The first MM_2 run had 1 of 68 shots judged by speed: its tick wasn't drawn while the unit tests were still
  building. The rerun has it.

### 59. A hit punches from the tick after the damage, and slows from the one after that

Fixed, 12 Nov 2026.

- **Problem:** the impact mark sat in the middle of the speed cut, 1.5 ticks after the tick it belongs on, and "+N ms"
  left out the first tick of the punch.
- **Fact** (12 demos: 5 matchmaking, 4 FACEIT, 3 pro; `m4/changelog-v2/flinch-timing`), with D the damage tick on the
  victim's own command clock (`m_nTickBase`; `m_flTimeOfLastInjury` agrees):
  - CS2 writes the punch into the snapshot of D with its base tick at D + 2: 3,981 of 3,997 kicks.
  - The speed cut lands on the base tick too, so it shows in the snapshot of D + 2: 3,370 of 3,400.
  - The bullets, by the game's own `aim_punch` of each matchmaking shot less the shooter's own recoil (that recoil
    model alone gives the game's value on 11,361 of 11,387 shots with no kick near): a shot on D carries no hit punch
    (10 of 10), on D + 1 the whole kick, not yet shrinking (21 of 21), from D + 2 it shrinks from the base (40 of 41,
    the other a 0.17° kick already under the cutoff).
- **Fix:** the impact mark goes on the tick after the damage: the kick's tick + 1, and without a kick (arms, legs, a
  helmeted head) the tick before the cut (`HudHitImpactBack`). Over the 12 demos that is the tick after a damage tick
  on 4,663 of 4,672 speed cuts. "+N ms" counts from that tick: the model's time plus one tick (15.6 ms).
- **Proof** (`m4/changelog-v2/val1`, 1x: FURIA vs NaVi Cache from 14200 and MM_2 from 86000, each with TrueView off
  and on, Nuke from 80400 with it on): "hit impact", the mark's tick is the tick after the player's `player_hurt` on
  19 of 19 hits, none a tick off; hits real, found and cause 19 of 19.
- Two of the five runs fail other checks, as 1.10.1 does: Cache's scripted seek back counts 2 of 7 shots twice
  ("shots real", as in `m4/change-requests/run3`), and MM_2 with TrueView forced fails speed on 10% of ticks
  ([55](#55-the-panel-on-the-players-own-clock); the release's `server.dll` twice in `m4/changelog-v2/val-rel`).

### 60. The player's latency, from their own commands

Added, 12 Nov 2026.

- **Fact:** every user command in a demo carries how far ahead of the server the player's client ran when it made it
  (`CBaseUserCmdPB.prediction_offset_ticks_x256`), the number TrueView replays by. Read by a second parser over three
  demos, per player: matchmaking 3.5 to 7.4 ticks (54 to 116 ms) where the scoreboard says 23 to 71; FACEIT 2.9 to
  11.3 ticks against 15 to 47; a LAN match 1.9 ticks, 29 ms, against 0.
- **Fix:** "Latency" in the menu (off by default) shows it top left, in ms and ticks, for the command the server ran
  on the tick shown ([`hud_keys.h`](../plugin/cs2-server-plugin/hud_keys.h)).
- **Proof** (`m4/changelog-v2/val1`, the runs of [59](#59-a-hit-punches-from-the-tick-after-the-damage-and-slows-from-the-one-after-that)):
  "latency", the log's value is the reference's for the command of that tick on 9,011 of 9,011 ticks, none a tick
  off, in the three TrueView runs with the panel on the player's clock. On LAN 1.8 to 2.1 ticks (30 ms), the
  matchmaking player 4.7 to 7.5 (mostly 75 ms).

### 61. CS2 pauses between two ticks; the tick steps stop on one

Added, 13 Nov 2026.

- **Fact** (FURIA vs NaVi Cache, `m4/changelog-v2/s1` to `s4`), by CS2's own tick readout:
  - After a pause or a seek, `demo_step_tick` ("play one tick and pause") moves 2 ticks, then 1 each: 14700, 14702,
    14703, 14704; after a seek to 14702, 14704. CS2 had stopped between two ticks, the next one already read.
  - `demo_pauseatservertick N` stops on the tick itself, and N counts as the server did: 59648 paused demo tick 15210
    (the demo's ticks are 44,438 behind there), and the steps after it were 15211, 15212, 15213.
  - A `demo_resume` after that command drops the pause: the demo played on from 14723 to where the next click came.
    Before it, the pause holds.
  - A seek while paused stays paused.
- **Fix:** ◁ TICK ▷ ([`HudTickStepper`](../plugin/cs2-server-plugin/hud_playback.h)). Paused on a tick: `demo_step_tick`.
  Paused between two, or stepping back: a seek to 2 ticks before the target, then on to it with
  `demo_pauseatservertick`. While playing, ▷ pauses 3 ticks on. The server's tick count is the lead the history file
  lines up by; without it, CS2's own step and a plain seek.
- **Proof** (`m4/changelog-v2/s5`, TrueView off): from CS2's own pause at 14721, ▷ four times, ◁ three times, ▷ twice
  read 14722, 14723, 14724, 14725, 14724, 14723, 14722, 14723, 14724; ▷ while playing paused 3 on, ◁ while playing 1
  back. CS2's readout and the panel's newest tick agree on all 14 screenshots. With TrueView on (`s6`): 12 steps, each
  1 tick, the panel back on the player's clock after every seek.

### 62. Demos from CS2 1.41.9.7 had no history file

Fixed, 13 Nov 2026.

- **Problem:** HOUNGOUNGAGNE's FACEIT demo (Dust II, protocol 14197, recorded on CS2 1.41.9.7) failed in
  `hud-history.exe`, `tools/reference` and `tools/shotreport` on its first snapshot: "unable to find existing entity
  154". Without the file, TrueView kept drawing the player ahead while the panel stayed on the tick shown: a shot showed
  4 ticks after its muzzle flash, and a headshot stayed white.
- **Cause:** 1.41.9.7 sends 2,860 one-byte fields (`uint8`, `int8`, small enums) with a new encoder, `fixed8`: 8 raw
  bits where demoinfocs v6.0.0-rc.1 reads a varint. It is the only change in the demo's serializers against protocol
  14196.
- **Fix:** demoinfocs pinned to commit `3818448a5324` (upstream PRs #764 and #765, merged 12 Nov 2026): rc.1 and the
  fixed-width decoders, nothing else. No release has it yet.
- **Proof** (`m4/video-55847`, `m4/protocol-14197/g1`):
  - The demo reads: 2,227 shots from FireBullets records against 2,227 `weapon_fire` events, 416 of 417 gun hits on a
    shot, history file in 6.4 s.
  - Older demos read the same as before: reference ticks, shots and hits and the history file are byte for byte rc.1's
    on faceit_anubis (14196), MM_2 and NaVi vs Falcons Mirage (14194).
  - In game (cs2-test, TrueView on): the file lines up (117 of 117 moving ticks) and the panel follows the player's
    clock. Redbull76's AK shot at 55850, 10.24 u/s, is a white dot, accurate by the game's record; his headshot at 55857
    and HStree's scoped SSG 08 headshot at 101885 are green dots.
- **Open:** without the file, the panel drew 55850 as a cross on HOUNGOUNGAGNE's screen. Not reproduced.

### 63. The CS:GO panel against the demo

Fixed, 20 Nov 2026 (branch `spike/csgo`).

- **Problem** (`m4/csgo/run3/run13`, NaVi vs G2 Mirage, 128 ticks): speed within 0.01 u/s of the demo on 94.6% of
  moving ticks; 57 of 410 shots never reached the panel; at 128 ticks the rules' windows were half as long.
- **Causes:**
  - The client rewrites `m_vecVelocity` after the update on about 5% of moving ticks. The value as it arrives is the
    demo's.
  - GOTV demos leave a gun picked up from the ground without an owner (`m_hOwnerEntity` empty), and its clip,
    `m_fLastShotTime`, `m_fAccuracyPenalty` and `m_flRecoilIndex` stop updating: 347 of the demo's 3,277 shots. Only
    `weapon_fire` shows them, and their penalty is stale.
  - The late stop (0.5 s), the fresh penalty's window (4 s) and the burst gap were counted in ticks at 64.
- **Fix** ([`hud_csgo.cpp`](../csgo-plugin/hud_csgo.cpp)): speed from a receive proxy on `m_vecVelocity[0]` and `[1]`;
  shots from `weapon_fire`, judged a tick late; an ownerless gun's penalty unknown, in the panel and the shot report
  (one Mirage verdict changes: s1mple's AWP at 380182, recovering to accurate); the windows scaled by the tick interval
  (`HudScaledTicks`); the damage mark from a gun's `player_hurt` that took an enemy's health; CS:GO's slow-down recovers
  at 0.5 a second.
- **Proof** (`m4/csgo/run3/run15`, csgo-test, eight segments from tick 45300, 352,121 ticks read with the seeks; the
  parser's dump `run13/probe.csv`, the shot report `m4/csgo/shotreport3`):
  - Per tick: speed within 0.01 u/s on 201,899 of 201,899 moving ticks (the entity's own field: 191,804); movement
    keys, walk key, ground, scope and slow-down on 352,121 of 352,121; max speed for the demo's weapon on 342,191 of
    342,191; limit 0.34 × max speed on 184,508 of 184,508.
  - Shots: all 413 report shots on followed ticks, none missing; verdict, speed, limit, weapon and damage mark equal on
    413 of 413, 57 of them fired with an ownerless gun. One more panel shot, on the tick the camera reached the player.
  - Timing of 102 bursts: stopped before equal on 59, too early on 14 of 14, kept moving on 11 of 12. Three differ as
    `docs/shot-report.md` says they can: the HUD judges each tick by its own limit, the report by the shot's (two AWP
    shots after scoping in, one shot before a switch to a grenade). Five stops longer than the panel had followed the
    player are unknown; six bursts began before the camera reached the player, and the panel counts from its first
    shot seen. Two at the limit have no timing; two are in warmup, which the report leaves out.
  - Hits: 74 of 74 hits that slow marked on their own tick; 19 fire hurts unmarked (fire doesn't slow in CS:GO); two
    marks where the demo's slow-down drops without a `player_hurt`.
  - While following one player the panel missed 79 of 17,654 ticks (0.45%), mostly 4 to 8 at once, when a frame read
    several; timing across a gap is unknown.
- **Open:** the 0.34 limit is CS2's, not measured in CS:GO (its demos hold no per-shot inaccuracy; measured in 65).
  A GOTV demo's camera follows the recorded director unless `spec_autodirector 0` is set. One demo, one map.

### 64. CS:GO demos with a snapshot every other tick

Fixed, 20 Nov 2026 (branch `spike/csgo`).

- **Demos:** five FACEIT GOTV demos from a shared folder (Vertigo, Dust2, Overpass, two Inferno; protocols 13800 to
  13846). Checked before playing (`m4/csgo/demo_check`): header, every frame and net message, no file transfers,
  menus, cvar queries or console commands but `cl_spec_mode 5`. All five load and play with the panel.
- **Problem** (`m4/csgo/run3/run18` to `run22`, one run per demo): the 185 bursts timed had no timing at all, and
  the four demos before 13846 showed no key held on any tick.
- **Causes:**
  - The demos hold every second tick of the 128-tick server (`tv_snapshotrate 64`). Each update looked like a missed
    tick, and timing across a missed tick is unknown.
  - With 2-tick steps the tick at 0.5 s can be skipped: the late-stop check came after the stop check, so a stop seen
    at 0.52 s counted as a stop (Vertigo 155646, 66 ticks, `run23`). Rule F looked for the tick just before each
    tick, missed it, and judged a landing between two snapshots as no landing (an AK at Vertigo 260623, accurate,
    the report recovering).
  - Demos before 13846 don't record `m_nOldButtons`; the field stays 0.
  - As a player slows down, the camera still trails by the distance it had at speed, beyond what the lower speed
    allows: the panel lost the player and started over 39 times while following in one Vertigo run (`run25`), which
    also drops a shot judged a tick late (a Tec-9 at 300645) and the timing of three bursts. On landing
    the networked feet stop at once while the drawn eyes are still coming down: 4 of the 5 losses left (`run29`).
- **Fix:** the snapshot step is the commonest step between a player's updates (`hud_csgo.cpp`); only a longer one is
  a gap. The late stop is checked first (`hud_shots.cpp`). Rule F looks back up to one snapshot step for the tick
  before (`hud_recovery.cpp`; the shot report likewise, `snapshot_ticks` in `meta.json`). Keys are hidden when the
  demo never sends `m_nOldButtons`. The player already followed keeps the camera within 72 units;
  the height allowed counts the fastest vertical speed of the last 0.12 s.
- **Proof** (`run32` Vertigo 13813 and `run33` Inferno 13846, four 2,500-tick segments each; `run34` the Mirage run of
  finding 63; the parser's dumps `m4/csgo/shared/probe`, the shot report `m4/csgo/shared/report2`):
  - Per tick: speed within 0.01 u/s on 56,795 of 56,795 and 53,585 of 53,585 moving ticks; keys hidden on 82,875 of
    82,875 Vertigo ticks, equal on 76,081 of 76,081 Inferno ticks; ground, scope and slow-down on all; limit on
    53,938 of 53,938 and 45,252 of 45,252.
  - Shots: verdict, speed, limit, weapon and damage mark equal on 292 of 292 and 233 of 233. One report shot on the
    last tick before a seek wasn't judged; one panel shot on the tick the camera reached the player.
  - Timing: 70 of 70 Vertigo bursts equal (46 stopped before, 21 too early, 3 kept moving); Inferno 29 of 32 equal,
    one borderline shot without timing, two unknown in both.
  - Hits: 40 of 40 and 19 of 19 that slow marked on their own tick.
  - Mirage: as finding 63 (407 of 407 shots equal, the same three timing differences).
  - Lost the player while following: never on either demo (Mirage: once, as in `run31`). Snapshots missed while
    following: 0.22% and 0.17%.
- **Open:** a shot between two snapshots is judged by the snapshot after it; the one before can be on the other side
  of the line (12 borderline shots on each demo). Timing comes in steps of 15.6 ms.

### 65. CS:GO's limit is 0.34 of max speed, measured

Checked, 20 Nov 2026 (branch `spike/csgo`).

- **Question:** CS:GO demos hold no per-shot inaccuracy, so the panel's limit, 0.34 x the gun's max speed in its
  mode, was CS2's rule taken on trust.
- **Method** (`m4/csgo/limit`, runs `m4/csgo/run3/run35` to `run39`): a local Dust2 server on csgo-test, the player
  walking at set speeds with `cl_forwardspeed` (held to 0.001 u/s), the game's own inaccuracy from
  `cl_weapon_debug_print_accuracy` (every frame, no shots; nothing for snipers) and, for the snipers, from
  `weapon_accuracy_logging` (each shot, development-only, made settable by the plugin's test script).
- **Result:** every gun's inaccuracy stays at its standing value up to 0.34 x max speed and rises past it:

  | Gun | Max speed | Last speed at the standing value | First above it |
  |---|---|---|---|
  | AK-47 | 215 | 73.100 (0.3400) | 73.121 (0.3401) |
  | Glock-18 | 240 | 81.600 (0.3400) | 82.800 (0.3450) |
  | Negev | 150 | 50.985 (0.3399) | 51.015 (0.3401) |
  | P90 | 230 | 78.177 (0.3399) | 78.223 (0.3401) |
  | AWP | 200 | 67.98 (0.3399) | 68.02 (0.3401) |
  | AWP scoped | 100 | 33.99 (0.3399) | 34.01 (0.3401) |
  | SSG 08 scoped | 230 | 78.18 (0.3399) | 78.22 (0.3401) |

  A scoped gun's limit is 34% of its scoped max speed (the AWP: 34 u/s, not 68). Exactly at the limit is still
  accurate.
- **Shape:** past the limit the AK-47 adds 0.1751 x ((v / 215 - 0.34) / 0.61)^0.25, within 0.00012 of the game at 12
  speeds from 0.3401 to 0.95. A fourth root: 0.03% over the limit (73.121 u/s) adds 11% of full running inaccuracy,
  1.5% over (0.345) adds 30%. Standing is 0.0064, at 0.3401 0.026.
- **Open:** crouched walking (CS:GO's crouch speed is also 0.34 x max speed) and guns not listed.

### 66. ◁ ▷ visits only the bad shots in duels

Checked, 8 Dec 2026 (branch `feat/duel-shots`).

- **Question:** HOUNGOUNGAGNE never used ◁ ▷ through the bad shots: most of them are spam, someone running through a
  smoke. His rule: only a gun one counter-strafes for (a rifle or the Deagle), and only in a duel, the 2 s up to a kill
  or death of the shooter.
- **Method** (`m4/duel-shots`, `dump.ps1`, `count.py`): `hud_tests --index` on six history files, its new `in_duel`
  column from the same function the panel uses (`HudDuelBadShotTicks`). Kills as in KILLS mode: in the match, by a
  player, not one's own.
- **Result:** bad shots ◁ ▷ visits, in the match:

  | Demo | Before | After | Kept | Cut: other gun | Cut: no duel |
  |---|---|---|---|---|---|
  | FURIA vs NaVi, Cache | 265 | 64 | 24% | 126 | 75 |
  | FURIA vs NaVi, Nuke | 445 | 92 | 21% | 294 | 59 |
  | HOUNGOUNGAGNE's FACEIT | 292 | 92 | 32% | 120 | 80 |
  | FACEIT 5 | 185 | 55 | 30% | 58 | 72 |
  | MM_2 | 243 | 68 | 28% | 120 | 55 |
  | demo_28 | 199 | 53 | 27% | 105 | 41 |

  About 5 to 9 a player instead of 20 to 45; 1 to 5 of each demo's are Deagle shots. Most of the other guns' are
  pistols (44 to 277 a demo); AWP and Scout bad shots are 9 to 18 a demo, left out with them.
- **Corpus** (`m4/duel-shots/corpus`, `run.ps1`, `check.py`): every CS2 demo, 21 (the 7 CS:GO ones have no steps),
  through this branch's `hud-history.exe`, the rule written again in Python from the dumped bursts and kills. Python
  and the HUD agree on all 4967 bad shots. 1292 are duel shots (26%, 19 to 37% a demo; 45 Deagle). Left out though
  in a duel's 2 s: 85 AWP and Scout shots, 746 with other guns: 532 pistols (Glock 223, USP-S 131), 195 SMGs, 19 others.
- **In game** (`m4/duel-shots/e2e`): this branch's launcher on the Cache demo, cs2-test. The HUD indexed 64, the
  dump of the launcher's new history file 64. On molodoy (5 duel shots of 16 bad) ◁ ▷ read 2/5 at tick 34697, then ▷
  landed on 118440, 118482 and 128207, the dump's 3rd to 5th; ▷ again: none; ◁: 118482. At 128207 the kill feed shows
  b1t killing him 33 ticks later.
- **Open:** whether the AWP and Scout belong in.

### 67. A shot whose tick wasn't read is not a death-tick shot

Checked, 9 Dec 2026 (branch `fix/record-only-stall`).

- **Question:** without a history file, two 1x runs of the same Cache duel gave different rows for three shots. Why?
- **Cause:** both runs skipped ticks: 14795 in one, a 5-tick stall at 14916 to 14920 in the other, half a second after
  `drive.py` captured the window. A shot on a skipped tick is UNKNOWN (G15), as 14795 was. The shot at 14916 instead
  became a record-only shot (finding 40): its shooter died before the next read tick, 14921, and his gun dropped in
  that update, so no magazine drop showed it. The HUD then took it as fired on the death tick, which it takes from the
  shooter being dead now, and used the tick before's state: 110.4 u/s, the speed at 14915, where the shot's tick read
  120.8.
- **How often that call is right** (`m4/upstream-sync/truth`, `gaps.py`, the reference parser's `-shots` and
  `-hurts`): of the 163 deaths in the Cache demo, 99 come within 16 ticks of the victim's last shot. That shot was on
  the death tick 11 times, 1 to 4 ticks before it 62 times. When a stall or fast playback hides the shot's tick and
  the death shows at the next read, the shot was on the death tick 11 times in 73.
- **Change:** the HUD keeps the ticks its network updates read. A dead shooter's record-only shot is on his death tick
  only if its tick was read; else it is a shot on a skipped tick: no speed, UNKNOWN.
- **In game** (`m4/upstream-sync/x8-main`, `x8-fix`, `claims.py`): ticks 14430 to 40500 at 8x, once on main's build,
  once on this branch's, each logged record-only shot checked against the demo's FireBullets records on a death tick.

  | Build | Logged | Death-tick call right | Wrong |
  |---|---|---|---|
  | main | 2 | 1 | 22164: called the death tick, ACCURATE at 55.69 u/s, the speed at 22163; the shot's tick read 45.15 |
  | this branch | 3 | 2 | 14680: on the death tick, but 8x skipped it: UNKNOWN |

  At 1x the death tick is read: five earlier runs of this demo all read 14680, so it stays a death-tick shot.
- **Open:** a skipped death-tick shot loses its verdict. Telling it apart live would need the death's tick, which the
  HUD reads only from the history file.

### 68. CS2 1.42.0.1 needs no change

Checked, 9 Dec 2026.

- **Question:** CS2 1.42.0.1 (7 Dec 2026) is newer than the last version checked, and the launcher says so. Does the
  panel still read it right?
- **Proof** (`m4/cs2-1.42`, 1x, main `3790e9c`, `server.dll` `65D12089` and its rebuild `8C07F825`): the plugin logs
  "HUD fields: all read". FURIA vs NaVi Nuke from 80400 passes every check without and with the history file (4,811
  and 4,822 ticks, 82 of 82 tally shots by their record). MM_2 from 86000 passes every check in 4 runs without the
  history file and 1 with it (1,416 ticks, 68 of 68).
- Two more MM_2 runs, made while other programs kept this PC busy, skipped tick 86004 right after the seek and judged
  its shot by speed (67 of 68), as one run did in [58](#58-cs2-14197-crashed-with-the-plugin). Everything else passed.
- **Through the launcher** (`launcher-run`): Nuke plays with the panel and TrueView, the graph's history is ready
  after 18 s, clean-up complete.
- **Not checked:** a demo recorded on 1.42.0.1.
- **Change:** the launcher's checked version is 1.42.0.1.

### 69. What the victim's screen showed of the killer

Added, 10 Dec 2026.

- **Fact:** a demo records, for every frame a command was made from, the tick of the other players the screen was
  drawing (`CSGOInputHistoryEntryPB.render_tick_count` and its fraction) and the player's own time
  (`player_tick_count`). Their difference is the command's latency ([60](#60-the-players-latency-from-their-own-commands)):
  within 0.02 ticks on 98% of 148,081 frames of 20 players (`m4/victim-view`: MM_2, 512 ticks; FURIA vs NaVi Cache,
  4,800 ticks; read by a third parser, `probe`). So a player's screen draws the others their latency behind the
  player's own time. TrueView replays the same gap: it leads by 4 or 5 ticks where the latency is 4.75, by 7 or 8
  at 7.5 (`m4/changelog-v2/val1/mm2-tv`, 1,185 rows).
- **Added:** in the kill steps' VICTIM view, from the shot on: "fired at 36 u/s · on screen 155 u/s, 79 ms behind"
  ([measurement-spec.md](measurement-spec.md), 20). The screen's tick is the shot's tick minus the victim's latency
  on it.
- **The shot that killed** is on the kill's own tick in 343 of 344 gun kills of two demos, a tick before in 1.
- **The tick is the command's:** it lies within half a tick of the render ticks of that command's own frames on
  37,672 of 37,679 commands. A command's frames span about two thirds of a tick.
- **In game** (`m4/victim-view/e2e`, `server.dll` `D56BA44B`, `check_seen.py`): 8 kills of the Cache demo and 6 of
  MM_2 replayed in the victim's view. On 14 of 14 the logged latency is the demo's for the victim's command on the
  shot's tick, and both speeds are the reference's within 0.15 u/s.
- **How often it differs** (`seen_all.py`, MM_2's 164 gun kills, victims' latency 48 to 269 ms, median 76): the
  killer was under the limit at the shot and over it on the victim's screen in 14, the other way round in 2, over
  in both in 24, under in both in 124. Largest: fired at 36 u/s, 155 on screen. On LAN (Cache, 29 ms) the two speeds
  differed by at most 24 u/s in the 8 kills.
- **Not covered:** the model's animation, which no demo records. The frame that showed the victim their death came
  later than the tick shown here. Demos without latency (the Nuke demo) show no line.

### 70. On CS2 1.41.9.7 the check, not the panel, fell a tick behind

Fixed, 10 Dec 2026.

- **Problem:** on 1.41.9.7 and 1.42.0.1, `check_player_clock.py` put the panel a tick behind the drawn position on
  17.6 to 20.5% of moving rows at 1x (FURIA vs NaVi Nuke from 80400, four runs). On 1.41.9.6 the same round read 93.3%
  the same tick, 6.4% one past ([55](#55-the-panel-on-the-players-own-clock)).
- **Cause:** the check compared two frames. The tick log is written on a demo tick's first frame; `hud-drawn.csv` has
  one row per network tick, with the state of a later frame when the tick spans more than one. Since 1.41.9.7,
  TrueView often runs the player a tick further on a later frame of the same tick: on 747 to 887 of about 4,160 rows,
  against 2 of 4,162 on 1.41.9.6. On most of those, the first frame still has the snapshot's state: the player's own
  time reads the tick shown, and the panel and the position stay on the tick before. The panel reads the player's time
  every frame, so on the later frame it moves on with them.
- **Proof** (`m4/player-clock-drift`; 13 runs on 1.41.9.7 and 1.42.0.1: Nuke 4, MM_2 6, Cache 3): on its own frame
  (the tick log's `x`, `y`), the position is on the panel's tick on 20,117 of 20,176 moving rows, none a tick off. The
  other 59 match no single reference tick: at 50 to 67 u/s TrueView's path is up to 0.35 u off the server's, or two
  ticks share the spot. The rows the old check called behind are those where the drawn row's position isn't the tick
  log's (654 of 654 in `changelog-v2/val1`). Where the drawn row is the tick log's own frame (656 one-frame ticks
  there), the body as drawn lies between the panel's tick and the one before on all.
- **Fix:** the picture line compares the panel with the tick log's own position and no longer reads `hud-drawn.csv`
  ([`tools/check_player_clock.py`](../tools/check_player_clock.py)). On 55's 16 runs at 1x (1.41.9.6) it reads as
  before: the same tick on 92.4% of 29,889 moving rows, one past on 7.0%.
- **Not logged:** the panel on a tick's later frames: the tick log has only the first.

### 71. The report page reads a demo in the browser

Added, 10 Dec 2026 (branch `claude/web-report`). Proven against the native tools' Linux and Windows builds.

- **What it is:** the report prototype (currently offline) reads a dropped demo in a Web Worker and shows a player's score,
  breakdown, practise line and bad first shots.
- **No rule is written a third time.** Two WebAssembly modules ([`tools/webreport`](../tools/webreport/build.mjs)):
  `history.wasm` is [`tools/history`](../tools/history/main.go) itself, built for the browser, and writes the history
  file; `rules.wasm` is the plugin's and launcher's own C++ (`hud_shot_index`, `hud_kills`, `summary`, the files the
  unit tests build), which reads that file as the panel does. `report.cpp` only prints their results as JSON; the
  page's timing text is `HudFormatShotTiming`'s, its lines `SummaryBreakdown`'s and `PractiseLine`'s, its percent
  `ScorePercent`'s. The Go report (`tools/shotreport`) is not used.
- **Change to `tools/history`:** `run` is split into `readDemo` (a reader in, the tables out) and the file writing;
  `main` moved to `main_cli.go`; `main_js.go` is the browser's entry. The native tool's history file is the same
  bytes as before on 4 demos (the 2023 demo and the three clips below).
- **The build** (`node tools/webreport/build.mjs`, Go 1.27.3, wasi-sdk 25): `history.wasm` 12,793,556 bytes
  (2.6 MB gzipped, `c07a130c`), `rules.wasm` 126,009 bytes (`63ee650f`). The same bytes from a copy of the
  repository in another folder, and on Windows (Node 26.14, wasi-sdk 25 for Windows). `go list -deps` finds no
  `net` package in it.
- **Equal** (`node tools/webreport/check.mjs --browser`; Linux, Node 22.23, Chromium 158): the history file is the
  native `hud-history`'s byte for byte; the report's JSON is `report-native`'s character for character (the same
  C++, built with clang for Linux); its rows are `tests/index_dump.cpp`'s; and the page draws every player's
  percent, score, breakdown, practise line and bad first shots as that JSON has them.

  | Demo | Size | First shots | Bad shots on the page | Native | Node | The page | Chromium's memory, peak over idle |
  | --- | --- | --- | --- | --- | --- | --- | --- |
  | pracc 2026, de_nuke (`71101377`) | 410.8 MB | 772 | 356 | 9.0 s | 42.3 s | 45.0 s | 510 MB |
  | xplay 2026, de_mirage (`6a0dadb0`) | 223.5 MB | 618 | 238 | 7.9 s | 33.6 s | 35.6 s | 396 MB |
  | matchmaking 2023, de_mirage (`84a1a419`) | 60.6 MB | 0 | 0 | 2.5 s | 9.1 s | 9.8 s | 287 MB |
  | three clips, builds 14090 to 14197 | under 1 MB | 9, 3, 1 | 0 | 0.1 s | 0.1 to 0.4 s | under 1 s | 107 MB |

  The first two are from CS Demo Analyzer's public test demos, the third from demoparser's, the clips from
  demofile-net's (bots, outside a match). The page's time is its own "read in"; memory is the resident memory of
  Chromium's processes, and includes Playwright handing the file over. The rules take 0.7 s of the 45. The only
  requests were GETs to the page's own site.
- **Equal on Windows** (`m4/web-report`; Node 26.14, Chromium 159): the same check against `hud-history.exe`
  (`1D233849`, from `build.ps1 -Ci`), the rows `hud_tests.exe --index` wrote, and a `report-native` built with
  MSVC 14.51 (`cl /std:c++20 /O2`, `report.cpp`'s one `__attribute__` blanked by a forced include). Every line
  "same":

  | Demo | Size | First shots | Bad shots on the page | Native | Node | The page |
  | --- | --- | --- | --- | --- | --- | --- |
  | `mm-ancient` (`d576fe24`) | 238.4 MB | 587 | 243 | 6.9 s | 33.1 s | 34.4 s |
  | `hltv-navi-falcons-m1` (`22581775`) | 293.0 MB | 353 | 142 | 8.4 s | 40.9 s | 42.3 s |

  MSVC's `report-native` writes its stdout with `\r\n`; `check.mjs` drops the `\r`, as it did for the CSV.
- **By hand** (`m4/web-report/e2e`; the built site served locally, in the Claude desktop app's browser, Chromium
  156): each demo given by a drop or the file picker, and every player's lines and bad shots on the page compared
  with that `report-native`'s JSON. All equal:

  | Demo | Size | Given | The page | `hud-history.exe` | Bad shots on the page |
  | --- | --- | --- | --- | --- | --- |
  | `hltv-navi-falcons-m1` (`22581775`) | 293.0 MB | dropped | 41.7 s | 8.7 s | 142 |
  | `faceit-nuke` (`ba1cafbe`), in a 375 px window | 181.7 MB | file picker | 25.3 s | 5.4 s | 210 |
  | `old-g2-navi-m2` (`9d3e6bb1`) | 460.0 MB | dropped | 44.1 s | 7.7 s | 177 |
  | `hltv-navi-falcons-m1`, its first 20 MB | 20.0 MB | dropped | 2.8 s | 0.6 s | 22 |

  The player list, the SteamID64 box ("Not in this demo." for an unknown one) and "Duels only" (exactly the duel
  shots, for every player) work; a player without first shots gets the line for that; the cut demo gets "The demo
  ends abruptly". At 375 px no row is wider than the window. A gzip and a zip file get the compressed message, and a
  demo given after the messages reads as before. Not driven: Windows' file dialog and a drag from Explorer (a script
  made the same events).
- **Messages:** a file that isn't a demo, a CS:GO demo, a compressed file, a demo the parser stops on (the POV
  test demo of demofile-net panics `hud-history` too: `index out of range` in `onFrameDone`), and a demo without
  speeds (the 2023 demo: 0 first shots, as the native tool gives).
- **Deployed:** `npm run build` runs `build.mjs --if-missing` before Astro, so Cloudflare's build (Ubuntu 24.04,
  Go 1.27.3) builds both modules on each deploy. CI's `site` workflow builds them the same way, and its `report` job
  runs `check.mjs` on the three clips. Locally, `npm run build:report` rebuilds them after a change. The PR's
  Cloudflare preview (`ce5cf53`) served both modules as the bytes above, and the page's scripts as the local build's;
  given `hltv-navi-falcons-m1` through its file input (Playwright, Chromium 159), it drew every player as
  `report-native`'s JSON has them (42.5 s), with no request to another site. The page's own policy
  (`default-src 'self'`) allows none.
- **Not covered:** Firefox, Safari, a real phone; a build on macOS; Chromium's memory on Windows (`check.mjs`
  measures it on Linux only).

### 72. Demo report: scores, missing speeds and the duel gun

Fixed, 12 Dec 2026. Three faults in the demo report and the launcher's summary, found in a code review. Proof: the
report's JSON before and after on the 15 demos of the corpus (protocols 14174 to 14195) and G2 vs NaVi Mirage and
Ancient (14069); run data `m4\codex-review` (`run.ps1` reads the demos, `compare.py` compares).

- **Missing speeds.** The two G2 vs NaVi demos hold no usable speeds: 71 and 64 first shots fell on ticks without one
  and were dropped, and all 356 MOVING first shots read 0 u/s, so each showed "16 ms too early". The report and the
  summary now withhold scores, graphs and timings when a live player fires on a match tick without a speed, or has a
  MOVING shot but never moves. On the 15 corpus demos no player trips it.
- **Scores.** The panel's tally leaves AT LIMIT and UNKNOWN out of its totals; the report and the summary counted them
  as misses. Now they leave them out too, also when pooling `progress.csv`, whose `first_shots` keeps the raw count.
  One score in the 15 matches changed: karrigan on NaVi vs Falcons Mirage, 27/54 (50%) to 27/53 (51%), for tick
  120582 exactly at the limit. The other 149 stayed the same.
- **Duel gun.** The duel filter took the item held on the shot's tick: on the tick the shooter dies the hand is empty,
  and a quick switch shows the next item. The index now takes the gun from the shot record. 20 in-match first shots
  got their gun back; five of them, fired on the tick the shooter died, now count, for 952 duel shots by the rule of
  [finding 66](#66---visits-only-the-bad-shots-in-duels). The panel's ◁ ▷ and the kill sheet read the same index.

### 73. After a switch, the stop is timed by the gun

Fixed, 12 Dec 2026. A moving shot's timing judged each later tick by the limit of the item in hand. After a switch
that is the new item's: a Five-SeveN's for an AK's shot, or none at all for a knife, a grenade or the C4, so a player
who pulled a knife and stopped still read "no stop within 0.5 s". Now `HudShotTracker` times the stop by the gun's
limit of the tick before the shot once the player holds another item, as the shot report already did, and the
reference ([`compare_reference.py`](../tools/compare_reference.py)) takes the same rule. The CS2 and CS:GO panels,
the report, the launcher's summary and the kill sheet all share the tracker.

- **Offline, 15 corpus demos:** of 3,494 in-match MOVING and IN AIR first shots, 8 changed: 7 from "no stop within
  0.5 s" to a stop, and an AK shot from "31 ms too early" to "no stop within 0.5 s" (a Five-SeveN drawn 2 ticks
  after it). Against the reference 1 of the 8 matched before, all 8 now. All 3,206 timings the reference can read
  match it exactly; 4 have no reading. Run data `m4\codex-review` (`ref_check.py`, the report's JSON per build).
- **In game:** six segments of five matchmaking and FACEIT demos, each the round of a changed shot, spectating its
  shooter (`m4\codex-review\game`). The panel showed the new timing on all six. Every check passed: 24 of 24 shot
  timings and their texts exactly as the reference's, 104 shot verdicts, 23,249 ticks of speed.

### 74. After a death the graph lost its limit line, and a step back lost the graph

Fixed, 14 Dec 2026, on Jeff's video of that day: paused after a player's death to check their last shots, the graph
had no dashed limit line to check them against, since a dead player holds no gun.

- **Limit line:** each graph tick now keeps its item's top speed, and while the player is dead the graph keeps the
  limit and scale of the newest gun tick on it (`HudGraphLimitOf`). A knife or grenade in hand still shows none.
- **Step back:** a rebuild walking back from the seek stopped at the first dead tick in the history file, to keep to
  one life. After a death that is the first tick it reads, so ◁ TICK or any seek there left the graph empty. Dead
  ticks up to the seek now stay, as watching keeps them (speed 0, no limit); a death before the life still ends it.
  The file follower (the player's clock, alive only) still starts only on a live tick.
- **In game,** FURIA vs NaVi, Ancient, run data `m4\limit-line`: yuurih fires six AK shots, dies at 172067, and the run
  pauses at 172132. The line stays at 73 across the six shots; before, the panel paused after a death had none
  (`m4\panel-steps\game`, shot e1). Then ◁ TICK twice with the history file: before, "graph starts at tick 172129:
  nothing known before it" and an empty graph; now 1,280 ticks from the file, 14 shot markers, the shots and the line
  back. With watched ticks only, the graph came back before too.

### 75. Fullscreen Windowed below the monitor's resolution hid the panel

Fixed, 15 Dec 2026, on reports from several users after v1.17.1: the demo plays, no panel. One user's clip: 1280x960
4:3 in Fullscreen Windowed on a 1440p monitor, the panel (dragged to the left) grows 2x wide and 1.5x tall.

- **Cause:** in Fullscreen Windowed CS2's window covers the monitor and its frame (the back buffer) is stretched to it.
  ImGui took the window's size, so the panels were laid out in 2560x1440 and drawn 1:1 into a 1280x960 frame:
  whatever lay right of 1280 or below 960 was cut off. The panel's default place, its right edge at 98% of the width,
  is all past it. Exclusive Fullscreen and Windowed are not affected: window and frame are the same size.
- **Change:** the display size is the back buffer's, and mouse positions are scaled from the window to it. The panels
  are stretched like CS2's own UI. The log says "Overlay: window WxH, frame WxH" at the first frame and on a change.
- **In game,** FURIA vs NaVi, Ancient, run data `m4\offscreen-panel`, cs2-test, 1920x1080 monitor, Display Mode
  switched in CS2's video settings. v1.17.1 (`server.dll` `A1C076E0`): Fullscreen Windowed at 1920x1080 shows the
  panel; after applying 1280x960 4:3 the panel and keys panel are gone, and the cursor at window (1660, 540), where
  nothing is drawn, logs "HUD: controls out". The fix: after the same change the log reads "window 1920x1080, frame
  1280x960", the panel and keys panel show on the right, hovering the visible panel shows its controls, and a click
  on the visible ≡ logs "HUD: menu opened". Exclusive Fullscreen at 1280x960: window client 1280x960, as the frame.
- **Dragging,** a second user's clip: 1080p on a 1440p monitor, the panel runs ahead of the mouse by 1440/1080. With the
  fix, same setup at 1280x960 on 1920x1080: a drag from window (1600, 480) to (900, 300) moves the ≡ button by (-700,
  -179). Switching that dragged panel's frame from 1280x960 to 1920x1080 keeps it at the same place and size on
  screen, since place and size are fractions of the frame.
- **Panel size,** asked for by the same user, who played below native resolution to get a bigger panel: a row in the
  ≡ menu sets `csdm_overlay_scale` in 10% steps. In game, + logs "panel size 110%", then "Overlay scale set to 1.1",
  and the settings file is saved. With the menu open the panel grows round its middle, so the row moved by more than
  its height and a second click hit Latency. The menu now grows round the cursor: at 1440x1080 4:3 stretched to
  1920x1080, three clicks on + and then five on −, the mouse still between clicks, log 110, 120, 130, then 120 down to
  80%, and no toggle is pressed.

### 76. CS2 1.42.0.2 needs no change

Checked, 18 Dec 2026.

- **Question:** CS2 1.42.0.2 (16 Dec 2026, map fixes and "stability improvements") changed `client.dll`, `engine2.dll`,
  `networksystem.dll`, `tier0.dll` and the DX11 renderer, and the launcher calls it newer than it knows. Does the panel
  still read it right?
- **Proof** (`m4/cs2-1.42.0.2`, 1x, the v1.17.2 release's `server.dll` `58641529`): the plugin logs "HUD fields: all
  read", every schema offset as on 1.42.0.1. FURIA vs NaVi Nuke from 80400 passes every check without and with the
  history file (4,810 and 4,798 ticks, 82 of 82 tally shots by their record). MM_2 from 86000 passes every check
  without the history file and in 2 of 3 runs with it (1,416 ticks, 68 of 68).
- The third MM_2 run skipped tick 86015 and judged its shot by speed (67 of 68), as runs did in
  [58](#58-cs2-14197-crashed-with-the-plugin) and [68](#68-cs2-14201-needs-no-change). Everything else passed.
- **Through the launcher** (`launcher-run`, the v1.17.2 zip): Nuke plays with the panel and TrueView, the demo is read
  in 19 s and the history file lines up after the seek, clean-up complete.
- **Not checked:** a demo recorded on 1.42.0.2.
- **Change:** the launcher's checked version is 1.42.0.2.

### 77. With a knife or grenade out the graph lost its limit line

Fixed, 21 Dec 2026, on Jeff's video of that day: TeSeS takes out a smoke and his M4A4's dashed line goes, with the
M4A4's ticks still on the graph; it comes back with the M4A4.

- **Line:** as after a death ([74](#74-after-a-death-the-graph-lost-its-limit-line-and-a-step-back-lost-the-graph)),
  the graph keeps the newest gun tick's limit while a knife, grenade or other item without one is out
  (`HudGraphLimitOf`). The scale stays the item's, 250 u/s, so knife speeds aren't cut off.
- **In game,** Jeff's demo (Aurora, Dust2, 5 Dec 2026, an old demo to CS2 1.42.0.2), each build through its own
  launcher (`server.dll` `58641529` and a local build of this change, `908CF606`), following TeSeS, run data
  `m4\jeff-2026-12-21` (`compare.png`): at 45250 (incendiary), 45460 (smoke) and 45640 (knife) v1.17.2 draws no line
  and this build the M4A4's 77; at 45190 (M4A4) both draw the same. The speed curves are the same height in both.
- **His other two reports, same video,** don't reproduce through the launcher: white marks on hits, and "TrueView:
  Disabled - old demo" with `cl_demo_predict` at 1. v1.17.2 shows "TrueView: Active - old demo", the history file lines
  up (120 of 120 moving ticks), and TeSeS's hits at 45152, 45158 and 45557 are green, the shots `hud-history` flags (469
  of the demo's 2,640 shots hit an enemy; 474 gun `player_hurt` events, none without a shot). Green comes only from the
  history file, and the launcher adds `+cl_demo_predict 2` whenever it reads the demo, so in his run the demo wasn't
  read. The same run with `hud-history.exe` taken out shows both: "TrueView: Disabled - old demo", and every shot mark
  white (`no-history.png`). His second video shows CS2's console suggesting `cl_demo_predict 1`, and his launcher's log
  (v1.17.2) names the cause: "hud-history.exe is missing next to hud-launcher.exe.", shown as a warning while CS2
  started anyway. Windows Defender (signatures 1.467.110.0, cloud protection on) finds nothing in v1.17.2's files, so
  what removed it on his PC is open.
- **No demo without the read:** without TrueView, hits and steps the panel shows less than it seems to, so the launcher
  now starts the read before it installs anything and refuses the demo, saying why, when the read can't start. A read
  that fails while CS2 runs ends CS2. Through this build's launcher (`hud-launcher.exe` `FD051102`, `server.dll`
  `0987B7B1`), run data in the same folder: without `hud-history.exe` it refused in under a second, before installing
  anything, and CS2 didn't start (`run-e-missing`). With the read ended once CS2 ran, it ended CS2 within 5 s, said why,
  removed the HUD and exited with 1 (`run-f-late`). The normal run read the demo in 17 s, with "TrueView: Active - old
  demo", TeSeS's hits green and the M4A4's 77 kept with the smoke out (`run-d-normal`, `normal-d.png`).

### 78. A state read ahead gave the detector false hits

Fixed, 17 Dec 2026, found running the checks on a Linux build of the plugin (not part of this change).

- **Runs:** the Linux build, CS2 1.42.0.2, matchmaking demos, `HUD_CSV=1` at 1x, `compare_reference.py` with
  shots, rounds, hurts and user commands.

  | Demo (SHA-256) | Map, protocol | Ticks | Eligible | Hits |
  | --- | --- | --- | --- | --- |
  | `2b33859ea29f6c2d...` | Nuke, 14201 | 6365 to 25565 | 17,880 | 5 |
  | `031bfca0069d0bda...` | Mirage, 14194 | 8845 to 47245 | 31,675 | 27 |
  | `1b4e74f5fe45a160...` | Cache, 14190 | 80648 to 119048 | 21,043 | 25 |
  | `a3b281c03d328954...` | Anubis, 14194 | 80276 to 117860 | 22,761 | 21 |

- **Before:** on Nuke, hits real, cause and impact 5 of 8: the detector called ticks 9107 to 9109 hits, at the end of
  a recovery, with no damage and no drop of the reference's modifier.
- **On screen:** very likely not drawn in these runs. While the panel follows the player's clock
  ([55](#55-the-panel-on-the-players-own-clock)) it takes hits from the history file, not the detector (from the code).
  Without the file the detector's hits are drawn (not tested). The log's `is_hit` is the detector's.
- **Causes,** both from logging every frame the detector read:
  - A later frame reads a state 4 ticks ahead, already recovered to 1.0, and the recovery line is set there. A line at
    1.0 was taken to be 1.0 on earlier ticks too, so the next tick's own reading (0.982207) looked like a drop.
  - A later frame pairs the tick's state tick with a newer modifier. In the air the modifier holds, the state ahead has
    landed, and the next reading looked lower than the one before (Anubis, tick 102433).
- **Change** ([`hud_hits.cpp`](../plugin/cs2-server-plugin/hud_hits.cpp)): a reading that could still be recovering up
  to a full line isn't a hit, and a state tick keeps the lowest modifier read for it. Each has a test with the logged
  frames.
- **After:** all four segments: hits real and found 78 of 78. Frames logged on Anubis, ticks 101600 to 102700, fed to
  the detector: 6 false hits without the change, none with it, the 4 real hits in both.
- **Still failing:** one limit tick on Anubis (8,900 of 8,901), tick 115088: the log has the AWP's unscoped limit with a
  scoped speed. The pawn's scope flag showed the player's tick, 4 ahead of the speed's, and the shot that unscoped is on
  115092. The panel was following the player's clock ([55](#55-the-panel-on-the-players-own-clock)) and showed tick
  115092 (speed logged; limit from the code, not logged). The check ignores 3 ticks either side of a scope change.
  Without the history file the panel would use the logged pair (not tested). Panel and check unchanged.
- **Windows:** CS2 1.42.0.2, Nuke ticks 8500 to 9300, two runs a build: `is_hit` on 8980, 8990 and 9107 to 9109
  without the change, 8980 and 8990 with it.

### 79. Steam's ActiveUser reads 0 while signed in

Fixed, 22 Dec 2026. The camera's `auto` follows the account in Steam's `ActiveProcess\ActiveUser`. Since Steam's update of
7 Dec 2026 that reads 0 here with Steam signed in, so nobody was followed, and nothing said so.

- **Change:** at 0 the launcher takes the account `loginusers.vdf` marks as the most recent, else the one with the newest
  sign-in ([`player.cpp`](../launcher/core/player.cpp)). The scripts that start Steam for a run also take the
  "Logged On" line of its `connection_log.txt`: they waited 120 s for `ActiveUser`.

### 80. A step played on after 30 s, or went to the wrong player

Fixed, 22 Dec 2026. The panel's own step code, fed a real history file (FURIA vs NaVi, Nuke, the kill at 76287) and a
stand-in for CS2's demo player:

| Step | Before | After |
| --- | --- | --- |
| KILLER POV with a 30 s lead (`hud_killer_pov_seconds`) | Dropped at 30 s, plays on in the killer's eyes | Pauses a second after the death, goes back |
| KILLER POV, paused for 31 s on the way | The same | The same |
| ◁ DUEL ▷ at 0.1x | The same, no pause | Pauses a second after the kill |
| ◁ BAD SHOT ▷ while in the killer's eyes | The killer's eyes, at the other player's bad shot | The list's player's eyes |
| ◁ DUEL ▷ after a ◁ TICK that hadn't landed | Paused on the TICK's tick, before the fight | Pauses a second after the kill |

- **Cause:** 30 s was the limit for the whole step, not for its seek. It now ends once the lead-in is reached.

### 81. A kill's limit came from the state after the shot

Fixed, 22 Dec 2026. "Fired at … · on screen …" ([69](#69-what-the-victims-screen-showed-of-the-killer)) took the gun, mode
and scope of the shot's own tick. A scoped AWP shot unscopes on that tick, so it got the unscoped limit: 68 instead of 34.

- **Change:** the game's record of the shot gives the gun and mode, as for the shot's verdict
  ([42](#42-shots-are-judged-by-the-games-record-and-a-bursts-first-shot-must-have-recovered)); without one, the tick
  before does.
- **Against the reference** (its record's mode and `validation/weapon_speeds.json`), MM_2, FURIA vs NaVi Nuke and Cache,
  faceit3: right on 594 of 657 kills before, 657 of 657 after.
- **On 21 demos** the limit changed on 263 of 2,952 kills, and the colour on 5.

### 82. A second demo got the first demo's graph

Fixed, 22 Dec 2026. `playdemo` from a playing demo never shows the plugin a frame without a demo, so the first demo's
history file stayed lined up.

- **In game** (CS2 1.42.0.2, `m4\deep-review\cs2`): MM_1 from 78372 with its history file, then `playdemo` MM_2.

  | | Before | After |
  | --- | --- | --- |
  | MM_1's file | Stays lined up; after a seek in MM_2, 221 graph ticks come from it | Dropped at the switch; no tick from it, never lined up |
  | `spec_freeze_time 60` | Lost: the camera left the dead player at 79078 | Set again: it stayed |

- **Change:** a new demo length starts the panel over (`HudDemoWatch`). Two demos of the same length aren't told apart.
- **Settings:** the same runs started with a `csdm_settings.json` that had a typo. Before, the panel saved its defaults over
  it. Now the file is kept as `csdm_settings.json.bak`.

### 83. `quit` saved the HUD's camera setting

Fixed, 22 Dec 2026. While a demo plays the HUD sets `cl_obs_interp_enable 0`. CS2 saves it for the account and, on `quit`,
does so before the plugin can put it back. The next session then took 0 for the player's own value.

- **In game** (`quit` at tick 87600 of MM_2): CS2's `cs2_machine_convars.vcfg` went from "true" to "false". Now CS2 leaves the
  line out, and the next start reads 1 again. Closing the window still saves "true".
- **Change:** the convar isn't marked as saved while the HUD's value is in it, unless the player's own was already 0.
- **Not undone:** a 0 saved by an earlier version. `cl_obs_interp_enable 1` in the console sets it back.

### 84. The checks passed with values missing

Fixed, 22 Dec 2026. A value the log didn't have was skipped, not failed. Changing a good run's files showed it:

- **[`compare_reference.py`](../tools/compare_reference.py)** passed with half the reference's ticks cut off, with the ground
  state never read, with every verdict "unknown", and with one of two logs empty. New checks fail each: reference, ground
  read, shot known, tally known. On nine past runs all four read 100%.
- **[`check_player_clock.py`](../tools/check_player_clock.py)** had no targets and always ended with 0. It has them now, and
  `validate.ps1` runs it. A run meant to follow the player's clock that doesn't follow it fails.
- **The reference parser**, ended early, left half a file under its final name, which `validate.ps1` then took as whole
  (82 MB, killed after 5 s). It now writes `.part` files and renames them when done.
- **In game with these checks** (CS2 1.42.0.2): FURIA vs NaVi Nuke 80400:4 with its file and TrueView (4,164 of 4,823 rows on
  the player's clock) and MM_2 86000:8 pass.

### 85. The CS:GO panel kept a player it no longer showed

Fixed, 22 Dec 2026. The panel read the player only on a network update, and none comes while the demo is paused or once it
has ended.

- **In game** (NaVi vs G2, Mirage, `m4\deep-review\csgo`), before: paused at 46035 on huNter, then a camera with no player, the
  panel stayed on huNter's 22 u/s. After `disconnect` it stayed on the main menu.
- **After:** the panel goes in both. Paused at 46024, a change to jks shows jks's 24 u/s at once, not after the pause.
- **A broken `<demo>.dem.json`** ended the game as it loaded the plugin (7 s after the start). Now it's logged and the demo
  plays.

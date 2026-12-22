#!/usr/bin/env python3
"""Checks the HUD's in-game log against the reference parser (docs/validation.md).

  out\\reference\\reference.exe -demo match.dem -out match.reference.csv -shots match.shots.csv
  python -I tools/compare_reference.py match.reference.csv run1.csv [run2.csv ...] [--shots match.shots.csv]
                                       [--json summary.json]

Each row of a hud-ticks.csv log (HUD_CSV=1, tools/testbench.ps1 -Csv) is joined with the reference's row of its player
and server tick. Checks:

  speed          within 1 u/s or 1% (networked) / 3% (position deltas) on >= 99% of eligible ticks
  limit          the HUD's threshold is 0.34 of the weapon's measured max speed, within 0.01 u/s, on 100%
  threshold      above/below the threshold agrees on >= 99.5%, ignoring 1 tick either side of a crossing
  weapon         100%, ignoring 2 ticks either side of a switch
  buttons        >= 99% per bit for W/A/S/D, crouch, walk and jump where the HUD has input data; fire >= 95%
  key timing     the keys shown are from the tick of the speed shown, within 1 tick
  spikes         no tick above 400 u/s that the reference lacks within a tick
  ground         on the ground or not agrees on >= 99.9%, within a tick
  shots found    >= 99% of the reference's gun shots have a HUD shot within 2 ticks (one to one)
  shots real     >= 99% of the HUD's shots have a reference shot within 2 ticks
  shot verdict   accurate / borderline / moving / in air agrees on >= 99% of matched shots, ignoring shots 1 tick
                 from a change (borderline: within THRESHOLD_SLACK of the threshold, finding 33)
  shot timing    the shot row's ticks (how long the player had been accurate, or until they were) are within 1 tick
                 of the reference's on >= 99% of bursts whose verdict agrees
  timing text    the shot row's text is what its ticks read, on 100% of bursts ("tagged" when burst_by_hit)
  hits real      every HUD hit (is_hit) is on a drop of the reference's m_flVelocityModifier, within a tick
  hits found     every such drop on a checked tick is a HUD hit, within a tick
  hit cause      every HUD hit has the player's player_hurt 0 to 3 ticks before it, within a tick (--hurts)
  hit impact     the impact mark's tick (the hit's tick less hit_impact_back) is the tick after a player_hurt of the
                 player's, within a tick, on >= 99% (--hurts; finding 59)
  latency        the latency shown (latency_ticks) is the prediction offset of the command the reference has for the
                 tick shown, within a tick, on >= 99% (--commands, tools/reference -usercmds; finding 60)
  hit stop       an accurate burst reads "tagged" exactly when the reference's accurate stretch before it starts on
                 a drop, on 100% of bursts whose shot timing agrees
  connected      a shot's white line (shot_hits_enemy) shows exactly when the shooter's gun took health from an enemy
                 on its tick, within a tick, on >= 99% (--hurts with team columns; finding 54)
  slowed         TAGGED's modifier (shown_modifier) is the reference's within SLOWED_TOLERANCE, within a tick, on
                 >= 99% of ticks either is under SLOWED_BELOW (finding 53)
  panel text     the word and the line under it follow from the speed, limit and ground state shown, on 100%
  glide          in slow motion, each frame's speed lies between the reference's speeds of the tick before and the
                 tick shown, and the word agrees (hud-frames.csv, next to the log as <log>.frames.csv)
  filled keys    the lanes' keys for ticks the game drew no frame on agree on >= 99% (hud-undrawn.csv as
                 <log>.undrawn.csv; G13)
  round          each change of the HUD's round counter is within 2 ticks of a reference round start, and each
                 watched start has one (--rounds; G12)
  tally found    >= 99% of every player's reference shots in watched stretches are in the first-shot tally
                 (hud-shots.csv as <log>.shots.csv); tally real: >= 99% the other way (G12)
  tally verdict  agrees on >= 99%, ignoring shots 1 tick from a change; tally speed: within 1 u/s or 1%, >= 99%
  first shots    the panel's count (this round and the demo, accurate of all, "partial") is what the reference's
                 shots, verdicts and round starts give for the watched stretches, on 100% of ticks (--rounds; G12)

Logs with a shot_source column (tallies: verdict_source) judge shots by the game's record of each one
(CMsgTEFireBullets). With "fire_bullets" rows in --shots, their verdicts follow Rules V, F and P
(docs/shot-report.md), and these checks run too:

  shot source    the HUD judged by the record ("fb") exactly when the reference's record gives Rule V's term (on a
                 landing tick without Extra, either), else by speed, on >= 99% of matched shots
  fresh penalty  a burst's first shot the record calls accurate is RECOVERING or ACCURATE as Rule F says, >= 99%
  shot cause     a RECOVERING shot's cause (landing, drew, scoped) is Rule F's, its time within a tick, >= 99%
  punch          "punched" agrees with Rule P, its offset within PUNCH_TOLERANCE_DEGREES and the log's rounding, >= 99%
  punch time     on a shot both call punched, "clean in N ms" and when the punch read 0 (the panel's strip) are
                 within PUNCH_MS_TOLERANCE, >= 99%
  tally source, tally cause   the same for the tally's shots of every player

The reference is judged by 0.34 of its weapon's max speed measured from demos (--limits), never the HUD's. Weapons
without a measured speed are left out of the limit, threshold and verdict checks ("unmeasured"). Shots are checked
only with --shots, on guns; the reference's are its FireBullets records, else weapon_fire events, else
m_fLastShotTime changes.

Eligible ticks: not paused or fast-forwarding, the player alive in both for 16 ticks, 32 ticks clear of a seek. Rows
line up by the tick they show (keys_tick), the tally and the round counter by the demo tick, each with an offset found
per file; the keys at their own offset, so a shift against the speed shows as "key timing". Matches within a tick
count; "same tick only" is the strict figure. An unknown ground state (on_ground -1, G5) must read "unknown"; such
shots are counted on their own line, not in the verdict checks.

  reference      the reference has the log's ticks, >= 99%: fewer means a reference file cut short
  ground read    the log has the player's ground state, >= 99% (left out with --ground-hidden)
  shot known, tally known   no "unknown" where the log has the ground, speed and one limit around the shot, >= 99%

A check without data reads "no data". The last block adds up all files; the exit code is 0 when it passes, else 1. A
file without data fails it.
"""

import argparse
import bisect
import csv
import json
import math
import struct
import sys
from collections import Counter, defaultdict
from dataclasses import dataclass
from pathlib import Path
from typing import NamedTuple

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gen_weapon_speeds  # noqa: E402  (the game's weapon data, as the generated table holds it)

BUTTON_BITS = {
    "W": 1 << 3,
    "S": 1 << 4,
    "A": 1 << 9,
    "D": 1 << 10,
    "crouch": 1 << 2,
    "walk": 1 << 16,
    "jump": 1 << 1,
}
FIRE_BIT = 1 << 0
MOVEMENT_BITS = BUTTON_BITS["W"] | BUTTON_BITS["S"] | BUTTON_BITS["A"] | BUTTON_BITS["D"]

CHECKS = {
    "speed": 0.99,
    "limit": 1.0,
    "threshold": 0.995,
    "weapon": 1.0,
    **{f"button {name}": 0.99 for name in BUTTON_BITS},
    "button fire": 0.95,
    "ground": 0.999,
    "shots found": 0.99,
    "shots real": 0.99,
    "shot verdict": 0.99,
    "shot source": 0.99,
    "fresh penalty": 0.99,
    "shot cause": 0.99,
    "punch": 0.99,
    "punch time": 0.99,
    "shot timing": 0.99,
    "timing text": 1.0,
    "hits real": 1.0,
    "hits found": 1.0,
    "hit cause": 1.0,
    "hit impact": 0.99,
    "latency": 0.99,
    "hit stop": 1.0,
    "connected": 0.99,
    "slowed": 0.99,
    "panel text": 1.0,
    "glide": 1.0,
    "filled keys": 0.99,
    "round": 1.0,
    "tally found": 0.99,
    "tally real": 0.99,
    "tally verdict": 0.99,
    "tally source": 0.99,
    "tally cause": 0.99,
    "tally speed": 0.99,
    "first shots": 1.0,
    "reference": 0.99,
    "ground read": 0.99,
    "shot known": 0.99,
    "tally known": 0.99,
}
# What these say of a log isn't a check of the HUD's values.
COVERAGE_CHECKS = {"reference", "ground read"}
SPIKE_SPEED = 400.0
THRESHOLD_SLACK = 0.05  # findings 32, 33
ACCURACY_FRACTION = 0.34  # CS2's (finding 32)
LIMIT_TOLERANCE = 0.01
LOG_STEP = 0.001
LOG_ROUNDING = LOG_STEP / 2
SLOW_MOTION_TIMESCALE = 0.5
DEFAULT_LIMITS = Path(__file__).resolve().parent.parent / "validation" / "weapon_speeds.json"
SHOT_TOLERANCE = 2
LATE_STOP_TICKS = 32
TIMING_PENDING, KEPT_MOVING, TIMING_UNKNOWN = -1, -2, -3
TICK_INTERVAL = 1 / 64
MAX_ACCURATE_WALK = 4096
MAX_ROW_GAP = 8

MAX_OFFSET = 80
MAX_KEY_SHIFT = 16
MIN_SAMPLE = 50
JITTER = 1
MAX_SHOWN_SHIFT = 32  # kHudMaxTickJump
SETTLE_TICKS = 32
SPAWN_TELEPORT_TICKS = 16
SEEK_TICKS = 64
WATCH_GAP_TICKS = 32
LIFE_GAP_TICKS = 32
ROUND_TOLERANCE = 2
HIT_MIN_DROP = 0.001
SLOWED_BELOW = 0.995
SLOWED_TOLERANCE = 0.0002
HIT_CAUSE_TICKS = 3  # finding 37
COMMAND_HISTORY_TICKS = 64  # kHudKeysHistoryTicks
LATENCY_TOLERANCE = 0.0001  # the log's 4 decimals


FALLBACK_BURST_GAP_TICKS = 16
RECOIL_INDEX_DECAY_PER_SECOND = 4.605170185988091  # 2 ln 10
RECOVERED_PROGRESS = 1.0 - 1e-9


def float32(value):
    return struct.unpack("f", struct.pack("f", value))[0]


def load_weapon_recovery(path=gen_weapon_speeds.OUTPUT):
    weapons = {}
    for def_index, name, unscoped, scoped, _, recovery, inaccuracy, *_ in gen_weapon_speeds.read_table(path):
        stand, stand_final, crouch, crouch_final, start, end, cycle0, cycle1 = recovery

        def pair(a, b):
            return float32(a), float32(b)

        weapons[def_index] = {
            "item_def": def_index, "name": name, "max_speed": pair(unscoped, scoped), "stand": float32(stand),
            "stand_final": float32(stand_final), "crouch": float32(crouch), "crouch_final": float32(crouch_final),
            "start": start, "end": end, "cycle": pair(cycle0, cycle1), "inaccuracy_stand": pair(*inaccuracy[0]),
            "inaccuracy_crouch": pair(*inaccuracy[1]), "inaccuracy_fire": pair(*inaccuracy[2])}
    return weapons


def same_gun(a, b):
    return a is b or (a is not None and b is not None and a["item_def"] == b["item_def"])


def recovery_time(weapon, crouched, index_floor):
    """HudRecoveryTimeFor."""
    plain = weapon["crouch"] if crouched else weapon["stand"]
    final = weapon["crouch_final"] if crouched else weapon["stand_final"]
    start, end = weapon["start"], weapon["end"]
    if end <= start:
        share = 1.0 if index_floor >= end else 0.0
    else:
        share = float32(min(max((index_floor - start) / (end - start), 0.0), 1.0))
    return float32(plain + float32(float32(final - plain) * share))


def recovery_window_ticks(weapon, interval=None):
    """HudRecoveryWindowTicks."""
    if weapon is None:
        return FALLBACK_BURST_GAP_TICKS
    interval = interval or TICK_INTERVAL
    longest = max(weapon["stand"], weapon["stand_final"], weapon["crouch"], weapon["crouch_final"])
    return max(1, math.ceil(longest / interval - 1e-6))


class RecoveryClock:
    """HudRecoveryClock::Shot."""

    def __init__(self):
        self.has_shot = False
        self.last_tick = 0
        self.weapon = None
        self.mode = 0
        self.index = 0.0

    def copy(self):
        other = RecoveryClock()
        other.__dict__.update(self.__dict__)
        return other

    def shot(self, tick, weapon, mode, crouched_at, shots=1, interval=None):
        interval = interval or TICK_INTERVAL
        if self.has_shot and tick <= self.last_tick:
            self.index = float32(self.index + shots)
            return "continues"
        decay = math.exp(-RECOIL_INDEX_DECAY_PER_SECOND * interval)
        index = 0.0
        if not self.has_shot:
            start = "unknown"
        elif not same_gun(weapon, self.weapon):
            start = "starts"
        elif weapon is None:
            start = "starts" if tick - self.last_tick > FALLBACK_BURST_GAP_TICKS else "continues"
        else:
            cycle = self.weapon["cycle"][1 if self.mode == 1 else 0]
            delay = math.floor(cycle / interval + 1.0)
            gap = tick - self.last_tick
            progress, recovered, index = 0.0, False, self.index
            for g in range(1, gap + 1):
                time = recovery_time(self.weapon, crouched_at(self.last_tick + g), math.floor(index))
                progress += interval / time if time > 0 else 1.0
                if g > delay:
                    index *= decay
                if not recovered and progress >= RECOVERED_PROGRESS:
                    recovered = True
                if recovered and g > delay:
                    index *= decay ** (gap - g)
                    break
            start = "starts" if recovered else "continues"
        self.index = float32((index if same_gun(weapon, self.weapon) else 0.0) + shots)
        self.has_shot, self.last_tick, self.mode, self.weapon = True, tick, mode, weapon
        return start


def reference_burst_starts(reference, steamid, shot_ticks, weapons):
    def crouched_at(tick):
        row = reference.get(steamid, tick)
        return row is not None and row.ducking

    clock = RecoveryClock()
    out = {}
    for tick in shot_ticks:
        row = reference.get(steamid, tick - 1) or reference.get(steamid, tick)
        weapon = weapons.get(int(row.weapon_def)) if row is not None and row.weapon_def.isdigit() else None
        mode = 1 if row is not None and row.weapon_mode == "1" else 0
        nearby = {clock.copy().shot(tick + d, weapon, mode, crouched_at) for d in (-JITTER, JITTER)}
        out[tick] = (clock.shot(tick, weapon, mode, crouched_at), recovery_window_ticks(weapon), nearby)
    return out


# Rules V, F and P (docs/shot-report.md), as in hud_game_shot.h and tools/shotreport/firebullets.go.
MOVE_TERM_MIN = 0.000001
FRESH_PENALTY_SHARE = 0.1
FRESH_PENALTY_SLACK = 0.0000001
FRESH_EVENT_LOOKBACK_TICKS = 256
PUNCH_STEP_SECONDS = 0.0078125
PUNCH_STEPS_PER_TICK = 2
PUNCH_DECAY_EXPONENTIAL = 8.0
PUNCH_DECAY_LINEAR = 18.0
PUNCH_VELOCITY_DECAY = 4.5
PUNCH_CUTOFF_DEGREES = 0.03125
PUNCH_BULLET_SCALE = 2.0
PUNCH_BASE_LEAD_TICKS = 0.5  # CS2 writes a shot's recoil base half a tick after its attack time
PUNCH_MAX_STEPS = 3000
PUNCH_SOLVE_STEPS = 40
PUNCH_TICK_MS = PUNCH_STEP_SECONDS * PUNCH_STEPS_PER_TICK * 1000
FRESH_EXCESS_TOLERANCE = 1e-8
PUNCH_TOLERANCE_DEGREES = 1e-3
PUNCH_MS_TOLERANCE = 0.05


def float32_or_none(text):
    """Exact for tools/reference's float32Text."""
    return float32(float(text)) if text not in ("", None) else None


class FireBullets:
    """A "fire_bullets" row of tools/reference -shots (fbColumns)."""

    __slots__ = ("tick", "item_def", "fb_mode", "inaccuracy", "spread", "recoil_index", "has_extra", "move", "air",
                 "penalty_before", "on_ground_before", "on_ground_after", "ducking_before", "ducking_after",
                 "weapon_mode_before", "recoil_index_before", "punch_before", "punch_base_before", "punch_after",
                 "punch_base_after", "attack", "died", "pawn", "deaths")

    def __init__(self, r):
        def flag(name):
            return None if r.get(name, "") == "" else r[name] == "1"

        def angle(prefix):
            parts = [float32_or_none(r.get(f"{prefix}_{c}", "")) for c in ("pitch", "yaw", "roll")]
            return None if None in parts else tuple(parts)

        def half_ticks(name):
            return int(r[name]) / PUNCH_STEPS_PER_TICK if r.get(name, "") != "" else None

        self.tick = int(r["tick"])
        self.item_def = int(r["item_def"])
        self.fb_mode = int(r["fb_mode"] or 0)
        self.inaccuracy = float32_or_none(r["inaccuracy"])
        self.spread = float32_or_none(r["spread"])
        self.recoil_index = float32_or_none(r["recoil_index"])
        self.has_extra = r["has_extra"] == "1"
        self.move = float32_or_none(r["inaccuracy_move"])
        self.air = float32_or_none(r["inaccuracy_air"])
        self.penalty_before = float32_or_none(r["penalty_before"])
        self.on_ground_before, self.on_ground_after = flag("on_ground_before"), flag("on_ground_after")
        self.ducking_before, self.ducking_after = flag("ducking_before"), flag("ducking_after")
        self.weapon_mode_before = r["weapon_mode_before"]
        self.recoil_index_before = float32_or_none(r.get("recoil_index_before", ""))
        self.punch_before, self.punch_base_before = angle("punch_before"), half_ticks("punch_base_tick_before")
        self.punch_after, self.punch_base_after = angle("punch_after"), half_ticks("punch_base_tick_after")
        base, interp = r["predictable_base_tick_after"], float32_or_none(r["predictable_interp_after"])
        self.attack = (int(base) / PUNCH_STEPS_PER_TICK + interp - PUNCH_BASE_LEAD_TICKS
                       if base not in ("", "0") and interp is not None else None)
        self.died = r["died"] == "1"
        self.pawn = int(r["pawn"]) if r.get("pawn") else None
        self.deaths = int(r["deaths"]) if r.get("deaths") else None
        if self.died:
            # CS2 clears a dead pawn's flags on the tick it dies.
            self.on_ground_after, self.ducking_after = self.on_ground_before, self.ducking_before


def load_fire_bullets(path, steamids):
    shots = defaultdict(list)
    with open(path, newline="", encoding="utf-8") as handle:
        for r in csv.DictReader(handle):
            if r["source"] == "fire_bullets" and r["steamid"] in steamids:
                shots[r["steamid"]].append(FireBullets(r))
    for list_ in shots.values():
        list_.sort(key=lambda s: s.tick)
    return dict(shots)


ELITE_ITEM_DEF = 2  # Dual Berettas: m_weaponMode is the firing hand


def mode_index(weapon, item_def, weapon_mode, scoped):
    """SelectHudWeaponModeIndex."""
    if item_def == ELITE_ITEM_DEF:
        return 0
    if weapon_mode == "1":
        return 1
    if scoped and weapon is not None and weapon["max_speed"][1] != weapon["max_speed"][0]:
        return 1
    return 0


def record_mode_index(item_def, fb_mode):
    return 1 if fb_mode == 1 and item_def != ELITE_ITEM_DEF else 0


def base_inaccuracy(weapon, crouched, k):
    return weapon["inaccuracy_crouch" if crouched else "inaccuracy_stand"][k]


def movement_term(shot, weapon, k, interval=TICK_INTERVAL):
    """Rule V."""
    if shot.on_ground_after is None:
        return None, shot.penalty_before
    if not shot.on_ground_after:
        if shot.has_extra and shot.move is not None and shot.air is not None:
            return "in_air", shot.inaccuracy - shot.move - shot.air
        return "in_air", shot.penalty_before
    if shot.has_extra and shot.move is not None and shot.air is not None:
        term = shot.move
        used = shot.inaccuracy - shot.move - shot.air
    elif shot.on_ground_before is not True or shot.penalty_before is None:
        return None, shot.penalty_before  # CS2's landing penalty hides the term
    else:
        term = shot.inaccuracy - shot.penalty_before
        used = shot.penalty_before
        if term < 0:
            # CS2 ran the shot tick's recovery before the shot.
            index = shot.recoil_index_before if shot.recoil_index_before is not None else shot.recoil_index
            if weapon is None or index is None:
                return None, shot.penalty_before
            base = base_inaccuracy(weapon, shot.ducking_after, k)
            time = recovery_time(weapon, shot.ducking_after, math.floor(index))
            if time > 0:
                used = base + (shot.penalty_before - base) * 10 ** (-interval / time)
                term = shot.inaccuracy - used
    return ("moving" if term > MOVE_TERM_MIN else "accurate"), used


def punch_step(angle, velocity):
    h = PUNCH_STEP_SECONDS
    e = math.exp(-PUNCH_DECAY_EXPONENTIAL * h)
    angle = [a * e for a in angle]
    length = math.sqrt(sum(a * a for a in angle))
    linear = PUNCH_DECAY_LINEAR * h
    angle = [a * (1 - linear / length) for a in angle] if length > linear else [0.0, 0.0, 0.0]
    decay = math.exp(-PUNCH_VELOCITY_DECAY * h)
    moved = [v * decay for v in velocity]
    return [a + h / 2 * (v + w) for a, v, w in zip(angle, velocity, moved)], moved


def punch_at(angle, steps, velocity=(0.0, 0.0, 0.0)):
    if not steps <= PUNCH_MAX_STEPS:
        return [0.0, 0.0, 0.0]
    steps = max(0.0, steps)
    whole = math.floor(steps)
    a, v = list(angle), list(velocity)
    for _ in range(whole):
        if not any(a) and not any(v):
            break
        a, v = punch_step(a, v)
    b, _ = punch_step(a, v)
    r = steps - whole
    p = [x * (1 - r) + y * r for x, y in zip(a, b)]
    return [0.0, 0.0, 0.0] if math.sqrt(sum(x * x for x in p)) < PUNCH_CUTOFF_DEGREES else p


def hit_punch_offset(angle, base_time, attack):
    if angle is None or base_time is None or attack is None:
        return None
    if not any(angle):
        return 0.0
    p = punch_at(angle, PUNCH_STEPS_PER_TICK * (attack - base_time))
    return PUNCH_BULLET_SCALE * math.hypot(p[0], p[1])


class PunchMark(NamedTuple):
    offset: float
    cone: float
    punched: bool


def punch_mark(shot):
    """Rule P."""
    offset = hit_punch_offset(shot.punch_before, shot.punch_base_before, shot.attack)
    hit_on_the_tick = shot.punch_after != shot.punch_before or shot.punch_base_after != shot.punch_base_before
    if offset is not None and hit_on_the_tick:
        other = hit_punch_offset(shot.punch_after, shot.punch_base_after, shot.attack)
        offset = offset if other is None else min(offset, other)
    if offset is None or shot.inaccuracy is None or shot.spread is None:
        return None
    cone = math.degrees(math.atan(shot.inaccuracy + shot.spread))
    return PunchMark(offset, cone, offset > 0 and offset > cone)


def hit_punch_ticks_until(angle, degrees):
    """Halving works: the offset only shrinks (finding 44)."""
    def offset(ticks):
        p = punch_at(angle, PUNCH_STEPS_PER_TICK * ticks)
        return PUNCH_BULLET_SCALE * math.hypot(p[0], p[1])
    lo, hi = 0.0, PUNCH_MAX_STEPS / PUNCH_STEPS_PER_TICK
    if offset(lo) <= degrees:
        return 0.0
    for _ in range(PUNCH_SOLVE_STEPS):
        mid = 0.5 * (lo + hi)
        if offset(mid) <= degrees:
            hi = mid
        else:
            lo = mid
    return hi


def punch_times(shot):
    mark = punch_mark(shot)
    if mark is None or not mark.punched:
        return None
    states = [(shot.punch_before, shot.punch_base_before)]
    if shot.punch_after != shot.punch_before or shot.punch_base_after != shot.punch_base_before:
        states.append((shot.punch_after, shot.punch_base_after))
    known = [(hit_punch_offset(a, b, shot.attack), a, b) for a, b in states]
    _, angle, base = min((s for s in known if s[0] is not None), key=lambda s: s[0])
    return shot.attack - base, hit_punch_ticks_until(angle, mark.cone), hit_punch_ticks_until(angle, 0.0)


class FreshOutcome(NamedTuple):
    verdict: str
    cause: str | None
    ticks_before: int | None


@dataclass(slots=True)
class ShotJudgement:
    shot: FireBullets
    verdicts: set[str]
    term: set[str]
    exact: bool
    starts: set[bool]
    fresh: set[FreshOutcome] | None
    mark: PunchMark | None


class GameRules:
    def __init__(self, reference, fire_bullets, limits, weapons=None, interval=TICK_INTERVAL):
        self.reference, self.limits, self.interval = reference, limits, interval
        self.weapons = load_weapon_recovery() if weapons is None else weapons
        self.has_records = any(fire_bullets.values())
        self.judged = {}
        for steamid, shots in fire_bullets.items():
            self._judge_player(steamid, shots)

    def at(self, steamid, tick):
        return self.judged.get((steamid, tick))

    def verdicts(self, steamid, tick):
        judged = self.at(steamid, tick)
        if judged is not None:
            return judged.verdicts
        speed = reference_verdicts(self.reference, steamid, tick, self.limits)
        if speed is None:
            return None
        return speed | {"recovering"} if "accurate" in speed else speed

    def _row(self, steamid, tick):
        """The parser skips ticks (finding 11)."""
        for t in range(tick, tick - MAX_ROW_GAP - 1, -1):
            row = self.reference.get(steamid, t)
            if row is not None:
                return row
        return None

    def _same_life(self, steamid, earlier, later):
        """As the HUD has it (finding 45)."""
        if earlier.died:
            return False
        if earlier.pawn is not None and later.pawn is not None and earlier.pawn != later.pawn:
            return False
        if earlier.deaths is not None and later.deaths is not None and later.deaths > earlier.deaths:
            return False
        span = self.reference.span(steamid)
        if span is None:
            return True
        start = earlier.tick - LIFE_GAP_TICKS - 1
        seen = None if start < span[0] else start
        for t in range(start + 1, later.tick + 1):
            row = self.reference.get(steamid, t)
            if row is None or (t <= earlier.tick and not row.alive):
                continue
            if not row.alive and t < later.tick:
                return False
            if seen is not None and t - seen > LIFE_GAP_TICKS:
                return False
            seen = t
        return seen is None or later.tick - seen <= LIFE_GAP_TICKS or later.tick > span[1]

    def _judge_player(self, steamid, shots):
        clock = RecoveryClock()
        previous = None
        for shot in shots:
            weapon = self.weapons.get(shot.item_def)
            # The record's mode (finding 49).
            k = record_mode_index(shot.item_def, shot.fb_mode)
            same = clock.has_shot and weapon is not None and same_gun(clock.weapon, weapon)
            if same and not self._same_life(steamid, previous[0], shot):
                same = False
            before = previous if same else None
            missing = []

            def crouched_at(t):
                row = self._row(steamid, t)
                if row is None:
                    missing.append(t)
                    return False
                return row.ducking

            mode = 1 if shot.weapon_mode_before == "1" else 0
            may_not_have_recovered = (clock.has_shot and
                                      shot.tick - clock.last_tick <= recovery_window_ticks(clock.weapon) + JITTER + 1)
            nearby = {clock.copy().shot(shot.tick + d, weapon, mode, crouched_at) for d in (-JITTER, JITTER)}
            start = clock.shot(shot.tick, weapon, mode, crouched_at)
            starts = {start != "continues"} | {n != "continues" for n in nearby}
            if missing and may_not_have_recovered:
                starts = {True, False}

            term, used = movement_term(shot, weapon, k, self.interval)
            exact = term is not None
            if exact:
                verdicts = {term}
            else:
                # CS2 clears a dead shooter's state.
                limit = record_limit(self.limits, shot.item_def, k)
                verdicts = reference_verdicts(self.reference, steamid, shot.tick - shot.died, self.limits, limit) or \
                    {"accurate", "borderline", "moving", "in_air"}
            term_verdicts = set(verdicts)
            fresh = None
            if "accurate" in verdicts and True in starts:
                fresh = self._fresh(steamid, shot, weapon, used, before)
                outcomes = {"accurate", "recovering"} if fresh is None else {f.verdict for f in fresh}
                if False in starts:
                    outcomes.add("accurate")
                verdicts = (verdicts - {"accurate"}) | outcomes
            self.judged.setdefault((steamid, shot.tick), ShotJudgement(shot, verdicts, term_verdicts, exact, starts,
                                                                        fresh, punch_mark(shot)))
            previous = (shot, used)

    def _fresh(self, steamid, shot, weapon, used, before):
        """Rule F."""
        if weapon is None or used is None:
            return None
        k = record_mode_index(shot.item_def, shot.fb_mode)
        excess = used - weapon["inaccuracy_stand"][k]
        if before is not None:
            before_shot, before_used = before
            if before_used is None:
                return None
            k_before = record_mode_index(before_shot.item_def, before_shot.fb_mode)
            added = before_used + weapon["inaccuracy_fire"][k_before] - weapon["inaccuracy_stand"][k_before]
            before = before_shot
        else:
            added = weapon["inaccuracy_fire"][k]
        line = FRESH_PENALTY_SHARE * added + FRESH_PENALTY_SLACK
        outcomes = set()
        if excess <= line + FRESH_EXCESS_TOLERANCE:
            outcomes.add(FreshOutcome("accurate", None, None))
        if excess <= line - FRESH_EXCESS_TOLERANCE:
            return outcomes
        event = self._latest_event(steamid, shot, k, before)
        if event is None:
            outcomes.add(FreshOutcome("accurate", None, None))
        else:
            tick, cause = event
            outcomes.add(FreshOutcome("recovering", cause, shot.tick - tick))
        return outcomes

    def _latest_event(self, steamid, shot, k, before):
        first = shot.tick - FRESH_EVENT_LOOKBACK_TICKS
        if before is not None:
            first = max(first, before.tick + 1)
        seen = shot.tick
        for t in range(shot.tick - 1, first - 1, -1):
            row = self.reference.get(steamid, t)
            if row is None:
                continue
            if not row.alive or seen - t > LIFE_GAP_TICKS:
                first = t + 1
                break
            seen = t
        weapon = self.weapons.get(shot.item_def)

        def state(t):
            if t == shot.tick:
                return bool(shot.on_ground_after), shot.item_def, k
            row = self.reference.get(steamid, t)
            if row is None or row.airborne is None or not row.alive:
                return None
            if not row.weapon_def.isdigit() or int(row.weapon_def) <= 0:
                return not row.airborne, None, None
            item = int(row.weapon_def)
            return not row.airborne, item, mode_index(weapon, item, row.weapon_mode, row.scoped)

        now = state(shot.tick)
        for g in range(shot.tick, first - 1, -1):
            previous = state(g - 1)
            if now is not None and previous is not None:
                ground, item, mode = now
                ground_before, item_before, mode_before = previous
                held = item is not None and item_before is not None
                if held and item == shot.item_def and item_before != shot.item_def:
                    return g, "drew"
                if held and item == shot.item_def and mode != mode_before:
                    return g, "scoped"
                if ground and not ground_before:
                    return g, "landing"
            now = previous
        return None


class Reference:
    def __init__(self, rows):
        self.rows = rows
        self._spans = None

    @classmethod
    def load(cls, path, wanted):
        rows = {}
        with open(path, newline="", encoding="utf-8") as handle:
            reader = csv.reader(handle)
            column = {name: i for i, name in enumerate(next(reader))}
            c_tick, c_steamid = column["tick"], column["steamid"]
            for f in reader:
                span = wanted.get(f[c_steamid])
                if span is None:
                    continue
                tick = int(f[c_tick])
                if span[0] <= tick <= span[1]:
                    rows[(f[c_steamid], tick)] = ReferenceRow(f, column)
        return cls(rows)

    def get(self, steamid, tick):
        return self.rows.get((steamid, tick))

    def span(self, steamid):
        if self._spans is None:
            self._spans = {}
            for s, tick in self.rows:
                low, high = self._spans.get(s, (tick, tick))
                self._spans[s] = (min(low, tick), max(high, tick))
        return self._spans.get(steamid)


class ReferenceRow:
    __slots__ = ("alive", "speed", "weapon_def", "weapon_mode", "buttons", "scoped", "airborne", "freezetime",
                 "modifier", "ducking")

    def __init__(self, f, column):
        self.alive = f[column["alive"]] == "1"
        self.speed = float(f[column["speed"]])
        self.weapon_def = f[column["weapon_def"]]
        self.weapon_mode = f[column["weapon_mode"]]
        self.buttons = int(f[column["buttons"]])
        self.scoped = f[column["is_scoped"]] == "1"
        self.airborne = f[column["airborne"]] == "1" if "airborne" in column else None
        self.freezetime = f[column["freezetime"]] == "1" if "freezetime" in column else None
        value = f[column["velocity_modifier"]] if "velocity_modifier" in column else ""
        self.modifier = float(value) if value else None
        # FL_DUCKING: the gun recovers at its crouched rate.
        self.ducking = f[column["ducking"]] == "1" if "ducking" in column else False


def load_limits(path):
    data = json.loads(Path(path).read_text(encoding="utf-8"))
    return {
        (str(g["weapon_def"]), g["weapon_mode"], bool(g["scoped"])): ACCURACY_FRACTION * g["max_speed"]
        for g in data["weapons"] if g["max_speed"] is not None
    }


def reference_limit(ref, limits):
    return None if ref is None else limits.get((ref.weapon_def, ref.weapon_mode, ref.scoped))


def reference_shot_limit(reference, steamid, tick, limits):
    """The tick before's: CS2 drops a sniper's scope on the tick it fires (HudShotLimit, finding 17)."""
    return reference_limit(reference.get(steamid, tick - 1), limits)


def record_limit(limits, item_def, k):
    groups = {scoped: v for (d, m, scoped), v in limits.items() if d == str(item_def) and m == str(k)}
    return groups.get(k == 1, next(iter(groups.values()), None))


def reference_shot_verdict(reference, steamid, tick, limits, limit=None):
    ref = reference.get(steamid, tick)
    if limit is None:
        limit = reference_shot_limit(reference, steamid, tick, limits)
    if ref is None or ref.airborne is None or limit is None:
        return None
    return reference_verdict(ref, limit)


def slowed_text(modifier):
    """HudFormatSlowed."""
    if modifier is None or not modifier >= 0:
        return ""
    percent = math.floor(modifier * 100.0 + 0.5)
    return f"slowed to {percent}%" if percent < 100 else ""


def reference_hit(reference, steamid, tick):
    """A hit, as in hud_hits.h."""
    now, before = reference.get(steamid, tick), reference.get(steamid, tick - 1)
    if now is None or before is None or now.modifier is None or before.modifier is None:
        return None
    return now.alive and before.alive and now.modifier < before.modifier - HIT_MIN_DROP


def load_hurts(path, wanted):
    hurts = defaultdict(list)
    with open(path, newline="", encoding="utf-8") as handle:
        for r in csv.DictReader(handle):
            span = wanted.get(r["steamid"])
            tick = int(r["tick"])
            if span is not None and span[0] <= tick <= span[1]:
                hurts[r["steamid"]].append(tick)
    return {steamid: sorted(ticks) for steamid, ticks in hurts.items()}


def load_commands(path, steamids):
    """Each player's (server_tick_executed, prediction offset in ticks or None), by tick."""
    commands = defaultdict(dict)
    with open(path, newline="", encoding="utf-8") as handle:
        for r in csv.DictReader(handle):
            if r["steamid"] in steamids:
                offset = r.get("prediction_offset_x256", "")
                commands[r["steamid"]][int(r["server_tick_executed"])] = int(offset) / 256 if offset else None
    return {steamid: sorted(by_tick.items()) for steamid, by_tick in commands.items()}


def command_latency(commands, tick):
    """As HudLatencyAt: of the newest command run on or before the tick, within 64 ticks; None when it has none."""
    at = bisect.bisect_right(commands, (tick, float("inf"))) - 1
    if at < 0 or tick - commands[at][0] >= COMMAND_HISTORY_TICKS:
        return None
    return commands[at][1] or None


def load_attacks(path, wanted):
    attacks = defaultdict(list)
    with open(path, newline="", encoding="utf-8") as handle:
        reader = csv.DictReader(handle)
        if not {"team", "attacker_team", "gun"} <= set(reader.fieldnames or []):
            return None
        for r in reader:
            span = wanted.get(r["attacker"])
            tick = int(r["tick"])
            if span is None or not span[0] <= tick <= span[1] or r["gun"] != "1" or r["attacker"] == r["steamid"]:
                continue
            if r["team"] != r["attacker_team"] and int(r["health_damage"] or 0) > 0:
                attacks[r["attacker"]].append(tick)
    return {steamid: sorted(ticks) for steamid, ticks in attacks.items()}


def load_shots(path, wanted):
    """Leaves out dry clicks: no bullet (finding 15)."""
    by_source = defaultdict(lambda: defaultdict(list))
    with open(path, newline="", encoding="utf-8") as handle:
        for r in csv.DictReader(handle):
            if r.get("dry") == "1":
                continue
            span = wanted.get(r["steamid"])
            tick = int(r["tick"])
            if span is not None and span[0] <= tick <= span[1]:
                by_source[r["source"]][r["steamid"]].append(tick)
    source = next((s for s in ("fire_bullets", "game_event") if by_source.get(s)), "last_shot_time")
    return {steamid: sorted(ticks) for steamid, ticks in by_source[source].items()}, source


class Tally:
    def __init__(self):
        self.total = 0
        self.ok = 0
        self.strict = 0

    def add(self, ok, strict):
        self.total += 1
        self.ok += ok
        self.strict += strict

    def merge(self, other):
        self.total += other.total
        self.ok += other.ok
        self.strict += other.strict

    def share(self):
        return self.ok / self.total if self.total else None

    def strict_share(self):
        return self.strict / self.total if self.total else None


MAX_EXAMPLES = 10


def note(mismatches, check, text):
    if len(mismatches[check]) < MAX_EXAMPLES:
        mismatches[check].append(text)


def number(value):
    try:
        return float(value)
    except (TypeError, ValueError):
        return None


def judges_by_record(rows):
    return bool(rows) and "shot_source" in rows[0]


def read_log(path, rename=None):
    with open(path, newline="", encoding="utf-8") as handle:
        reader = csv.reader(handle)
        header = [(rename or {}).get(name, name) for name in next(reader, [])]
        rows, left_out = [], 0
        for f in reader:
            if len(f) == len(header):
                rows.append(dict(zip(header, f)))
            elif f:
                left_out += 1
    return rows, left_out


def load_game(path):
    rows, left_out = read_log(path)
    for r in rows:
        r["tick"] = int(r["demo_tick"])
    add_shown_ticks(rows)
    return rows, left_out


def add_shown_ticks(rows):
    def keys_tick(r):
        value = r.get("keys_tick", "")
        return int(value) if value not in ("", "-1") else None

    leads = Counter(keys_tick(r) - r["tick"] for r in rows
                    if keys_tick(r) is not None and r["paused"] == "0" and r["skipping"] == "0")
    lead = leads.most_common(1)[0][0] if leads else None
    for r in rows:
        k = keys_tick(r)
        shift = 0 if lead is None or k is None else k - r["tick"] - lead
        r["shift"] = shift if abs(shift) <= MAX_SHOWN_SHIFT else 0
        r["shown"] = r["tick"] + r["shift"]
        r["keys_lead"] = lead


def shown_lead(rows):
    return rows[0]["keys_lead"] if rows else None


def shown_shifts(rows):
    return Counter(r["shift"] for r in rows if r["paused"] == "0" and r["skipping"] == "0")


def load_frames(path):
    return read_log(path)


def mark_settled(rows):
    last_seek = None
    previous = None
    for r in rows:
        tick = r["tick"]
        if previous is None or tick < previous or tick - previous > SEEK_TICKS or r["skipping"] == "1":
            last_seek = tick
        previous = tick
        r["settled"] = last_seek is None or tick - last_seek > SETTLE_TICKS


def speed_tolerance(reference_speed, source):
    share = 0.03 if source == "delta" else 0.01
    return max(1.0, share * reference_speed)


def speed_matches(game_speed, source, reference_rows):
    return any(
        ref is not None and abs(game_speed - ref.speed) <= speed_tolerance(ref.speed, source) for ref in reference_rows
    )


def find_offset(rows, reference):
    sample = [
        r for r in rows
        if r["speed_source"] == "networked" and r["paused"] == "0" and r["skipping"] == "0" and float(r["speed"]) > 1
    ]
    if len(sample) < MIN_SAMPLE:
        return None, 0.0
    sample = sample[:: max(1, len(sample) // 1500)]
    best = (None, 0)
    for offset in range(-MAX_OFFSET, MAX_OFFSET + 1):
        hits = 0
        for r in sample:
            ref = reference.get(r["steamid"], r["shown"] + offset)
            if ref is not None and speed_matches(float(r["speed"]), "networked", [ref]):
                hits += 1
        if hits > best[1]:
            best = (offset, hits)
    return best[0], best[1] / len(sample)


def find_key_offset(rows, reference, speed_offset):
    sample = [
        r for r in rows
        if r["paused"] == "0" and r["skipping"] == "0" and r["settled"] and r.get("buttons_valid", "1") == "1"
        and int(r["buttons"]) & MOVEMENT_BITS
    ]
    if len(sample) < MIN_SAMPLE:
        return None
    sample = sample[:: max(1, len(sample) // 3000)]
    best = (None, None)
    for offset in range(speed_offset - MAX_KEY_SHIFT, speed_offset + MAX_KEY_SHIFT + 1):
        differing = 0
        for r in sample:
            ref = reference.get(r["steamid"], r["shown"] + offset)
            if ref is not None:
                differing += bin((int(r["buttons"]) ^ ref.buttons) & MOVEMENT_BITS).count("1")
        if best[1] is None or differing < best[1]:
            best = (offset, differing)
    return best[0]


def window(reference, steamid, tick, radius):
    return [reference.get(steamid, tick + d) for d in range(-radius, radius + 1)]


def speed_accuracy(speed, threshold):
    """HudSpeedAccuracyFor (hud_weapon.h)."""
    if speed > threshold + THRESHOLD_SLACK:
        return "moving"
    return "borderline" if speed >= threshold - THRESHOLD_SLACK else "accurate"


def near_band_edge(speed, threshold, tolerance):
    return any(abs(speed - (threshold + d)) <= tolerance for d in (-THRESHOLD_SLACK, THRESHOLD_SLACK))


def reference_verdict(ref, threshold):
    if ref.airborne:
        return "in_air"
    return speed_accuracy(ref.speed, threshold)


def is_reference_accurate(ref, limits):
    if ref is None or ref.airborne is None:
        return None
    limit = reference_limit(ref, limits)
    if limit is None:
        return None
    return not ref.airborne and speed_accuracy(ref.speed, limit) == "accurate"


def held_item(ref):
    """HudRecoveryInput::heldItemDef: none while dead or empty-handed."""
    return None if ref is None or not ref.alive or ref.weapon_def in ("", "0") else ref.weapon_def


def reference_timing(reference, steamid, tick, verdict, limits):
    """The shot row's ticks, by hud_shots.cpp's rules."""
    if verdict == "accurate":
        t = tick
        while tick - t < MAX_ACCURATE_WALK:
            state = is_reference_accurate(reference.get(steamid, t - 1), limits)
            if state is None:
                return None
            if not state:
                return tick - t
            t -= 1
        return None
    # Once the player holds another item, the stop is timed by the gun's limit of the tick before (HudShotTracker).
    before = reference.get(steamid, tick - 1)
    gun = held_item(before) or held_item(reference.get(steamid, tick))
    gun_limit = reference_limit(before, limits)
    for u in range(tick + 1, tick + LATE_STOP_TICKS + 1):
        ref = reference.get(steamid, u)
        held = held_item(ref)
        if gun and held and held != gun:
            state = None if ref.airborne is None or gun_limit is None else (
                not ref.airborne and speed_accuracy(ref.speed, gun_limit) == "accurate")
        else:
            state = is_reference_accurate(ref, limits)
        if state is None:
            return None
        if state:
            return u - tick
    return KEPT_MOVING


CAUSE_VERBS = {"landing": "landed", "drew": "drew", "scoped": "scoped"}


def timing_text(verdict, ticks, interval=TICK_INTERVAL, tagged=False, cause=None):
    """HudFormatShotTiming. tagged: HudBurst::isStopFromHit."""
    def milliseconds(t):
        return math.floor(t * interval * 1000 + 0.5)

    if verdict in ("accurate", "recovering"):
        how = CAUSE_VERBS.get(cause, "") if verdict == "recovering" else "tagged" if tagged else "stopped"
        if not how:
            return ""
        if ticks < 0:
            return ""
        if ticks == 0:
            return f"{how} just before"
        if milliseconds(ticks) >= 1000:
            return f"{how} {ticks * interval:.1f} s before"
        return f"{how} {milliseconds(ticks)} ms before"
    if verdict in ("unknown", "borderline"):
        return ""
    if ticks == KEPT_MOVING:
        return "no stop within 0.5 s"
    return f"{milliseconds(ticks)} ms too early" if ticks > 0 else ""


def shown_units(value):
    """HudShownUnits."""
    return math.floor(value + 0.5)


def near_rounding(value, rounding=LOG_ROUNDING):
    return abs((value + 0.5) - round(value + 0.5)) <= rounding


def ground_state(value):
    return None if value in ("-1", "") else value != "0"


def expected_panel_text(shows_threshold, on_ground, speed, threshold):
    """HudLiveStateFor and HudFormatLimitDistance."""
    if not shows_threshold:
        return "no_limit", "no accuracy limit"
    if on_ground is None:
        return "unknown", "can't tell if in the air"
    if not on_ground:
        return "in_air", "no accuracy in the air"
    accuracy = speed_accuracy(speed, threshold)
    if accuracy == "accurate":
        under = shown_units(threshold) - shown_units(speed)
        return "accurate", f"{under} under limit" if under >= 1 else "just under limit"
    if accuracy == "borderline":
        return "borderline", "may be inaccurate"
    over = shown_units(speed) - shown_units(threshold)
    return "moving", f"{over} over limit" if over >= 1 else "just over limit"


def panel_text_matches(word, line, shows_threshold, on_ground, speed, threshold):
    expected = expected_panel_text(shows_threshold, on_ground, speed, threshold)
    if (word, line) == expected:
        return True, *expected
    if near_rounding(speed) or near_band_edge(speed, threshold, LOG_ROUNDING):
        for nudge in (-LOG_STEP, LOG_STEP):
            if (word, line) == expected_panel_text(shows_threshold, on_ground, speed + nudge, threshold):
                return True, *expected
    return False, *expected


def compare_timing(rows, reference, offset, shots, limits, tallies, mismatches, rules=None):
    logs_hit_stops = bool(rows) and "burst_by_hit" in rows[0]
    bursts = {}
    for r in rows:
        if r["burst_tick"] in ("", "-1"):
            continue
        key = (r["steamid"], int(r["burst_tick"]))
        if key not in bursts:
            bursts[key] = {"counted": r["paused"] == "0" and r["skipping"] == "0" and r["settled"],
                           "shift": r.get("shift", 0)}
        bursts[key].update(verdict=r["burst_verdict"], ticks=int(r["timing_ticks"]), text=r["timing_text"],
                           by_hit=r.get("burst_by_hit") == "1")

    for (steamid, demo_tick), b in sorted(bursts.items()):
        if not b["counted"]:
            continue
        verdict, ticks = b["verdict"], b["ticks"]
        if verdict == "recovering":
            compare_recovering_timing(steamid, demo_tick, b, rules, shots, offset, tallies, mismatches)
            continue
        pending = verdict != "accurate" and ticks == TIMING_PENDING
        if not pending:
            expected = timing_text(verdict, ticks, tagged=b["by_hit"])
            ok = b["text"] == expected
            tallies["timing text"].add(ok, ok)
            if not ok:
                note(mismatches, "timing text", f"demo tick {demo_tick}: '{b['text']}' for {verdict} {ticks} ticks, "
                                                f"expected '{expected}'")
        if pending or (verdict == "accurate" and ticks < 0) or verdict == "unknown" or ticks == TIMING_UNKNOWN \
                or shots is None:
            continue

        tick = demo_tick + b["shift"] + offset
        candidates = [t for t in shots.get(steamid, []) if abs(t - tick) <= SHOT_TOLERANCE]
        if not candidates:
            continue
        ref_tick = min(candidates, key=lambda t: (abs(t - tick), t))
        if rules is not None:
            verdicts = rules.verdicts(steamid, ref_tick)
            ref_verdict = next(iter(verdicts)) if verdicts is not None and len(verdicts) == 1 else None
        else:
            ref_verdict = reference_shot_verdict(reference, steamid, ref_tick, limits)
        if ref_verdict is None:
            continue
        if ref_verdict != verdict:
            continue
        expected = reference_timing(reference, steamid, ref_tick, verdict, limits)
        if expected is None:
            continue
        if KEPT_MOVING in (ticks, expected):
            other = expected if ticks == KEPT_MOVING else ticks
            strict = ticks == expected
            ok = strict or other >= LATE_STOP_TICKS - JITTER + 1
        else:
            strict = ticks == expected
            ok = abs(ticks - expected) <= JITTER
        tallies["shot timing"].add(ok, strict)
        if not ok:
            note(mismatches, "shot timing", f"server tick {tick}: HUD {verdict} {ticks} ticks ('{b['text']}'), "
                                            f"reference {expected} (its shot on {ref_tick})")
        if ok and verdict == "accurate" and expected >= 0 and logs_hit_stops:
            ref_by_hit = reference_hit(reference, steamid, ref_tick - expected)
            if ref_by_hit is not None:
                same = b["by_hit"] == ref_by_hit
                tallies["hit stop"].add(same, same)
                if not same:
                    starts = "starts" if ref_by_hit else "does not start"
                    note(mismatches, "hit stop", f"server tick {tick}: HUD '{b['text']}', reference stretch from "
                                                 f"{ref_tick - expected} {starts} on a hit")


def compare_recovering_timing(steamid, demo_tick, burst, rules, shots, offset, tallies, mismatches):
    ticks, text = burst["ticks"], burst["text"]
    if ticks < 0 and text == "":
        return
    cause = next((c for c, verb in CAUSE_VERBS.items() if text.split(" ")[0] == verb), None)
    expected = timing_text("recovering", ticks, cause=cause) if cause is not None and ticks >= 0 else None
    ok = expected is not None and text == expected
    tallies["timing text"].add(ok, ok)
    if not ok:
        note(mismatches, "timing text", f"demo tick {demo_tick}: '{text}' for recovering {ticks} ticks")
    if rules is None or shots is None:
        return
    tick = demo_tick + burst["shift"] + offset
    candidates = [t for t in shots.get(steamid, []) if abs(t - tick) <= SHOT_TOLERANCE]
    if not candidates:
        return
    ref_tick = min(candidates, key=lambda t: (abs(t - tick), t))
    judged = rules.at(steamid, ref_tick)
    options = ({(f.cause, f.ticks_before) for f in (judged.fresh or ()) if f.verdict == "recovering"}
               if judged is not None else set())
    if not options:
        return
    ok = any(c == cause and abs(ticks - t) <= JITTER for c, t in options)
    tallies["shot timing"].add(ok, any(c == cause and ticks == t for c, t in options))
    if not ok:
        want = ", ".join(f"{c} {t} ticks" for c, t in sorted(options))
        note(mismatches, "shot timing", f"server tick {tick}: HUD '{text}' ({ticks} ticks), Rule F {want} "
                                        f"(its shot on {ref_tick})")


def compare_glide(frames, settled_ticks, reference, offset, limits, tallies, mismatches):
    last = {}
    for f in frames:
        if f["paused"] != "0" or int(f["demo_tick"]) not in settled_ticks:
            continue
        steamid, demo_tick = f["steamid"], int(f["demo_tick"])
        tick = demo_tick + offset
        fraction = float(f["tick_fraction"])
        drawn = float(f["drawn_speed"])
        previous = reference.get(steamid, tick - 1)
        current = reference.get(steamid, tick)
        if previous is None or current is None or not current.alive or not previous.alive:
            continue
        low, high = sorted((previous.speed, current.speed))
        tolerance = speed_tolerance(high, "networked")
        problems = []
        if not 0 <= fraction <= 1:
            problems.append(f"fraction {fraction}")
        if (steamid, demo_tick) in last and fraction < last[(steamid, demo_tick)]:
            problems.append(f"fraction went back to {fraction} from {last[(steamid, demo_tick)]}")
        last[(steamid, demo_tick)] = fraction
        blend = float(f["previous_speed"]) + (float(f["speed"]) - float(f["previous_speed"])) * min(max(fraction, 0), 1)
        if abs(drawn - blend) > 0.01:
            problems.append(f"drawn {drawn:.3f} isn't the blend {blend:.3f}")
        if not low - tolerance <= drawn <= high + tolerance:
            problems.append(f"drawn {drawn:.1f} outside the reference's {low:.1f}-{high:.1f}")
        limit = reference_limit(current, limits)
        if f["shows_threshold"] == "1" and limit is not None and current.airborne is not None:
            word = "in_air" if current.airborne else speed_accuracy(drawn, limit)
            if f.get("on_ground") == "-1":
                word = "unknown"
            edge = LIMIT_TOLERANCE + LOG_ROUNDING
            sides = {speed_accuracy(drawn + d, limit) for d in (-edge, edge)}
            near = not current.airborne and near_band_edge(drawn, limit, edge)
            if word != f["live_state"] and not (near and f["live_state"] in sides):
                problems.append(f"word {f['live_state']} at {drawn:.1f}, reference {word} against {limit:.1f}")
        if "distance_text" in f and f["threshold"]:
            ok, word, line = panel_text_matches(f["live_state"], f["distance_text"], f["shows_threshold"] == "1",
                                                ground_state(f["on_ground"]), drawn, float(f["threshold"]))
            if not ok:
                problems.append(f"text {f['live_state']} '{f['distance_text']}', expected {word} '{line}'")
        tallies["glide"].add(not problems, not problems)
        if problems:
            note(mismatches, "glide", f"demo tick {demo_tick} at {fraction:.2f}: " + "; ".join(problems))


def load_undrawn(path):
    rows, left_out = read_log(path)
    for r in rows:
        r["tick"] = int(r["demo_tick"])
    return rows, left_out


def compare_undrawn(undrawn, reference, key_offset, tallies, mismatches, lead=None):
    missing = 0
    for r in undrawn:
        if r["buttons_valid"] != "1":
            missing += 1
            continue
        shown = r["tick"]
        if lead is not None and r.get("keys_tick", "") not in ("", "-1") \
                and abs(int(r["keys_tick"]) - lead - r["tick"]) <= MAX_SHOWN_SHIFT:
            shown = int(r["keys_tick"]) - lead
        key_tick = shown + key_offset
        ref = reference.get(r["steamid"], key_tick)
        if ref is None or not ref.alive:
            continue
        near = [x for x in window(reference, r["steamid"], key_tick, JITTER) if x is not None]
        buttons = int(r["buttons"])
        ok = strict = True
        for bit in [*BUTTON_BITS.values(), FIRE_BIT]:
            game_bit = bool(buttons & bit)
            ok &= any(bool(x.buttons & bit) == game_bit for x in near)
            strict &= bool(ref.buttons & bit) == game_bit
        tallies["filled keys"].add(ok, strict)
        if not ok:
            note(mismatches, "filled keys", f"demo tick {r['tick']}: HUD keys {buttons:#x}, reference {ref.buttons:#x}")
    return missing


def watched_stretches(rows):
    """HudFirstShotTally::Watch."""
    stretches = []
    previous = None
    for r in rows:
        tick = r["tick"]
        if r["skipping"] == "1":
            previous = None
            continue
        if previous is not None and 0 <= tick - previous <= WATCH_GAP_TICKS and stretches:
            stretches[-1][1] = max(stretches[-1][1], tick)
        else:
            stretches.append([tick, tick])
        previous = tick
    merged = []
    for first, last in sorted(stretches):
        if merged and first <= merged[-1][1] + 1:
            merged[-1][1] = max(merged[-1][1], last)
        else:
            merged.append([first, last])
    return [tuple(x) for x in merged]


def is_watched(stretches, first, last):
    i = bisect.bisect_right(stretches, (first, math.inf)) - 1
    return i >= 0 and stretches[i][0] <= first and stretches[i][1] >= last


def load_rounds(path):
    with open(path, newline="", encoding="utf-8") as handle:
        return sorted(int(r["tick"]) for r in csv.DictReader(handle))


def compare_rounds(rows, rounds, offset, tallies, mismatches):
    if not rows or "round" not in rows[0]:
        return
    starts = [t - offset for t in rounds]
    changes = []
    previous = None
    for r in rows:
        if previous is not None and r["skipping"] == "0" and 0 <= r["tick"] - previous["tick"] <= WATCH_GAP_TICKS \
                and previous["round"] not in ("", "-1") and r["round"] not in ("", "-1") \
                and r["round"] != previous["round"]:
            changes.append((previous["tick"], r["tick"]))
        previous = r if r["skipping"] == "0" else None
    for before, after in changes:
        ok = any(before - ROUND_TOLERANCE <= s <= after + ROUND_TOLERANCE for s in starts)
        tallies["round"].add(ok, any(before < s <= after for s in starts))
        if not ok:
            note(mismatches, "round", f"HUD round changed between demo ticks {before} and {after}, no reference "
                                      "round start there")
    stretches = watched_stretches(rows)
    for s in starts:
        if not is_watched(stretches, s - ROUND_TOLERANCE - 1, s + ROUND_TOLERANCE + 1):
            continue
        ok = any(before - ROUND_TOLERANCE <= s <= after + ROUND_TOLERANCE for before, after in changes)
        tallies["round"].add(ok, any(before < s <= after for before, after in changes))
        if not ok:
            note(mismatches, "round", f"reference round start at demo tick {s}, the HUD's counter didn't change")


def load_tally_shots(path):
    rows, left_out = read_log(path, {"verdict_source": "shot_source"})
    for r in rows:
        r["tick"] = int(r["demo_tick"])
    return rows, left_out


def tally_records(shot_rows):
    kept = defaultdict(list)
    for r in shot_rows:
        records = kept[r["steamid"]]
        if r["record"] == "added":
            records.append(r)
        elif r["record"] == "replaced":
            near = [x for x in records if abs(x["tick"] - r["tick"]) <= 2]
            if near:
                records.remove(min(near, key=lambda x: abs(x["tick"] - r["tick"])))
            records.append(r)
    return {steamid: sorted(records, key=lambda x: x["tick"]) for steamid, records in kept.items()}


def find_demo_offset(shot_rows, shots, fallback):
    differences = Counter()
    counted = 0
    for steamid, records in tally_records(shot_rows).items():
        expected = shots.get(steamid, [])
        for r in records:
            counted += 1
            low = bisect.bisect_left(expected, r["tick"] + fallback - MAX_KEY_SHIFT)
            high = bisect.bisect_right(expected, r["tick"] + fallback + MAX_KEY_SHIFT)
            for tick in expected[low:high]:
                differences[tick - r["tick"]] += 1
    if counted < MIN_SAMPLE // 2 or not differences:
        return fallback
    return max(differences, key=lambda d: (differences[d], d == fallback))


def reference_verdicts(reference, steamid, tick, limits, limit=None):
    verdicts = {reference_shot_verdict(reference, steamid, tick + d, limits, limit) for d in range(-JITTER, JITTER + 1)}
    return None if None in verdicts else verdicts


def compare_tally_shots(shot_rows, stretches, reference, shots, offset, limits, tallies, mismatches, unmeasured,
                        rules=None):
    kept = tally_records(shot_rows)
    server_stretches = [(a + offset, b + offset) for a, b in stretches]

    def inside(tick):
        return is_watched(server_stretches, tick - SHOT_TOLERANCE, tick + SHOT_TOLERANCE)

    for steamid in sorted(set(kept) | set(shots)):
        game = []
        for r in kept.get(steamid, []):
            game += [r] * max(1, int(r["shots"] or 1))
        game_ticks = [r["tick"] + offset for r in game]
        expected = shots.get(steamid, [])
        pairs = match_shots(game_ticks, expected)
        paired_game = {i for i, _ in pairs}
        paired_reference = {j for _, j in pairs}
        same = {(i, j) for i, j in pairs if game_ticks[i] == expected[j]}
        for j, tick in enumerate(expected):
            ref = reference.get(steamid, tick)
            if not inside(tick) or ref is None or not ref.alive:
                continue
            found = j in paired_reference
            tallies["tally found"].add(found, any(jj == j for _, jj in same))
            if not found:
                note(mismatches, "tally found", f"server tick {tick}: player {steamid}'s reference shot not in the "
                                                "tally")
        for i, tick in enumerate(game_ticks):
            if not inside(tick):
                continue
            real = i in paired_game
            tallies["tally real"].add(real, any(ii == i for ii, _ in same))
            if not real:
                note(mismatches, "tally real", f"server tick {tick}: player {steamid}'s tally shot "
                                               f"({game[i]['source']}) not in the reference")
        checked = set()
        for i, j in pairs:
            r = game[i]
            if id(r) in checked or not inside(game_ticks[i]):
                continue
            checked.add(id(r))
            ref_tick = expected[j]
            ref = reference.get(steamid, ref_tick)
            if ref is None:
                continue
            if r["speed"] != "":
                near = window(reference, steamid, ref_tick, JITTER)
                ok = speed_matches(float(r["speed"]), "networked", near)
                tallies["tally speed"].add(ok, speed_matches(float(r["speed"]), "networked", [ref]))
                if not ok:
                    note(mismatches, "tally speed", f"server tick {ref_tick}: player {steamid}'s tally speed "
                                                    f"{float(r['speed']):.1f} ({r['source']}), reference "
                                                    f"{ref.speed:.1f}")
            is_read = r.get("on_ground") in ("0", "1") and r["speed"] != "" and (number(r.get("threshold", "")) or 0) > 0
            if r["verdict"] == "unknown" or is_read:
                ok = r["verdict"] != "unknown" or not is_read
                tallies["tally known"].add(ok, ok)
                if not ok:
                    note(mismatches, "tally known", f"server tick {ref_tick}: player {steamid}'s tally unknown "
                                                    f"({r['source']}), but its ground, speed and limit were read")
            if r["verdict"] == "unknown":
                unmeasured["tally unknown"] = unmeasured.get("tally unknown", 0) + 1
                continue
            if rules is not None:
                label, judged = f"server tick {ref_tick}, player {steamid}", rules.at(steamid, ref_tick)
                check_source("tally source", label, r.get("shot_source", ""), judged, rules, tallies, mismatches)
                if judged is not None:
                    check_cause("tally cause", label, r["verdict"], r.get("cause", ""), "", judged, rules.interval,
                                tallies, mismatches)
                verdicts = rules.verdicts(steamid, ref_tick)
            else:
                verdicts = reference_verdicts(reference, steamid, ref_tick, limits)
            if verdicts is None:
                unmeasured["shots"] += 1
                continue
            if len(verdicts) != 1:
                continue
            ok = r["verdict"] in verdicts
            tallies["tally verdict"].add(ok, ok)
            if not ok:
                note(mismatches, "tally verdict", f"server tick {ref_tick}: player {steamid}'s tally {r['verdict']} "
                                                  f"({r['source']}), reference {verdicts.pop()} at {ref.speed:.1f}")


def expected_bursts(reference, steamid, shot_ticks, starts, stretches, offset, limits, unknown_ticks=(),
                    weapons=None, verdicts_of=None):
    weapons = load_weapon_recovery() if weapons is None else weapons
    if verdicts_of is None:
        def verdicts_of(steamid, tick):
            return reference_verdicts(reference, steamid, tick, limits)
    rule = reference_burst_starts(reference, steamid, shot_ticks, weapons)
    bursts = []
    previous = None
    for server_tick in shot_ticks:
        tick = server_tick - offset
        round_index = bisect.bisect_right(starts, tick) - 1
        same_round = previous is not None and previous[1] == round_index
        previous = (tick, round_index)
        start, window, nearby = rule[server_tick]
        if same_round and start == "continues" and "starts" not in nearby:
            continue
        maybe_continuation = same_round and (start == "continues" or "continues" in nearby)
        verdicts = verdicts_of(steamid, server_tick) or {"accurate", "recovering", "borderline", "moving", "in_air"}
        counted = {is_watched(stretches, tick - window + d, tick) for d in (-JITTER, 0, JITTER)}
        if maybe_continuation:
            counted.add(False)
        if any(abs(u - tick) <= SHOT_TOLERANCE for u in unknown_ticks):
            counted = {False}
        bursts.append((tick, round_index, verdicts, counted))
    return bursts


FIRST_SHOT_COLUMNS = ("round_total", "round_accurate", "demo_total", "demo_accurate")


def compare_first_shots(rows, reference, shots, rounds, offset, limits, tallies, mismatches, shot_rows=None,
                        rules=None, weapons=None):
    if not rows or "round_total" not in rows[0]:
        return
    verdicts_of = rules.verdicts if rules is not None else None
    weapons = load_weapon_recovery() if weapons is None else weapons
    starts = [t - offset for t in rounds]
    stretches = watched_stretches(rows)
    unknown = defaultdict(list)
    for steamid, records in tally_records(shot_rows or []).items():
        unknown[steamid] = [r["tick"] for r in records if r["verdict"] == "unknown"]
    cache = {}
    for r in rows:
        if r["paused"] != "0" or r["skipping"] != "0" or r["alive"] != "1" or r["shows_threshold"] != "1":
            continue
        steamid, tick = r["steamid"], r["shown"]
        if steamid not in cache:
            cache[steamid] = expected_bursts(reference, steamid, shots.get(steamid, []), starts, stretches, offset,
                                             limits, unknown[steamid], weapons, verdicts_of)
        bursts = cache[steamid]
        round_index = bisect.bisect_right(starts, tick) - 1
        if any(abs(b[0] - tick) <= SHOT_TOLERANCE for b in bursts) \
                or any(abs(s - tick) <= ROUND_TOLERANCE for s in starts):
            continue
        low = dict.fromkeys(FIRST_SHOT_COLUMNS, 0)
        high = dict(low)
        for first, b_round, verdicts, counted in bursts:
            if first > tick:
                break
            if True not in counted:
                continue
            if verdicts == {"borderline"}:
                continue
            certain = counted == {True}
            accurate_low = certain and verdicts == {"accurate"}
            accurate_high = "accurate" in verdicts
            scopes = ["demo"] + (["round"] if b_round == round_index else [])
            for scope in scopes:
                low[f"{scope}_total"] += certain and "borderline" not in verdicts
                high[f"{scope}_total"] += 1
                low[f"{scope}_accurate"] += accurate_low
                high[f"{scope}_accurate"] += accurate_high
        problems = [f"{name} {r[name]} not in {low[name]}-{high[name]}" for name in low
                    if not low[name] <= int(r[name]) <= high[name]]
        if round_index >= 0 and r["round"] not in ("", "-1"):
            start = starts[round_index]
            complete = {is_watched(stretches, start - 1 + d, tick) for d in (-ROUND_TOLERANCE, ROUND_TOLERANCE)}
            i = bisect.bisect_right(stretches, (tick, math.inf)) - 1
            if i >= 0 and stretches[i][0] >= start and stretches[i][1] >= tick:
                first = stretches[i][0]
                freeze = [reference.get(steamid, first + offset + d) for d in (0, ROUND_TOLERANCE)]
                if all(x is not None and x.freezetime for x in freeze):
                    complete = {True}
                elif any(x is not None and x.freezetime for x in freeze):
                    complete = {True, False}
            if len(complete) == 1 and (r["partial_round"] == "1") == complete.pop():
                problems.append(f"partial_round {r['partial_round']}")
        ok = not problems
        tallies["first shots"].add(ok, ok)
        if not ok:
            note(mismatches, "first shots", f"demo tick {tick}: " + ", ".join(problems))


def match_shots(game_ticks, reference_ticks):
    pairs = []
    used = set()
    for i, tick in enumerate(game_ticks):
        best = None
        for j in range(bisect.bisect_left(reference_ticks, tick - SHOT_TOLERANCE), len(reference_ticks)):
            ref_tick = reference_ticks[j]
            if ref_tick > tick + SHOT_TOLERANCE:
                break
            if j not in used and (best is None or abs(ref_tick - tick) < abs(reference_ticks[best] - tick)):
                best = j
        if best is not None:
            used.add(best)
            pairs.append((i, best))
    return pairs


SHOT_DETAIL_COLUMNS = ("shot_source", "shot_cause", "shot_cause_ms", "shot_punch_deg", "shot_punched",
                       "shot_punch_early_ms", "shot_punch_gone_ms")


def shot_details(r, count):
    if "shot_source" not in r:
        return [None] * count
    values = {name: (r.get(name) or "").split() for name in SHOT_DETAIL_COLUMNS}
    out = []
    for n in range(count):
        details = {}
        for name, parts in values.items():
            if len(parts) == count:
                details[name] = parts[n]
            elif not parts or count == 1:
                details[name] = " ".join(parts)
            else:
                details = None
                break
        out.append(details)
    return out


def cause_name(text):
    text = (text or "").strip().lower()
    for name, starts in (("drew", ("drew", "draw", "redr", "re-dr")), ("scoped", ("scop", "zoom", "mode")),
                         ("landing", ("land",))):
        if text.startswith(starts):
            return name
    return text


def expected_source(judged, has_records):
    if not has_records:
        return None
    if judged is None:
        return {"speed"}
    return {"fb"} if judged.exact else {"fb", "speed"}


def logged_step(text):
    return 10.0 ** -len(text.split(".")[1]) if "." in text else 1.0


def check_source(check, label, source, judged, rules, tallies, mismatches):
    allowed = expected_source(judged, rules.has_records)
    if source and allowed is not None:
        ok = source in allowed
        tallies[check].add(ok, ok)
        if not ok:
            note(mismatches, check, f"{label}: HUD judged by {source}, reference "
                                    f"{'has a record' if judged is not None else 'has no record'}")


def check_fresh(label, verdict, judged, tallies, mismatches):
    certain_first = judged.term == {"accurate"} and judged.starts == {True} and judged.fresh is not None
    calls = {f.verdict for f in judged.fresh} if judged.fresh is not None else set()
    if not (certain_first and len(calls) == 1 and verdict in ("accurate", "recovering")):
        return
    expected = calls.pop()
    ok = verdict == expected
    tallies["fresh penalty"].add(ok, ok)
    if not ok:
        fresh = next(iter(judged.fresh))
        note(mismatches, "fresh penalty", f"{label}: HUD {verdict}, Rule F {expected}"
                                          + (f" ({fresh.cause} {fresh.ticks_before} ticks before)"
                                             if fresh.cause else ""))


def check_cause(check, label, verdict, cause_text, ms_text, judged, interval, tallies, mismatches):
    options = {(f.cause, f.ticks_before) for f in judged.fresh or () if f.verdict == "recovering"}
    cause = cause_name(cause_text)
    if verdict != "recovering" or not options or cause == "unknown":
        return
    ms = number(ms_text)
    interval_ms = 1000 * interval
    if ms is not None:
        ok = any(c == cause and abs(ms - t * interval_ms) <= interval_ms * JITTER + 0.5 for c, t in options)
        strict = any(c == cause and abs(ms - t * interval_ms) <= 0.5 for c, t in options)
    else:
        ok = strict = any(c == cause for c, _ in options)
    tallies[check].add(ok, strict)
    if not ok:
        want = ", ".join(f"{c} {t * interval_ms:.0f} ms" for c, t in sorted(options))
        note(mismatches, check, f"{label}: HUD '{cause_text}' {ms_text} ms, Rule F {want}")


def check_punch(label, details, judged, tallies, mismatches):
    if judged.mark is None or details.get("shot_punched", "") not in ("0", "1"):
        return
    offset, cone, punched = judged.mark
    said = details["shot_punched"] == "1"
    either = abs(offset - cone) <= PUNCH_TOLERANCE_DEGREES
    ok = said == punched or either
    text = details.get("shot_punch_deg", "")
    logged = number(text)
    if logged is not None and (said or logged > 0):
        ok &= abs(logged - offset) <= PUNCH_TOLERANCE_DEGREES + logged_step(text) / 2
    tallies["punch"].add(ok, ok and not either)
    if not ok:
        note(mismatches, "punch", f"{label}: HUD punched {int(said)} {text} deg, reference {offset:.4f} deg "
                                  f"against a cone of {cone:.4f}")
    times = punch_times(judged.shot) if said and punched else None
    early, gone = number(details.get("shot_punch_early_ms", "")), number(details.get("shot_punch_gone_ms", ""))
    if times is not None and early is not None and gone is not None:
        at, clean, zero = times
        want_early, want_gone = (clean - at) * PUNCH_TICK_MS, zero * PUNCH_TICK_MS
        ok = (abs(early - want_early) <= PUNCH_MS_TOLERANCE + 0.005 and
              abs(gone - want_gone) <= PUNCH_MS_TOLERANCE + 0.005)
        tallies["punch time"].add(ok, ok)
        if not ok:
            note(mismatches, "punch time", f"{label}: HUD clean in {early} ms, gone {gone} ms; reference "
                                           f"{want_early:.2f} and {want_gone:.2f}")


def check_game_shot(label, verdict, details, judged, rules, tallies, mismatches, unmeasured):
    if details is None:
        unmeasured["shots without details"] = unmeasured.get("shots without details", 0) + 1
        return
    check_source("shot source", label, details.get("shot_source", ""), judged, rules, tallies, mismatches)
    if judged is None:
        return
    check_fresh(label, verdict, judged, tallies, mismatches)
    check_cause("shot cause", label, verdict, details.get("shot_cause", ""), details.get("shot_cause_ms", ""), judged,
                rules.interval, tallies, mismatches)
    check_punch(label, details, judged, tallies, mismatches)


def is_shot_read(read_ticks, tick):
    """The log has the ground, the speed and one limit on every tick around the shot."""
    around = [read_ticks.get(tick + d) for d in range(-JITTER, JITTER + 1)]
    return None not in around and len(set(around)) == 1


def compare_shots(shot_rows, eligible_ticks, reference, shots, tallies, mismatches, limits, unmeasured, rules=None,
                  read_ticks=None):
    for steamid, ticks in eligible_ticks.items():
        starts, ends = [], []
        for tick in sorted(ticks):
            if ends and tick - ends[-1] <= MAX_ROW_GAP:
                ends[-1] = tick
            else:
                starts.append(tick)
                ends.append(tick)

        def inside(tick):
            span = bisect.bisect_right(starts, tick - SHOT_TOLERANCE) - 1
            return span >= 0 and tick + SHOT_TOLERANCE <= ends[span]

        game = sorted(shot_rows.get(steamid, []), key=lambda g: (g[0], g[1]))
        expected = shots.get(steamid, [])
        pairs = match_shots([g[0] for g in game], expected)
        paired_game = {i for i, _ in pairs}
        paired_reference = {j for _, j in pairs}
        same_tick = [(i, j) for i, j in pairs if game[i][0] == expected[j]]
        same_tick_game = {i for i, _ in same_tick}
        same_tick_reference = {j for _, j in same_tick}

        for j, tick in enumerate(expected):
            if not inside(tick):
                continue
            found = j in paired_reference
            tallies["shots found"].add(found, j in same_tick_reference)
            if not found:
                note(mismatches, "shots found", f"server tick {tick}: reference shot, none in the HUD")
        for i, (tick, *_) in enumerate(game):
            if not inside(tick):
                continue
            real = i in paired_game
            tallies["shots real"].add(real, i in same_tick_game)
            if not real:
                note(mismatches, "shots real", f"server tick {tick}: HUD shot, none in the reference")

        for i, j in pairs:
            tick, verdict, details = game[i]
            if not inside(tick):
                continue
            ref_tick = expected[j]
            ref = reference.get(steamid, ref_tick)
            if ref is None or ref.airborne is None:
                continue
            judged = None
            if rules is not None:
                judged = rules.at(steamid, ref_tick)
                if verdict != "unknown":
                    check_game_shot(f"server tick {ref_tick}", verdict, details, judged, rules, tallies, mismatches,
                                    unmeasured)
                verdicts = rules.verdicts(steamid, ref_tick)
            else:
                verdicts = reference_verdicts(reference, steamid, ref_tick, limits)
            if verdicts is None:
                unmeasured["shots"] += 1
                continue
            if len(verdicts) != 1:
                continue
            ok = verdict != "unknown" or not is_shot_read((read_ticks or {}).get(steamid, {}), tick)
            tallies["shot known"].add(ok, ok)
            if not ok:
                note(mismatches, "shot known", f"server tick {ref_tick}: HUD unknown, but its ground, speed and limit "
                                               f"were read; reference {next(iter(verdicts))}")
            if verdict == "unknown":
                unmeasured["unknown"] += 1
                continue
            if rules is not None:
                ok = verdict in verdicts
                tallies["shot verdict"].add(ok, ok)
                if not ok:
                    note(mismatches, "shot verdict",
                         f"server tick {ref_tick}: HUD {verdict}, reference {next(iter(verdicts))} by "
                         + ("its record" if judged is not None and judged.exact else "the speed rule")
                         + f" (speed {ref.speed:.1f}, airborne {int(ref.airborne)})")
                continue
            threshold = reference_shot_limit(reference, steamid, ref_tick, limits)
            tallies["shot verdict"].add(verdict in verdicts, verdict == reference_verdict(ref, threshold))
            if verdict not in verdicts:
                note(mismatches, "shot verdict",
                     f"server tick {ref_tick}: HUD {verdict}, reference {reference_verdict(ref, threshold)} "
                     f"(speed {ref.speed:.1f}, threshold {threshold:.1f}, airborne {int(ref.airborne)})")


def compare(rows, reference, offset, key_offset, limits, shots=None, hurts=None, rules=None, attacks=None,
            commands=None):
    tallies = {name: Tally() for name in CHECKS}
    unmeasured = {"ticks": 0, "shots": 0, "unknown": 0}
    scope = Tally()
    spikes = []
    mismatches = defaultdict(list)
    has_button_validity = bool(rows) and "buttons_valid" in rows[0]
    has_shots = shots is not None and bool(rows) and "shots" in rows[0]
    shot_rows = defaultdict(list)
    eligible_ticks = defaultdict(set)
    eligible = 0
    has_hits = bool(rows) and "is_hit" in rows[0]
    has_slowed = bool(rows) and "shown_modifier" in rows[0]
    game_hits = set()
    reference_drops = []
    read_ticks = defaultdict(dict)

    for r in rows:
        if r["paused"] != "0" or r["skipping"] != "0" or r["alive"] != "1" or not r["settled"]:
            continue
        steamid, tick = r["steamid"], r["shown"] + offset
        # Shots before the reference-row test: the parser skips ticks (finding 11).
        limit = number(r["threshold"])
        if r["shows_threshold"] == "1" and "on_ground" in r:
            is_ground_read = r["on_ground"] in ("0", "1")
            tallies["ground read"].add(is_ground_read, is_ground_read)
            if is_ground_read and r["speed"] != "" and limit is not None:
                read_ticks[steamid][tick] = (limit, r["weapon_def"], r["is_scoped"])
        shot_limit = number(r["shot_threshold"]) if "shot_threshold" in r else \
            (limit if r["shows_threshold"] == "1" else None)
        if has_shots and r["shows_threshold"] == "1" and limit is not None:
            eligible_ticks[steamid].add(tick)
        if has_shots and "shot_ticks" in r:
            if shot_limit is not None:
                eligible_ticks[steamid].add(tick)
            entries = r["shot_ticks"].split()
            for entry, details in zip(entries, shot_details(r, len(entries))):
                shot_tick, verdict = entry.split(":")
                # The HUD logs shot_ticks on the frame's demo clock, not its shown one.
                shot_rows[steamid].append((int(shot_tick) + r["shift"] + offset, verdict, details))
        elif has_shots and shot_limit is not None:
            eligible_ticks[steamid].add(tick)
            count = int(r["shots"] or 0)
            for details in shot_details(r, count):
                shot_rows[steamid].append((tick, r["shot_verdict"], details))

        if attacks is not None and r.get("shot_hits_enemy") in ("0", "1") and int(r["shots"] or 0) > 0:
            # shot_hits_enemy is one value per row.
            if "shot_ticks" in r and r["shot_ticks"].split():
                shot_ticks = {int(entry.split(":")[0]) + r["shift"] + offset for entry in r["shot_ticks"].split()}
            else:
                shot_ticks = {tick}
            if len(shot_ticks) == 1:
                shot_tick = shot_ticks.pop()
                damage = attacks.get(steamid, [])
                shown = r["shot_hits_enemy"] == "1"
                near = any(shot_tick - JITTER <= t <= shot_tick + JITTER for t in damage)
                tallies["connected"].add(shown == near, shown == (shot_tick in damage))
                if shown != near:
                    note(mismatches, "connected", f"tick {r['tick']} (server {shot_tick}): HUD "
                                                  f"{'a line' if shown else 'no line'}, the reference "
                                                  f"{'has' if near else 'has no'} gun damage to an enemy by the shooter")

        if "live_state" in r and r["live_state"] and limit is not None:
            if float(r["timescale"] or 1) > SLOW_MOTION_TIMESCALE:
                ok, word, line = panel_text_matches(r["live_state"], r["distance_text"], r["shows_threshold"] == "1",
                                                    ground_state(r["on_ground"]), float(r["speed"]), limit)
                tallies["panel text"].add(ok, ok)
                if not ok:
                    note(mismatches, "panel text", f"tick {r['tick']}: HUD {r['live_state']} '{r['distance_text']}', "
                                                   f"expected {word} '{line}' at {float(r['speed']):.2f}")

        if commands is not None and r.get("latency_ticks", "") != "" and commands.get(steamid):
            # The panel's tick, counted as the commands are: the player's own while it follows their clock.
            is_following = r.get("panel_tick", "") not in ("", "-1")
            shown_tick = int(r["player_tick"] if is_following else r["keys_tick"])
            shown = float(r["latency_ticks"])

            def same_latency(at):
                value = command_latency(commands[steamid], at)
                return value is not None and abs(shown - value) <= LATENCY_TOLERANCE

            ok = any(same_latency(shown_tick + d) for d in range(-JITTER, JITTER + 1))
            tallies["latency"].add(ok, same_latency(shown_tick))
            if not ok:
                note(mismatches, "latency", f"tick {r['tick']} (command tick {shown_tick}): HUD {shown:.4f} ticks, the "
                                            f"reference {command_latency(commands[steamid], shown_tick)}")

        ref = reference.get(steamid, tick)
        tallies["reference"].add(ref is not None, ref is not None)
        if ref is None or not all(
            x is not None and x.alive for x in (reference.get(steamid, tick - d) for d in (0, 8, SPAWN_TELEPORT_TICKS))
        ):
            continue
        eligible += 1

        if has_hits and reference_hit(reference, steamid, tick) is not None:
            if r["is_hit"] == "1":
                game_hits.add((steamid, tick))
                near_drops = [reference_hit(reference, steamid, tick + d) for d in range(-JITTER, JITTER + 1)]
                ok = any(near_drops)
                tallies["hits real"].add(ok, bool(reference_hit(reference, steamid, tick)))
                if not ok:
                    note(mismatches, "hits real", f"tick {r['tick']} (server {tick}): HUD hit, no drop of the "
                                                  f"reference's modifier within {JITTER}")
                if hurts is not None:
                    events = hurts.get(steamid, [])
                    ok = any(tick - HIT_CAUSE_TICKS - JITTER <= t <= tick + JITTER for t in events)
                    strict = any(tick - HIT_CAUSE_TICKS <= t <= tick for t in events)
                    tallies["hit cause"].add(ok, strict)
                    if not ok:
                        note(mismatches, "hit cause", f"tick {r['tick']} (server {tick}): HUD hit, no player_hurt "
                                                      f"0-{HIT_CAUSE_TICKS} ticks before")
                    if r.get("hit_impact_back", "") != "":
                        damage = tick - int(r["hit_impact_back"]) - 1
                        ok = any(damage - JITTER <= t <= damage + JITTER for t in events)
                        tallies["hit impact"].add(ok, damage in events)
                        if not ok:
                            note(mismatches, "hit impact", f"tick {r['tick']} (server {tick}): the impact mark is "
                                                           f"{r['hit_impact_back']} before it, no player_hurt on the "
                                                           f"tick before the mark")
            if reference_hit(reference, steamid, tick):
                reference_drops.append((steamid, tick))

        shown = number(r["shown_modifier"]) if has_slowed else None
        if shown is not None and ref.modifier is not None and min(shown, ref.modifier) < SLOWED_BELOW:
            def same(x):
                return x is not None and x.modifier is not None and abs(x.modifier - shown) <= SLOWED_TOLERANCE

            ok = any(same(reference.get(steamid, tick + d)) for d in range(-JITTER, JITTER + 1))
            tallies["slowed"].add(ok, same(ref))
            if not ok:
                note(mismatches, "slowed", f"tick {r['tick']} (server {tick}): HUD {shown:.4f} "
                                           f"'{slowed_text(shown) or 'not slowed'}', reference {ref.modifier:.4f} "
                                           f"'{slowed_text(ref.modifier) or 'not slowed'}'")

        near = window(reference, steamid, tick, JITTER)
        game_speed = float(r["speed"])
        source = r["speed_source"]
        if source in ("networked", "delta"):
            ok = speed_matches(game_speed, source, near)
            tallies["speed"].add(ok, speed_matches(game_speed, source, [ref]))
            if not ok:
                note(mismatches, "speed", f"tick {r['tick']}: HUD {game_speed:.1f} ({source}), reference "
                                          f"{ref.speed:.1f}")
        if game_speed > SPIKE_SPEED and not speed_matches(game_speed, source, near):
            spikes.append(r["tick"])

        if r["shows_threshold"] == "1" and r.get("on_ground") == "-1":
            unmeasured["unknown ticks"] = unmeasured.get("unknown ticks", 0) + 1

        if r["shows_threshold"] == "1" and limit is not None:
            ref_limits = {reference_limit(x, limits) for x in window(reference, steamid, tick, JITTER + 2)}
            if None in ref_limits:
                unmeasured["ticks"] += 1
            elif len(ref_limits) == 1:
                ref_limit = ref_limits.pop()
                ok = abs(limit - ref_limit) <= LIMIT_TOLERANCE
                tallies["limit"].add(ok, ok)
                if not ok:
                    note(mismatches, "limit", f"tick {r['tick']}: HUD {limit:.2f}, reference {ref_limit:.2f} "
                                              f"(weapon {ref.weapon_def}, mode {ref.weapon_mode or '-'}, "
                                              f"scoped {int(ref.scoped)})")

        if r["shows_threshold"] == "1" and limit is not None:
            around = window(reference, steamid, tick, JITTER + 1)
            ref_limits = [reference_limit(x, limits) for x in around]
            if all(x is not None for x in around) and None not in ref_limits:
                states = {x.speed > (x_limit + THRESHOLD_SLACK) for x, x_limit in zip(around, ref_limits)}
                if len(states) == 1:
                    game_above = r["above_threshold"] == "1"
                    ref_limit = ref_limits[len(around) // 2]
                    tallies["threshold"].add(game_above in states,
                                             game_above == (ref.speed > (ref_limit + THRESHOLD_SLACK)))
                    if game_above not in states:
                        note(mismatches, "threshold", f"tick {r['tick']}: HUD {'above' if game_above else 'below'} "
                                                      f"{limit:.1f} at {game_speed:.1f}, reference {ref.speed:.1f} "
                                                      f"against {ref_limit:.1f}")

        around = window(reference, steamid, tick, JITTER + 2)
        definitions = {x.weapon_def for x in around if x is not None}
        if len(definitions) == 1 and ref.weapon_def and int(r["weapon_def"] or 0) > 0:
            ok = r["weapon_def"] == ref.weapon_def
            tallies["weapon"].add(ok, ok)
            if not ok:
                note(mismatches, "weapon", f"tick {r['tick']}: HUD {r['weapon_def']}, reference {ref.weapon_def}")
            if r["is_scoped"] in ("0", "1"):
                game_scoped = r["is_scoped"] == "1"
                scope.add(any(x is not None and x.scoped == game_scoped for x in near), game_scoped == ref.scoped)

        if r.get("on_ground") in ("0", "1") and ref.airborne is not None:
            around = window(reference, steamid, tick, JITTER)
            if all(x is not None for x in around):
                states = {not x.airborne for x in around}
                game_on_ground = r["on_ground"] == "1"
                tallies["ground"].add(game_on_ground in states, game_on_ground == (not ref.airborne))
                if game_on_ground not in states:
                    note(mismatches, "ground", f"tick {r['tick']}: HUD "
                                               f"{'on the ground' if game_on_ground else 'in the air'}, reference "
                                               f"{'in the air' if ref.airborne else 'on the ground'}")

        if key_offset is None or (has_button_validity and r["buttons_valid"] != "1"):
            continue
        key_tick = r["shown"] + key_offset
        key_ref = reference.get(steamid, key_tick)
        if key_ref is None:
            continue
        key_near = window(reference, steamid, key_tick, JITTER)
        game_buttons = int(r["buttons"])
        for name, bit in {**BUTTON_BITS, "fire": FIRE_BIT}.items():
            game_bit = bool(game_buttons & bit)
            tallies[f"button {name}"].add(
                any(x is not None and bool(x.buttons & bit) == game_bit for x in key_near),
                bool(key_ref.buttons & bit) == game_bit,
            )

    for steamid, tick in reference_drops:
        ok = any((steamid, tick + d) in game_hits for d in range(-JITTER, JITTER + 1))
        tallies["hits found"].add(ok, (steamid, tick) in game_hits)
        if not ok:
            note(mismatches, "hits found", f"server tick {tick}: the reference's modifier drops, no HUD hit within "
                                           f"{JITTER}")
    if has_shots:
        compare_shots(shot_rows, eligible_ticks, reference, shots, tallies, mismatches, limits, unmeasured, rules,
                      read_ticks)
    if rows and "burst_tick" in rows[0]:
        compare_timing(rows, reference, offset, shots, limits, tallies, mismatches, rules)
    return {"eligible": eligible, "tallies": tallies, "scope": scope, "spikes": spikes, "mismatches": mismatches,
            "unmeasured": unmeasured}


def percent(value):
    return "    n/a" if value is None else f"{100 * value:6.2f}%"


def key_timing(lead):
    if lead is None:
        return "no data", "no key data with a movement key held"
    if lead == 0:
        text = "keys and speed from the same tick"
    else:
        ticks = f"{abs(lead)} tick{'s' if abs(lead) != 1 else ''}"
        text = f"keys shown {ticks} {'ahead of' if lead > 0 else 'behind'} the speed"
    return ("PASS" if abs(lead) <= JITTER else "FAIL"), text


def check_lines(tallies, leads, spikes, scope, unmeasured=None):
    lines = []
    failed = False
    any_data = False
    for name, target in CHECKS.items():
        tally = tallies[name]
        share = tally.share()
        if share is None:
            verdict = "no data"
        else:
            any_data |= name not in COVERAGE_CHECKS
            verdict = "PASS" if share >= target else "FAIL"
            failed |= verdict == "FAIL"
        lines.append(f"  {name:<13} {verdict:<7} {percent(share)} of {tally.total:>6} (same tick only "
                     f"{percent(tally.strict_share())}), target {100 * target:.1f}%")

    distinct = sorted({lead for lead in leads if lead is not None})
    verdict, text = key_timing(max(distinct, key=abs) if distinct else None)
    if len(distinct) > 1:
        text += f" (leads seen: {', '.join(str(lead) for lead in distinct)})"
    failed |= verdict == "FAIL"
    lines.append(f"  {'key timing':<13} {verdict:<7} {text} (target within {JITTER})")
    lines.append(f"  {'scope':<13} {'info':<7} {percent(scope.share())} of {scope.total:>6}")
    if unmeasured is not None:
        lines.append(f"  {'unmeasured':<13} {'info':<7} {unmeasured['ticks']} ticks and {unmeasured['shots']} shots "
                     "not checked: no measured max speed for the weapon")
        if unmeasured.get("unknown") or unmeasured.get("unknown ticks") or unmeasured.get("tally unknown"):
            lines.append(f"  {'unknown':<13} {'info':<7} {unmeasured.get('unknown ticks', 0)} ticks, "
                         f"{unmeasured.get('unknown', 0)} shots and {unmeasured.get('tally unknown', 0)} tally shots "
                         "with the ground state or speed unknown, not in the verdict checks")
        if unmeasured.get("shots without details"):
            lines.append(f"  {'shot details':<13} {'info':<7} {unmeasured['shots without details']} shots logged "
                         "several on a row without per-shot values, not in the source, cause and punch checks")
        n = unmeasured.get("rows left out")
        if n:
            lines.append(f"  {'left out':<13} {'info':<7} {n} {'row' if n == 1 else 'rows'} of the logs not read: a "
                         "wrong number of fields (cut off when the game closed)")

    failed |= bool(spikes)
    lines.append(f"  {'spikes':<13} {'PASS' if not spikes else 'FAIL':<7} {len(spikes)} ticks above "
                 f"{SPIKE_SPEED:.0f} u/s" + (f", first at tick {spikes[0]}" if spikes else ""))
    return ("FAIL" if failed else "PASS" if any_data else "no data"), lines


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("reference", type=Path, help="CSV written by tools/reference")
    parser.add_argument("game", type=Path, nargs="+", help="hud-ticks.csv files from the game")
    parser.add_argument("--offset", type=int, help="demo tick -> server tick offset, found per file when omitted")
    parser.add_argument("--shots", type=Path, help="the reference's shots (tools/reference -shots)")
    parser.add_argument("--json", type=Path, help="also write the results here")
    parser.add_argument("--limits", type=Path, default=DEFAULT_LIMITS,
                        help="measured max speeds (tools/measure_weapon_speeds.py --json)")
    parser.add_argument("--rounds", type=Path, help="the reference's round starts (tools/reference -rounds)")
    parser.add_argument("--hurts", type=Path, help="the reference's player_hurt events (tools/reference -hurts)")
    parser.add_argument("--commands", type=Path, help="the reference's user commands (tools/reference -usercmds)")
    parser.add_argument("--ground-hidden", action="store_true",
                        help="the run kept the ground state from the HUD (validate.ps1 -ForceGroundUnknown)")
    args = parser.parse_args(argv)
    limits = load_limits(args.limits)
    weapons = load_weapon_recovery()

    games = []
    left_out = Counter()
    for path in args.game:
        rows, left_out[path] = load_game(path)
        games.append((path, rows))
    tally_shots = {}
    wanted = {}
    for path, rows in games:
        mark_settled(rows)
        for r in rows:
            low, high = wanted.get(r["steamid"], (r["tick"], r["tick"]))
            wanted[r["steamid"]] = (min(low, r["tick"]), max(high, r["tick"]))
        shots_path = path.with_name(path.stem + ".shots.csv")
        if shots_path.exists() and rows:
            tally_shots[path], n = load_tally_shots(shots_path)
            left_out[path] += n
            first, last = rows[0]["tick"], max(r["tick"] for r in rows)
            for steamid in {r["steamid"] for r in tally_shots[path]} - {"0"}:
                low, high = wanted.get(steamid, (first, last))
                wanted[steamid] = (min(low, first), max(high, last))
    margin = MAX_OFFSET + MAX_KEY_SHIFT + SPAWN_TELEPORT_TICKS + JITTER + 3 + FRESH_EVENT_LOOKBACK_TICKS
    wanted = {steamid: (low - margin, high + margin) for steamid, (low, high) in wanted.items()}
    reference = Reference.load(args.reference, wanted)
    shots = None
    rules = None
    if args.shots:
        shots, source = load_shots(args.shots, wanted)
        names = {"fire_bullets": "the game's FireBullets records", "game_event": "weapon_fire game events",
                 "last_shot_time": "m_fLastShotTime changes"}
        print(f"Reference shots: {sum(len(t) for t in shots.values())} in range, from {names[source]}")
        rules = GameRules(reference, load_fire_bullets(args.shots, set(wanted)), limits, weapons)

    rounds = load_rounds(args.rounds) if args.rounds else None
    hurts = load_hurts(args.hurts, wanted) if args.hurts else None
    attacks = load_attacks(args.hurts, wanted) if args.hurts else None
    commands = load_commands(args.commands, set(wanted)) if args.commands else None
    totals = {name: Tally() for name in CHECKS}
    total_scope = Tally()
    total_unmeasured = defaultdict(int)
    leads, spikes, summaries, with_data = [], [], [], 0
    for path, rows in games:
        if args.offset is not None:
            offset, share = args.offset, 1.0
        else:
            offset, share = find_offset(rows, reference)
        if offset is None:
            print(f"{path}: {len(rows)} rows, too little movement to line up with the reference: no data")
            summaries.append({"file": str(path), "rows": len(rows), "verdict": "no data"})
            continue

        key_offset = find_key_offset(rows, reference, offset)
        lead = None if key_offset is None else key_offset - offset
        log_rules = rules if judges_by_record(rows) else None
        result = compare(rows, reference, offset, key_offset, limits, shots, hurts, log_rules, attacks, commands)
        frames_path = path.with_name(path.stem + ".frames.csv")
        if frames_path.exists():
            settled = {r["tick"] for r in rows if r["settled"]}
            frames, n = load_frames(frames_path)
            left_out[path] += n
            compare_glide(frames, settled, reference, offset, limits, result["tallies"], result["mismatches"])
        undrawn_path = path.with_name(path.stem + ".undrawn.csv")
        if undrawn_path.exists() and key_offset is not None:
            undrawn, n = load_undrawn(undrawn_path)
            left_out[path] += n
            result["unmeasured"]["undrawn without keys"] = compare_undrawn(
                undrawn, reference, key_offset, result["tallies"], result["mismatches"], shown_lead(rows))
        demo_offset = offset
        if args.offset is None and path in tally_shots and shots is not None:
            demo_offset = find_demo_offset(tally_shots[path], shots, offset)
        if rounds is not None:
            compare_rounds(rows, rounds, demo_offset, result["tallies"], result["mismatches"])
        if path in tally_shots and shots is not None:
            tally_rules = rules if judges_by_record(tally_shots[path]) else None
            compare_tally_shots(tally_shots[path], watched_stretches(rows), reference, shots, demo_offset, limits,
                                result["tallies"], result["mismatches"], result["unmeasured"], tally_rules)
        if rounds is not None and shots is not None:
            compare_first_shots(rows, reference, shots, rounds, demo_offset, limits, result["tallies"],
                                result["mismatches"], tally_shots.get(path), log_rules, weapons)
        if left_out[path]:
            result["unmeasured"]["rows left out"] = left_out[path]
        if args.ground_hidden:
            result["tallies"]["ground read"] = Tally()
        verdict, lines = check_lines(result["tallies"], [lead], result["spikes"], result["scope"],
                                     result["unmeasured"])
        print(f"{path}: {len(rows)} rows, {result['eligible']} eligible, server tick = demo tick {offset:+d} "
              f"({100 * share:.1f}% exact)" + (f", the tally's {demo_offset:+d}" if demo_offset != offset else "")
              + f": {verdict}")
        print("\n".join(lines))
        shifts = shown_shifts(rows)
        if shifts and set(shifts) != {0}:
            played = sum(shifts.values())
            parts = ", ".join(f"{100 * n / played:.1f}% {shift:+d}" for shift, n in sorted(shifts.items()))
            print(f"  shown tick    info    the state shown against the demo tick, in ticks: {parts}")
        for kind, examples in result["mismatches"].items():
            print(f"  {kind} mismatches, first {len(examples)}:")
            print("\n".join(f"    {e}" for e in examples))

        with_data += verdict != "no data"
        for name in CHECKS:
            totals[name].merge(result["tallies"][name])
        total_scope.merge(result["scope"])
        for kind, count in result["unmeasured"].items():
            total_unmeasured[kind] += count
        leads.append(lead)
        spikes += result["spikes"]
        summaries.append({
            "file": str(path), "rows": len(rows), "eligible": result["eligible"], "offset": offset,
            "demo_offset": demo_offset,
            "key_lead_ticks": lead, "spikes": len(result["spikes"]), "verdict": verdict,
            "shown_shifts": {str(k): v for k, v in sorted(shown_shifts(rows).items())},
            "unmeasured": result["unmeasured"],
            "checks": {name: {"share": t.share(), "strict": t.strict_share(), "total": t.total}
                       for name, t in result["tallies"].items()},
        })

    verdict, lines = check_lines(totals, leads, spikes, total_scope, total_unmeasured)
    if with_data and with_data < len(games):
        verdict = "FAIL"
    print(f"All files ({with_data} of {len(games)} with data): {verdict}")
    print("\n".join(lines))
    if args.json:
        args.json.write_text(json.dumps({
            "reference": str(args.reference), "limits": str(args.limits), "verdict": verdict, "files": summaries,
            "unmeasured": dict(total_unmeasured),
            "totals": {name: {"share": t.share(), "strict": t.strict_share(), "total": t.total, "target": CHECKS[name]}
                       for name, t in totals.items()},
        }, indent=2) + "\n", encoding="utf-8", newline="\n")
    return 0 if verdict == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main())

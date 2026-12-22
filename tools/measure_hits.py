#!/usr/bin/env python3
"""Measures hits ("tagging") in demos (finding 37), from folders of tools/reference output: <demo>.reference.csv,
.shots.csv and .hurts.csv."""

import argparse
import csv
import json
import sys
from collections import Counter, defaultdict, namedtuple
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import compare_reference as cr  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
CAP_SLACK = 0.05  # u/s: the networked speed's precision (finding 32)
MAX_CAP_OVER_SHARE = 1e-4  # a hit within a tick cuts only the movement after it
NOT_GUNS = {"hegrenade", "inferno", "molotov", "incgrenade", "decoy", "flashbang", "smokegrenade", "planted_c4",
            "taser", ""}
PlayerTick = namedtuple("PlayerTick", "tick alive modifier speed airborne key")


def hurt_kind(weapon):
    if weapon == "":
        return "world (fall)"
    if weapon.startswith("knife") or weapon == "bayonet":
        return "knife"
    if weapon in NOT_GUNS:
        return weapon
    return "gun"


def category_of(name):
    if name.startswith("MM_"):
        return "matchmaking"
    if name.startswith("faceit"):
        return "faceit"
    return "pro"


def max_speeds(limits):
    return {key: limit / cr.ACCURACY_FRACTION for key, limit in limits.items()}


# Below it, demoinfocs derives the velocity from positions (T2).
NETWORKED_VELOCITY_PROTOCOL = 14089


def old_demos():
    corpus = json.loads((ROOT / "validation" / "corpus.json").read_text(encoding="utf-8"))
    return {Path(d["file"]).stem for d in corpus["demos"] if d.get("protocol", 99999) < NETWORKED_VELOCITY_PROTOCOL}


def measure(job):
    folder, name, limits_path, is_old = job
    limits = cr.load_limits(limits_path)
    speeds = max_speeds(limits)
    folder = Path(folder)
    result = {"demo": name, "category": category_of(name), "networked_velocity": not is_old}

    hurts = defaultdict(list)
    with open(folder / f"{name}.hurts.csv", newline="", encoding="utf-8") as handle:
        for r in csv.DictReader(handle):
            hurts[r["steamid"]].append((int(r["tick"]), r["weapon"], int(r["health"])))

    shots = defaultdict(list)
    with open(folder / f"{name}.shots.csv", newline="", encoding="utf-8") as handle:
        by_source = defaultdict(lambda: defaultdict(list))
        for r in csv.DictReader(handle):
            if r.get("dry") != "1":
                by_source[r["source"]][r["steamid"]].append(int(r["tick"]))
        source = "game_event" if by_source.get("game_event") else "last_shot_time"
        for steamid, ticks in by_source[source].items():
            shots[steamid] = sorted(set(ticks))

    previous = {}
    hits = defaultdict(set)
    modifier_at = defaultdict(dict)
    accurate_by_own_limit = defaultdict(dict)
    alive_at = defaultdict(dict)
    ducking_at = defaultdict(dict)
    gun_at = defaultdict(dict)
    cap = Counter()
    cap_worst = []
    cut = Counter()
    with open(folder / f"{name}.reference.csv", newline="", encoding="utf-8") as handle:
        reader = csv.reader(handle)
        column = {n: i for i, n in enumerate(next(reader))}
        if "velocity_modifier" not in column:
            raise SystemExit(f"{name}.reference.csv: written before the velocity_modifier column; re-run tools/reference")
        c = {n: column[n] for n in ("tick", "steamid", "alive", "speed", "weapon_def", "weapon_mode", "is_scoped",
                                     "airborne", "velocity_modifier", "velocity_prop", "ducking")}
        for f in reader:
            tick = int(f[c["tick"]])
            steamid = f[c["steamid"]]
            alive = f[c["alive"]] == "1"
            airborne = f[c["airborne"]] == "1"
            speed = float(f[c["speed"]])
            modifier = float(f[c["velocity_modifier"]]) if f[c["velocity_modifier"]] else None
            key = (f[c["weapon_def"]], f[c["weapon_mode"]], f[c["is_scoped"]] == "1")
            is_networked = f[c["velocity_prop"]] == "1" and not is_old
            limit = limits.get(key)
            alive_at[steamid][tick] = alive
            ducking_at[steamid][tick] = f[c["ducking"]] == "1"
            gun_at[steamid][tick] = (f[c["weapon_def"]], f[c["weapon_mode"]])
            accurate_by_own_limit[steamid][tick] = (
                None if limit is None else alive and not airborne and cr.speed_accuracy(speed, limit) == "accurate")
            p = previous.get(steamid)
            if modifier is not None and modifier < 1:
                modifier_at[steamid][tick] = modifier
            is_drop = (p is not None and p.tick == tick - 1 and alive and p.alive and modifier is not None
                       and p.modifier is not None and modifier < p.modifier - cr.HIT_MIN_DROP)
            if is_drop:
                hits[steamid].add(tick)
            # A landing carries air speed; on a tick the weapon or scope changed, either max speed may apply.
            if (alive and modifier is not None and modifier < 1 and not airborne and p is not None
                    and p.tick == tick - 1 and not p.airborne):
                top = speeds.get(key)
                if top is not None and p.key != key:
                    other = speeds.get(p.key)
                    top = None if other is None else max(top, other)
                if not is_networked:
                    cap["no networked velocity"] += 1
                elif top is None:
                    cap["no measured max speed"] += 1
                else:
                    if is_drop and p.key == key and p.speed > modifier * top + 1:
                        cut["cut on the drop tick" if speed <= modifier * top + CAP_SLACK else "not yet"] += 1
                    cap["ticks"] += 1
                    if speed <= modifier * top + CAP_SLACK:
                        cap["at or under"] += 1
                    else:
                        cap["over"] += 1
                        if len(cap_worst) < 20:
                            cap_worst.append([tick, round(speed, 3), round(modifier * top, 3)])
            previous[steamid] = PlayerTick(tick, alive, modifier, speed, airborne, key)

    lag = Counter()
    unexplained = []
    caused_by = Counter()
    for steamid, ticks in hits.items():
        for tick in ticks:
            before = [h for h in hurts[steamid] if tick - cr.HIT_CAUSE_TICKS <= h[0] <= tick]
            if before:
                h = max(before)
                lag[tick - h[0]] += 1
                caused_by[hurt_kind(h[1])] += 1
            else:
                unexplained.append([tick, steamid])

    no_drop = Counter()
    for steamid, events in hurts.items():
        for tick, weapon, health in events:
            if health == 0:
                no_drop[(hurt_kind(weapon), "fatal")] += 1
                continue
            dropped = any(tick <= t <= tick + cr.HIT_CAUSE_TICKS for t in hits[steamid])
            if dropped:
                no_drop[(hurt_kind(weapon), "drop")] += 1
                continue
            died = any(alive_at[steamid].get(tick + k) is False for k in range(1, cr.HIT_CAUSE_TICKS + 1))
            slowed = tick in modifier_at[steamid]
            reason = f"died within {cr.HIT_CAUSE_TICKS} ticks" if died else "already slowed" if slowed else "no drop"
            no_drop[(hurt_kind(weapon), reason)] += 1

    first = Counter()
    examples = []
    weapons = cr.load_weapon_recovery()
    for steamid, ticks in shots.items():
        clock = cr.RecoveryClock()
        for tick in ticks:
            gun = gun_at[steamid].get(tick - 1) or gun_at[steamid].get(tick) or ("", "")
            weapon = weapons.get(int(gun[0])) if gun[0].isdigit() else None
            start = clock.shot(tick, weapon, 1 if gun[1] == "1" else 0,
                               lambda t, s=steamid: ducking_at[s].get(t, False))
            is_first = start != "continues"
            if not is_first:
                continue
            state = accurate_by_own_limit[steamid]
            if state.get(tick) is not True:
                continue
            start = tick
            while state.get(start - 1) is True and tick - start < cr.MAX_ACCURATE_WALK:
                start -= 1
            if state.get(start - 1) is None:
                continue
            if is_old:
                continue
            first["accurate first shots"] += 1
            if start in hits[steamid]:
                first["tagged"] += 1
                examples.append([name, tick, steamid, tick - start, start])

    result.update({
        "drops": sum(len(t) for t in hits.values()),
        "drops_with_hurt": sum(lag.values()),
        "drops_without_hurt": unexplained[:20],
        "lag": {str(k): v for k, v in sorted(lag.items())},
        "drops_by_cause": dict(caused_by),
        "cap": dict(cap),
        "cut": dict(cut),
        "cap_over_examples": cap_worst,
        "hurts": {f"{k[0]}: {k[1]}": v for k, v in sorted(no_drop.items())},
        "accurate_first_shots": first["accurate first shots"],
        "tagged_first_shots": first["tagged"],
    })
    return result, examples


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("folders", nargs="+")
    parser.add_argument("--limits", default=str(cr.DEFAULT_LIMITS))
    parser.add_argument("--json")
    parser.add_argument("--examples")
    args = parser.parse_args()

    old = old_demos()
    jobs = []
    for folder in args.folders:
        for path in sorted(Path(folder).glob("*.reference.csv")):
            name = path.name[: -len(".reference.csv")]
            if (path.parent / f"{name}.hurts.csv").exists() and (path.parent / f"{name}.shots.csv").exists():
                jobs.append((str(path.parent), name, args.limits, name in old))
    if not jobs:
        raise SystemExit("no <demo>.reference.csv with .shots.csv and .hurts.csv next to it")

    with ProcessPoolExecutor(max_workers=4) as pool:
        outcomes = list(pool.map(measure, jobs))
    results = [r for r, _ in outcomes]
    examples = [e for _, ex in outcomes for e in ex]

    total = Counter()
    lag = Counter()
    causes = Counter()
    hurts = Counter()
    by_category = defaultdict(Counter)
    for r in results:
        total["drops"] += r["drops"]
        total["drops_with_hurt"] += r["drops_with_hurt"]
        total["drops_without_hurt"] += len(r["drops_without_hurt"])
        for k, v in r["lag"].items():
            lag[k] += v
        causes.update(r["drops_by_cause"])
        for k, v in r["cap"].items():
            total["cap " + k] += v
        for k, v in r["cut"].items():
            total["cut " + k] += v
        hurts.update(r["hurts"])
        by_category[r["category"]]["accurate first shots"] += r["accurate_first_shots"]
        by_category[r["category"]]["tagged"] += r["tagged_first_shots"]

    print(f"{len(results)} demos, {sum(1 for r in results if not r['networked_velocity'])} of them without networked "
          f"velocity (left out of 2 and 4)")
    print(f"1. drops of the velocity modifier: {total['drops']}, with a player_hurt 0-{cr.HIT_CAUSE_TICKS} ticks "
          f"before: {total['drops_with_hurt']}, without: {total['drops_without_hurt']}")
    print(f"   ticks from the player_hurt to the drop: {dict(sorted(lag.items()))}")
    print(f"   what hurt: {dict(causes.most_common())}")
    print(f"2. ground ticks with the modifier below 1: {total['cap ticks']}, speed at or under modifier x max speed: "
          f"{total['cap at or under']}, over: {total['cap over']} (left out: no measured max speed "
          f"{total['cap no measured max speed']}, no networked velocity {total['cap no networked velocity']})")
    print(f"   hits whose new cap is under the speed before: cut on the drop's tick {total['cut cut on the drop tick']}, "
          f"not yet {total['cut not yet']}")
    print("3. player_hurt events, by what hurt and what followed:")
    for k, v in sorted(hurts.items()):
        print(f"   {k}: {v}")
    print("4. accurate first shots of bursts, and those whose stop was a hit's (\"tagged\"):")
    for category, counts in sorted(by_category.items()):
        n, tagged = counts["accurate first shots"], counts["tagged"]
        print(f"   {category}: {tagged} of {n} ({100 * tagged / n:.1f}%)" if n else f"   {category}: none")
    all_n = sum(c["accurate first shots"] for c in by_category.values())
    all_tagged = sum(c["tagged"] for c in by_category.values())
    print(f"   all: {all_tagged} of {all_n} ({100 * all_tagged / all_n:.1f}%)")

    if args.json:
        Path(args.json).write_text(json.dumps({
            "about": "Hits (tagging) measured from demos by tools/measure_hits.py: what drops the velocity modifier, "
                     "what it does to the speed, and how often an accurate first shot's stop was a hit's. See "
                     "docs/validation.md, finding 37.",
            "demos": results,
        }, indent=2) + "\n", encoding="utf-8", newline="\n")
    if args.examples:
        with open(args.examples, "w", newline="", encoding="utf-8") as handle:
            w = csv.writer(handle, lineterminator="\n")
            w.writerow(["demo", "shot_tick", "steamid", "ticks_accurate_before", "hit_tick"])
            w.writerows(sorted(examples))
    ok = total["drops_without_hurt"] == 0 and total["cap over"] <= total["cap ticks"] * MAX_CAP_OVER_SHARE
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())

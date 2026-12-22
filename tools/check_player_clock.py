"""check_player_clock.py <reference.csv> <hud-ticks csv> [<shots.csv> [<frames csv>]] [--off <hud-ticks csv>]
                      [--may-not-follow]

The exit code is 1 when a value the panel shows on the player's tick isn't the reference's on enough rows (TARGETS),
or when it never followed the player's clock (0 with --may-not-follow: a run without TrueView).

"picture" puts the panel's tick against the player's position on the same frame (the log's x, y). hud-drawn.csv can't:
it has one row per network tick, often from a later frame than the log's (finding 70).
"""
import collections
import csv
import math
import sys

SLOWED_TOLERANCE = 0.0002
TARGETS = {"speed": 0.99, "keys": 0.99, "ground": 0.999, "slowed": 0.99, "ground read": 0.99, "reference": 0.99}
Death = collections.namedtuple("Death", "first_dead_tick last_alive_tick")


def load_reference(path):
    ref = {}
    with open(path, newline="", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            ref[(r["steamid"], int(r["tick"]))] = r
    return ref


def speed_of(r):
    return math.hypot(float(r["vx"]), float(r["vy"]))


def best_offset(pairs, ref, tolerance=0.01):
    counts = collections.Counter()
    total = 0
    for steamid, tick, speed in pairs:
        if speed < 5:
            continue
        total += 1
        for d in range(-12, 13):
            r = ref.get((steamid, tick + d))
            if r is not None and abs(speed_of(r) - speed) <= tolerance:
                counts[d] += 1
    if not counts:
        return None, 0, total
    d, n = counts.most_common(1)[0]
    return d, n, total


def verdict_lines(checks):
    failed = []
    for name, target in TARGETS.items():
        good, bad = checks[f"{name} ok"], checks[f"{name} off"]
        if good + bad and good < target * (good + bad):
            failed.append(name)
            yield f"FAIL        {name}: {100 * good / (good + bad):.2f}% of {good + bad}, target {100 * target:.1f}%"
    if not failed:
        yield "PASS        " + ", ".join(name for name in TARGETS if checks[f"{name} ok"])


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    off_path = None
    if "--off" in sys.argv:
        i = sys.argv.index("--off")
        off_path = sys.argv[i + 1]
        del sys.argv[i:i + 2]
    may_not_follow = "--may-not-follow" in sys.argv
    if may_not_follow:
        sys.argv.remove("--may-not-follow")
    ref = load_reference(sys.argv[1])
    with open(sys.argv[2], newline="", encoding="utf-8", errors="replace") as f:
        all_rows = list(csv.DictReader(f))
    rows = [r for r in all_rows
            if r["paused"] == "0" and r["skipping"] == "0" and r["alive"] == "1" and r["keys_tick"] not in ("", "-1")]
    deaths = collections.defaultdict(list)
    before = {}
    for r in all_rows:
        if r["paused"] != "0" or r["skipping"] != "0":
            continue
        last = before.get(r["steamid"])
        if last is not None and last["alive"] == "1" and r["alive"] == "0":
            deaths[r["steamid"]].append(Death(int(r["demo_tick"]), int(last["demo_tick"])))
        before[r["steamid"]] = r
    if not rows or "panel_tick" not in rows[0]:
        print("no rows with the player clock's columns")
        return 1
    following = [r for r in rows if r["panel_tick"] not in ("", "-1")]
    print(f"following   {len(following)} of {len(rows)} rows ({100 * len(following) / len(rows):.1f}%)")
    if not following:
        if may_not_follow:
            return 0
        print("FAIL        never followed the player's clock")
        return 1

    live_d, live_n, live_total = best_offset(
        ((r["steamid"], int(r["demo_tick"]), float(r["speed"])) for r in rows if r["speed"] != ""), ref)
    if live_d is None:
        print("FAIL        no moving row matches the reference")
        return 1
    print(f"live        speed matches the reference at demo tick {live_d:+d} on {live_n} of {live_total} moving rows")

    steady = collections.Counter(int(r["keys_tick"]) - int(r["demo_tick"]) for r in rows).most_common(1)[0][0]
    leads = collections.Counter()
    off = held = 0
    for r in following:
        leads[int(r["player_tick"]) - int(r["keys_tick"])] += 1
        r["shown"] = int(r["player_tick"]) - steady
        if int(r["panel_tick"]) == r["shown"]:
            continue
        panel, demo = int(r["panel_tick"]), int(r["demo_tick"])
        death = next((d for d in deaths[r["steamid"]] if d.first_dead_tick > demo), None)
        if death is not None and panel == death.last_alive_tick and death.first_dead_tick - demo <= 32:
            held += 1
            r["shown"] = panel
        else:
            off += 1
    print(f"lead        panel tick = player tick - {steady} on {len(following) - off - held} of {len(following)} rows, "
          f"held on the life's last tick before the death shows on {held}, numbered otherwise {off}; "
          f"player tick less the tick shown " + ", ".join(f"{k:+d}: {n}" for k, n in sorted(leads.items())))

    checks = collections.Counter()
    misses = collections.defaultdict(list)
    for r in following:
        at = ref.get((r["steamid"], r["shown"] + live_d))
        if at is None:
            checks["reference off"] += 1
            continue
        checks["reference ok"] += 1
        moving = speed_of(at) >= 5
        speed_ok = abs(speed_of(at) - float(r["panel_speed"])) <= 0.01
        keys_ok = int(r["panel_buttons"] or 0) == int(at["buttons"] or 0)
        ground = 0 if at["airborne"] == "1" else 1
        is_ground_read = r["panel_on_ground"] in ("0", "1")
        checked = [("speed", speed_ok), ("keys", keys_ok), ("ground read", is_ground_read)]
        if is_ground_read:
            checked.append(("ground", int(r["panel_on_ground"]) == ground))
        if r.get("panel_modifier") not in (None, "") and at.get("velocity_modifier") not in (None, ""):
            shown, real = float(r["panel_modifier"]), float(at["velocity_modifier"])
            if shown < 1 or real < 1:
                checked.append(("slowed", abs(shown - real) <= SLOWED_TOLERANCE))
        for name, ok in checked:
            checks[f"{name} ok" if ok else f"{name} off"] += 1
            if not ok and len(misses[name]) < 5:
                misses[name].append(f"{r['demo_tick']}->{r['shown']}")
        if moving:
            checks["moving speed ok" if speed_ok else "moving speed off"] += 1
    for name in ("speed", "moving speed", "keys", "ground read", "ground", "slowed"):
        good, bad = checks[f"{name} ok"], checks[f"{name} off"]
        if good + bad:
            print(f"values      {name}: {good} of {good + bad}" + (f", off at {' '.join(misses[name])}" if bad and
                                                                    name in misses else ""))
    if checks["reference off"]:
        print(f"values      {checks['reference off']} rows without a reference tick")

    check_picture(ref, following, live_d)
    if len(sys.argv) > 3:
        check_bursts(following, sys.argv[3], live_d)
    if len(sys.argv) > 4:
        check_glide(sys.argv[4])
    if off_path:
        check_off(following, off_path)
    lines = list(verdict_lines(checks))
    print("\n".join(lines))
    return 1 if lines[0].startswith("FAIL") else 0


def check_off(following, off_path):
    off = {}
    with open(off_path, newline="", encoding="utf-8", errors="replace") as f:
        for r in csv.DictReader(f):
            if (r["paused"] == "0" and r["skipping"] == "0" and r["alive"] == "1" and
                    r["keys_tick"] not in ("", "-1")):
                off.setdefault((r["steamid"], int(r["demo_tick"])), r)
    checks = collections.Counter()
    misses = collections.defaultdict(list)
    for r in following:
        p = r["shown"]
        o = off.get((r["steamid"], p))
        if o is None:
            checks["missing"] += 1
            continue
        tests = [("speed", abs(float(o["speed"]) - float(r["panel_speed"])) <= 0.01)]
        if o["buttons_valid"] == "1":
            tests.append(("keys", int(o["buttons"] or 0) == int(r["panel_buttons"] or 0)))
        if o["on_ground"] in ("0", "1") and r["panel_on_ground"] in ("0", "1"):
            tests.append(("ground", o["on_ground"] == r["panel_on_ground"]))
        if o["velocity_modifier"] not in ("", "-1") and r.get("panel_modifier") not in (None, ""):
            shown, real = float(r["panel_modifier"]), float(o["velocity_modifier"])
            if shown < 1 or real < 1:
                tests.append(("slowed", abs(shown - real) <= SLOWED_TOLERANCE))
        for name, ok in tests:
            checks[(name, ok)] += 1
            if not ok and len(misses[name]) < 5:
                misses[name].append(f"{r['demo_tick']}->{p}")
    print(f"off values  {len(following) - checks['missing']} rows on ticks the TrueView-off run has")
    for name in ("speed", "keys", "ground", "slowed"):
        good, bad = checks[(name, True)], checks[(name, False)]
        if good + bad:
            print(f"off values  {name}: {good} of {good + bad}" + (f", off at {' '.join(misses[name])}" if bad else ""))

    ticks = {(r["steamid"], r["shown"]) for r in following}
    on_bursts = {(r["steamid"], int(r["panel_burst_tick"])): r["panel_burst_verdict"] for r in following
                 if r["panel_burst_tick"] not in ("", "-1")}
    off_bursts = {(k[0], int(o["burst_tick"])): o["burst_verdict"] for k, o in off.items()
                  if k in ticks and o["burst_tick"] not in ("", "-1")}
    both = set(on_bursts) & set(off_bursts)
    same = sum(on_bursts[k] == off_bursts[k] for k in both)
    print(f"off bursts  {len(on_bursts)} with TrueView, {len(off_bursts)} without; {len(both)} in both, {same} with the "
          f"same verdict")

    path = collections.defaultdict(dict)
    for (steamid, tick), o in off.items():
        path[steamid][tick] = (float(o["x"]), float(o["y"]))
    pictured = collections.Counter()
    for r in following:
        p = r["shown"]
        o = off.get((r["steamid"], p))
        if o is None or float(o["speed"]) < 50:
            continue
        x, y = float(r["x"]), float(r["y"])
        hit = [k for k in range(-12, 13) if (q := path[r["steamid"]].get(p + k)) and abs(q[0] - x) < .01 and
               abs(q[1] - y) < .01]
        pictured[-hit[0] if len(hit) == 1 else "unmatched"] += 1
    total = sum(pictured.values())
    if total:
        print(f"off picture {total} moving rows, panel tick less the position on its frame: " +
              ", ".join(f"{k}: {100 * n / total:.1f}%" for k, n in pictured.most_common(6)))


def check_glide(frames_path):
    with open(frames_path, newline="", encoding="utf-8", errors="replace") as f:
        rows = [r for r in csv.DictReader(f) if r["paused"] == "0" and r.get("panel_tick") not in (None, "", "-1")]
    within = steps = late = 0
    for a, b in zip(rows, rows[1:]):
        if a["steamid"] != b["steamid"]:
            continue
        ta, tb = int(a["panel_tick"]), int(b["panel_tick"])
        if tb == ta:
            within += float(b["panel_fraction"]) < float(a["panel_fraction"]) - 1e-6
        elif tb == ta + 1:
            steps += 1
            late += float(a["panel_fraction"]) >= 0.75
    print(f"glide       {len(rows)} slow-motion frames following: the fraction fell within a tick {within} times; "
          f"{late} of {steps} steps to the next tick came at 0.75 or later")


def check_bursts(following, shots_path, live_d):
    shots = set()
    with open(shots_path, newline="", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            if r["source"] == "fire_bullets":
                shots.add((r["steamid"], int(r["tick"])))
    bursts = {(r["steamid"], int(r["panel_burst_tick"])) for r in following if r["panel_burst_tick"] not in ("", "-1")}
    on_shot = sum((steamid, tick + live_d) in shots for steamid, tick in bursts)
    print(f"bursts      {on_shot} of {len(bursts)} shot-row bursts start on a reference shot of the player")


def check_picture(ref, following, live_d):
    pictured = collections.Counter()
    for row in following:
        panel_ref = row["shown"] + live_d
        here = ref.get((row["steamid"], panel_ref))
        if here is None or speed_of(here) < 50:
            continue
        x, y = float(row["x"]), float(row["y"])
        hit = [k for k in range(-12, 13)
               if (p := ref.get((row["steamid"], panel_ref + k))) and abs(float(p["x"]) - x) < .01
               and abs(float(p["y"]) - y) < .01]
        pictured[hit[0] if len(hit) == 1 else "unmatched"] += 1
    total = sum(pictured.values())
    if total:
        print(f"picture     {total} moving rows, panel tick less the position on its frame: " +
              ", ".join(f"{-k if isinstance(k, int) else k}: {100 * n / total:.1f}%" for k, n in pictured.most_common(6)))


if __name__ == "__main__":
    sys.exit(main())

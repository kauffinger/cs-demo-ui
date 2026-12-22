#!/usr/bin/env python3
"""Turns the shot report's duels into a watch list the HUD plugin plays: per duel, jump to a few seconds before it,
spectate the player and slow down around their first shot.

  python -I tools/watch_list.py ../reports/video1.json --player Me --first over --result lost

The manifest is the shot report's. Filters on the player's duels, each any by default:

  --first accurate|recovering|at_limit|borderline|over|any
                                         their first shot of the duel (over: over the line or in the air)
  --result won|lost|any                  who got the kill ("won"/"lost" drop duels without a kill)
  --opened yes|no|any                    whether they fired first
  --weapons rifle|pistol|smg|sniper|...  their first shot's weapon category
  --demo NAME                            only these demos (file names without .dem; repeatable)

Output goes to <out>/watch/<name>/: hard links to the demos (or copies), each with the <demo>.dem.json the plugin
plays, list.csv and README.txt. Drag a demo from there onto hud-launcher.exe. The originals get no .json.

Ticks are the server's; the demo's own run a few ticks ahead, which --before covers.
"""

import argparse
import json
import os
import shutil
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import shot_report  # noqa: E402

SLOW_LEAD_SECONDS = 0.4
SLOW_TAIL_SECONDS = 0.25

ORDER = {"reset": 0, "goto": 1, "spec_mode": 2, "spec_player": 3, "slow": 4, "pause": 5, "unslow": 6, "end": 7}


def build_actions(clips, tick_rate, before=3.0, after=2.0, slowmo=0.25, pause=False):
    lead, tail = round(before * tick_rate), round(after * tick_rate)
    slow_lead, slow_tail = round(SLOW_LEAD_SECONDS * tick_rate), round(SLOW_TAIL_SECONDS * tick_rate)
    actions = []
    unbroken_stretches = []
    stretch_clips = []
    for clip in sorted(clips, key=lambda c: c["start"]):
        w0, w1 = max(1, clip["start"] - lead), clip["end"] + tail
        if unbroken_stretches and w0 <= unbroken_stretches[-1][1]:
            unbroken_stretches[-1][1] = max(unbroken_stretches[-1][1], w1)
            stretch_clips[-1].append(clip)
        else:
            unbroken_stretches.append([w0, w1])
            stretch_clips.append([clip])

    slow = []
    for (w0, _), stretch in zip(unbroken_stretches, stretch_clips):
        previous = None
        for clip in sorted(stretch, key=lambda c: c["shot"]):
            if previous is None:
                spec_tick = w0
            elif previous["end"] < clip["shot"]:
                spec_tick = max(w0, previous["end"])
            else:
                spec_tick = max(previous["shot"] + 1, clip["shot"] - slow_lead)
            if previous is None or previous["slot"] != clip["slot"]:
                actions.append((spec_tick, ORDER["spec_mode"], "spec_mode 1"))
                actions.append((spec_tick, ORDER["spec_player"], f"spec_player {clip['slot']}"))
            if slowmo and slowmo != 1:
                a, b = max(w0, clip["shot"] - slow_lead), clip["shot"] + slow_tail
                if slow and a <= slow[-1][1]:
                    slow[-1][1] = max(slow[-1][1], b)
                else:
                    slow.append([a, b])
            if pause:
                actions.append((clip["shot"] + 1, ORDER["pause"], "demo_pause"))
            previous = clip

    for a, b in slow:
        actions.append((a, ORDER["slow"], f"demo_timescale {slowmo:g}"))
        actions.append((b, ORDER["unslow"], "demo_timescale 1"))
    for k, (w0, _) in enumerate(unbroken_stretches):
        jump_from = 1 if k == 0 else unbroken_stretches[k - 1][1]
        if k > 0:
            actions.append((jump_from, ORDER["reset"], "demo_timescale 1"))
        actions.append((jump_from, ORDER["goto"], f"demo_gototick {w0}"))
    if unbroken_stretches:
        actions.append((unbroken_stretches[-1][1], ORDER["reset"], "demo_timescale 1"))
        actions.append((unbroken_stretches[-1][1], ORDER["end"], "demo_pause"))

    actions.sort(key=lambda a: (a[0], a[1]))
    return [{"tick": tick, "cmd": cmd} for tick, _, cmd in actions]


def side_of(duel, steamids):
    if duel["a_steamid"] in steamids:
        return "a"
    if duel["b_steamid"] in steamids:
        return "b"
    return None


def select(duels, steamids, first="any", result="any", opened="any", weapons="any", demos=None):
    chosen = []
    for duel in duels:
        side = side_of(duel, steamids)
        if side is None or (demos and duel["demo"] not in demos):
            continue
        p = side + "_first_"
        state = shot_report.state_class(shot_report.row_state(duel, p))
        if first != "any" and state != first:
            continue
        if weapons != "any" and duel[p + "category"] != weapons:
            continue
        if opened != "any" and (side == "a") != (opened == "yes"):
            continue
        won = duel["winner"] == side
        lost = duel["winner"] not in ("", side)
        if (result == "won" and not won) or (result == "lost" and not lost):
            continue
        chosen.append(dict(duel, side=side))
    return chosen


def clip_for(duel, pov):
    mine, theirs = duel["side"], "b" if duel["side"] == "a" else "a"
    shot = duel[mine + "_first_shot_tick"] or duel["a_first_shot_tick"]
    watched = mine if pov == "player" else theirs
    return {"start": int(duel["start_tick"]), "end": int(duel["end_tick"]), "shot": int(shot),
            "slot": int(duel[watched + "_slot"])}


def link_demo(source, target):
    if target.exists():
        if target.stat().st_size == source.stat().st_size:
            return "kept"
        target.unlink()
    try:
        os.link(source, target)
        return "linked"
    except OSError:
        shutil.copy2(source, target)
        return "copied"


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("manifest")
    parser.add_argument("--player", required=True, help="a name from the manifest's players, or a Steam ID")
    parser.add_argument("--first", choices=[*shot_report.STATE_CLASSES, "any"], default="any")
    parser.add_argument("--result", choices=["won", "lost", "any"], default="any")
    parser.add_argument("--opened", choices=["yes", "no", "any"], default="any")
    parser.add_argument("--weapons", default="any", help="rifle, pistol, smg, sniper, shotgun, machinegun or any")
    parser.add_argument("--demo", action="append", help="only this demo (file name without .dem); repeatable")
    parser.add_argument("--pov", choices=["player", "opponent"], default="player", help="whom to spectate")
    parser.add_argument("--before", type=float, default=3.0, help="seconds before each duel (default 3)")
    parser.add_argument("--after", type=float, default=2.0, help="seconds after it (default 2)")
    parser.add_argument("--slowmo", type=float, default=0.25, help="speed around the shot, 1 for none (default 0.25)")
    parser.add_argument("--pause", action="store_true", help="pause right after the player's first shot")
    parser.add_argument("--name", help="folder name under <out>/watch (default from the filters)")
    args = parser.parse_args(argv)

    manifest = shot_report.load_manifest(args.manifest)
    out = manifest["out"]
    shot_report.build_tool()
    shot_report.ensure_tables(manifest["groups"], out, 3, False)
    _, duels, metas = shot_report.load_tables(manifest["groups"], out)

    named = {p["label"].lower(): p["steamids"] for p in manifest["players"]}
    steamids = set(named.get(args.player.lower(), [args.player]))
    chosen = select(duels, steamids, args.first, args.result, args.opened, args.weapons,
                    set(args.demo) if args.demo else None)
    if not chosen:
        print("No duel matches.")
        return 1

    paths = {d.stem: d for g in manifest["groups"] for d in g["demos"]}
    rates = {Path(m["demo"]).stem: m["tick_rate"] for m in metas}
    name = args.name or shot_report.slug("-".join(
        [args.player, args.first, args.result] + ([args.weapons] if args.weapons != "any" else [])))
    folder = out / "watch" / name
    folder.mkdir(parents=True, exist_ok=True)

    by_demo = {}
    for duel in chosen:
        by_demo.setdefault(duel["demo"], []).append(duel)

    listing = []
    for demo, items in sorted(by_demo.items()):
        source = paths[demo]
        how = link_demo(source, folder / source.name)
        items.sort(key=lambda d: int(d["start_tick"]))
        actions = build_actions([clip_for(d, args.pov) for d in items], rates[demo], args.before, args.after,
                                args.slowmo, args.pause)
        (folder / (source.name + ".json")).write_text(json.dumps([{"actions": actions}], indent=2) + "\n",
                                                      encoding="utf-8", newline="\n")
        print(f"{demo}: {len(items)} duel(s), demo {how}")
        for d in items:
            side = d["side"]
            other = "b" if side == "a" else "a"
            p = side + "_first_"
            listing.append({
                "demo": demo, "round": d["round"], "start_tick": d["start_tick"], "end_tick": d["end_tick"],
                "player": d[side + "_name"], "opponent": d[other + "_name"],
                "fired_first": "yes" if side == "a" else "no",
                "first_shot": shot_report.state_class(shot_report.row_state(d, p)) or "didn't fire",
                "weapon": d[p + "weapon"], "ms_too_early": d[p + "ms_too_early"], "kept_moving": d[p + "kept_moving"],
                "result": "won" if d["winner"] == side else ("lost" if d["winner"] else d["ended"]),
                "distance_m": d["distance_m"],
            })
    shot_report.write_rows(folder / "list.csv", listing)
    (folder / "README.txt").write_text(
        f"Watch list: {args.player}, first shot {args.first}, result {args.result}, opened {args.opened}, "
        f"weapons {args.weapons}. {len(chosen)} duel(s), in list.csv.\n\n"
        "Drag a .dem from this folder onto hud-launcher.exe. The plugin follows the .dem.json next to it: it jumps\n"
        f"to {args.before:g} s before each duel, spectates the {args.pov}, plays the first shot at {args.slowmo:g}x"
        + (", pauses after it (resume with the demo controls, Shift+F2)" if args.pause else "")
        + ", and pauses at the end of the last duel.\n"
        "The .dem files here are hard links (or copies) of the originals; deleting this folder doesn't touch them.\n",
        encoding="utf-8", newline="\n")
    print(f"{len(chosen)} duel(s) in {len(by_demo)} demo(s) -> {folder}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

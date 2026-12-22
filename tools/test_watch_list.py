import unittest

import watch_list

ME, YOU = "76561198000000001", "76561198000000002"


def ticks_of(actions, prefix):
    return [a["tick"] for a in actions if a["cmd"].startswith(prefix)]


class Actions(unittest.TestCase):
    def test_two_separate_duels(self):
        clips = [{"start": 1000, "end": 1100, "shot": 1010, "slot": 3},
                 {"start": 5000, "end": 5050, "shot": 5020, "slot": 3}]
        actions = watch_list.build_actions(clips, 64, before=3, after=2, slowmo=0.25)
        cmds = [(a["tick"], a["cmd"]) for a in actions]
        self.assertEqual(cmds[0], (1, "demo_gototick 808"))
        self.assertIn((808, "spec_player 3"), cmds)
        self.assertIn((1010 - 26, "demo_timescale 0.25"), cmds)
        self.assertIn((1010 + 16, "demo_timescale 1"), cmds)
        i = cmds.index((1228, "demo_gototick 4808"))
        self.assertEqual(cmds[i - 1], (1228, "demo_timescale 1"))
        self.assertIn((4808, "spec_player 3"), cmds)
        self.assertEqual(cmds[-1], (5178, "demo_pause"))
        self.assertEqual([a["tick"] for a in actions], sorted(a["tick"] for a in actions))

    def test_overlapping_duels_play_through(self):
        clips = [{"start": 1000, "end": 1100, "shot": 1010, "slot": 3},
                 {"start": 1150, "end": 1300, "shot": 1160, "slot": 3}]
        actions = watch_list.build_actions(clips, 64, before=3, after=2, slowmo=0.25)
        self.assertEqual(ticks_of(actions, "demo_gototick"), [1])
        self.assertEqual(ticks_of(actions, "spec_player"), [808])
        self.assertEqual(ticks_of(actions, "demo_timescale 0.25"), [984, 1134])

    def test_a_duel_inside_another_is_watched_at_its_own_shot(self):
        clips = [{"start": 1000, "end": 2000, "shot": 1100, "slot": 3},
                 {"start": 1300, "end": 1400, "shot": 1350, "slot": 5}]
        actions = watch_list.build_actions(clips, 64, before=3, after=2, slowmo=0.25)
        self.assertIn({"tick": 1350 - 26, "cmd": "spec_player 5"}, actions)
        self.assertEqual(ticks_of(actions, "spec_player"), [808, 1350 - 26])

        clips = [{"start": 1000, "end": 2000, "shot": 1350, "slot": 3},
                 {"start": 1050, "end": 1200, "shot": 1100, "slot": 5}]
        actions = watch_list.build_actions(clips, 64, before=3, after=2, slowmo=0.25)
        players = [(a["tick"], a["cmd"]) for a in actions if a["cmd"].startswith("spec_player")]
        self.assertEqual(players, [(808, "spec_player 5"), (1200, "spec_player 3")])

    def test_close_shots_merge_slow_motion(self):
        clips = [{"start": 1000, "end": 1020, "shot": 1010, "slot": 3},
                 {"start": 1015, "end": 1100, "shot": 1030, "slot": 5}]
        actions = watch_list.build_actions(clips, 64, before=3, after=2, slowmo=0.25)
        self.assertEqual(ticks_of(actions, "demo_timescale 0.25"), [984])
        self.assertEqual([a for a in actions if a["cmd"] == "demo_timescale 1"][0]["tick"], 1030 + 16)
        self.assertIn({"tick": 1020, "cmd": "spec_player 5"}, actions)

    def test_pause_and_no_slow_motion(self):
        clips = [{"start": 1000, "end": 1100, "shot": 1010, "slot": 3}]
        actions = watch_list.build_actions(clips, 64, slowmo=1, pause=True)
        self.assertEqual([a for a in actions if a["cmd"].startswith("demo_timescale")],
                         [{"tick": 1100 + 128, "cmd": "demo_timescale 1"}])
        self.assertIn({"tick": 1011, "cmd": "demo_pause"}, actions)


def duel(a, b, a_state, winner, demo="d1", b_state=("accurate", "0", "under_line"), category="rifle", source="speed"):
    row = {"demo": demo, "winner": winner, "start_tick": "100", "end_tick": "150", "ended": "kill"}
    for side, sid, state in (("a", a, a_state), ("b", b, b_state)):
        row.update({f"{side}_steamid": sid, f"{side}_name": sid[-1], f"{side}_slot": "2" if side == "a" else "7",
                    f"{side}_first_shot_tick": "110" if side == "a" else "112",
                    f"{side}_first_verdict": state[0], f"{side}_first_borderline": state[1],
                    f"{side}_first_band": state[2], f"{side}_first_category": category,
                    f"{side}_first_verdict_source": source})
    return row


class Select(unittest.TestCase):
    def setUp(self):
        moving = ("moving", "0", "fast")
        self.duels = [
            duel(ME, YOU, moving, "b"),
            duel(ME, YOU, ("accurate", "0", "under_line"), "a"),
            duel(YOU, ME, moving, "b", b_state=moving),
            duel(YOU, "76561198000000003", moving, "b"),
            duel(ME, YOU, moving, "", demo="d2"),
        ]

    def test_filters(self):
        mine = {ME}
        self.assertEqual(len(watch_list.select(self.duels, mine)), 4)
        over_lost = watch_list.select(self.duels, mine, first="over", result="lost")
        self.assertEqual(len(over_lost), 1)
        self.assertEqual(over_lost[0]["side"], "a")
        self.assertEqual(len(watch_list.select(self.duels, mine, first="over", result="won")), 1)
        self.assertEqual(len(watch_list.select(self.duels, mine, opened="no")), 1)
        self.assertEqual(len(watch_list.select(self.duels, mine, demos={"d2"})), 1)
        self.assertEqual(len(watch_list.select(self.duels, mine, weapons="pistol")), 0)

    def test_first_shots_are_the_reports_openers(self):
        duels = [
            duel(ME, YOU, ("accurate", "1", "under_line"), "a", source="fb"),
            duel(ME, YOU, ("accurate", "1", "under_line"), "a"),
            duel(ME, YOU, ("recovering", "0", "under_line"), "b", source="fb"),
            duel(ME, YOU, ("in_air", "0", "in_air"), "b"),
        ]
        picked = {first: len(watch_list.select(duels, {ME}, first=first))
                  for first in ("accurate", "borderline", "recovering", "over")}
        self.assertEqual(picked, {"accurate": 1, "borderline": 1, "recovering": 1, "over": 1})

    def test_clip_spectates_the_player_or_the_opponent(self):
        chosen = watch_list.select(self.duels, {ME}, opened="no")[0]
        self.assertEqual(watch_list.clip_for(chosen, "player"), {"start": 100, "end": 150, "shot": 112, "slot": 7})
        self.assertEqual(watch_list.clip_for(chosen, "opponent")["slot"], 2)

    def test_a_player_who_didnt_fire_slows_down_at_the_duels_first_shot(self):
        chosen = watch_list.select(self.duels, {ME}, opened="no")[0]
        chosen["b_first_shot_tick"] = ""
        self.assertEqual(watch_list.clip_for(chosen, "player")["shot"], 110)


if __name__ == "__main__":
    unittest.main()

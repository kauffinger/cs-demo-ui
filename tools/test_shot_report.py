import json
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import shot_report

ME, YOU = "76561198000000001", "76561198000000002"


def burst(group="G", steamid=ME, verdict="accurate", borderline="0", band="under_line", hit="0", category="rifle",
          early="", kept="0", source="speed", punched=""):
    return {"group": group, "steamid": steamid, "name": "me" if steamid == ME else "you", "verdict": verdict,
            "borderline": borderline, "band": band, "hit": hit, "category": category, "ms_too_early": early,
            "kept_moving": kept, "verdict_source": source, "punched": punched}


def duel(group="G", a=ME, b=YOU, a_state=("accurate", "0", "under_line"), b_state=("accurate", "0", "under_line"),
         winner="a", a_on="", b_on="", response="200.0", category="rifle"):
    row = {"group": group, "winner": winner, "b_response_ms": response}
    for side, sid, state, on in (("a", a, a_state, a_on), ("b", b, b_state, b_on)):
        row.update({f"{side}_steamid": sid, f"{side}_name": sid[-1], f"{side}_first_verdict": state[0],
                    f"{side}_first_borderline": state[1], f"{side}_first_band": state[2],
                    f"{side}_first_category": category if state[0] else "",
                    f"{side}_first_verdict_source": "speed" if state[0] else "", f"{side}_on_target_ms": on})
    return row


MOVING = ("moving", "0", "fast")


class States(unittest.TestCase):
    def test_states(self):
        self.assertEqual(shot_report.shot_state("accurate", "0", "under_line", "speed"), "accurate")
        self.assertEqual(shot_report.shot_state("accurate", "1", "under_line", "speed"), "borderline")
        self.assertEqual(shot_report.shot_state("moving", "1", "to_walk", "speed"), "borderline")
        self.assertEqual(shot_report.shot_state("moving", "0", "to_walk", "speed"), "to_walk")
        self.assertEqual(shot_report.shot_state("in_air", "0", "in_air", "speed"), "in_air")
        self.assertEqual(shot_report.shot_state("at_limit", "0", "at_limit", "speed"), "at_limit")
        self.assertEqual(shot_report.shot_state("at_limit", "1", "at_limit", "speed"), "at_limit")
        self.assertIsNone(shot_report.shot_state("", "0", "", ""))

    def test_a_duel_side_is_read_with_its_source(self):
        row = {"b_first_verdict": "accurate", "b_first_borderline": "1", "b_first_band": "under_line",
               "b_first_verdict_source": "fb"}
        self.assertEqual(shot_report.row_state(row, "b_first_"), "accurate")

    def test_state_classes(self):
        self.assertEqual(shot_report.STATE_CLASSES, ["accurate", "recovering", "at_limit", "borderline", "over"])
        self.assertEqual(shot_report.state_class("in_air"), "over")
        self.assertIsNone(shot_report.state_class(None))

    def test_game_record_states(self):
        self.assertEqual(shot_report.shot_state("accurate", "1", "under_line", "fb"), "accurate")
        self.assertEqual(shot_report.shot_state("moving", "1", "to_walk", "fb"), "to_walk")
        self.assertEqual(shot_report.shot_state("accurate", "1", "under_line", "speed"), "borderline")
        self.assertEqual(shot_report.shot_state("recovering", "0", "under_line", "fb"), "recovering")
        self.assertEqual(shot_report.shot_state("recovering", "1", "under_line", "speed"), "recovering")
        self.assertNotIn("recovering", shot_report.OVER)

    def test_the_go_tools_words(self):
        go = "\n".join(p.read_text(encoding="utf-8") for p in sorted(shot_report.GO_SOURCE.glob("*.go"))
                       if not p.name.endswith("_test.go"))
        words = set(shot_report.STATES) | {c for _, _, categories in shot_report.FILTERS for c in categories} | {
            shot_report.RECORD_SOURCE, shot_report.RECORD_SHOTS}
        for word in sorted(words):
            self.assertIn(f'"{word}"', go, word)
        self.assertIsInstance(shot_report.format_version(), int)

    def test_bins(self):
        self.assertEqual(shot_report.bin_label(15.6, shot_report.EARLY_BINS), "1 tick")
        self.assertEqual(shot_report.bin_label(31.2, shot_report.EARLY_BINS), "2 ticks")
        self.assertEqual(shot_report.bin_label(46.9, shot_report.EARLY_BINS), "3 ticks")
        self.assertEqual(shot_report.bin_label(500.0, shot_report.EARLY_BINS), "13-32 ticks")
        self.assertEqual(shot_report.bin_label(0.0, shot_report.ON_TARGET_BINS), "flick")
        self.assertEqual(shot_report.bin_label(2000.0, shot_report.ON_TARGET_BINS), "over 500 ms")
        self.assertEqual(shot_report.bin_label(125.0, shot_report.RESPONSE_BINS), "up to 125 ms")


class Aggregate(unittest.TestCase):
    def setUp(self):
        self.bursts = [
            burst(hit="1"),
            burst(),
            burst(verdict="moving", band="fast", early="31.2"),
            burst(verdict="moving", band="full", kept="1"),
            burst(verdict="moving", band="to_walk"),
            burst(borderline="1"),
            burst(verdict="at_limit", band="at_limit", hit="1"),
            burst(category="pistol", verdict="moving", band="fast", early="15.6"),
            burst(group="H", steamid=YOU, hit="1"),
        ]
        self.duels = [
            duel(winner="a", a_on="0.0"),
            duel(a_state=MOVING, winner="b"),
            duel(a_state=MOVING, winner="a"),
            duel(a=YOU, b=ME, a_state=("accurate", "0", "under_line"), b_state=MOVING, winner="a", response="600.0"),
            duel(winner="", b_state=("", "", "")),
        ]
        players = [{"label": "Me", "steamids": [ME]}]
        self.stats = shot_report.aggregate(self.bursts, self.duels, ["G", "H"], players)

    def row(self, label, key="rifle"):
        return next(r for r in self.stats[key]["rows"] if r["label"] == label)

    def test_states_and_hits(self):
        g = self.row("G")
        self.assertEqual(g["bursts"], 7)
        self.assertEqual(g["states"]["accurate"]["n"], 2)
        self.assertEqual(g["states"]["borderline"]["n"], 1)
        self.assertEqual(g["states"]["at_limit"]["n"], 1)
        self.assertAlmostEqual(g["over_share"], round(3 / 7, 4))
        self.assertAlmostEqual(g["at_limit_share"], round(1 / 7, 4))
        self.assertEqual(g["hit_rate"]["accurate"], {"value": 0.5, "n": 2})
        self.assertEqual(g["hit_rate"]["at_limit"], {"value": 1.0, "n": 1})
        self.assertEqual(g["hit_rate"]["over"], {"value": 0.0, "n": 3})
        self.assertEqual(self.row("G", "all")["bursts"], 8)

    def test_early(self):
        g = self.row("G")
        self.assertEqual(g["early_known"], 2)
        self.assertEqual(g["early_unknown"], 1)
        self.assertEqual(g["early"]["2 ticks"]["n"], 1)
        self.assertEqual(g["early"]["kept moving"]["n"], 1)
        self.assertEqual(g["early_median_ms"], 31.2)

    def test_openers_and_trade(self):
        g = self.row("G")
        self.assertEqual(g["open_win"]["accurate"], {"value": 1.0, "n": 2})
        self.assertEqual(g["open_win"]["over"], {"value": 0.5, "n": 2})
        self.assertEqual(g["trade"]["moving_first"], {"value": 0.5, "n": 2})
        self.assertEqual(g["trade"]["accurate_first"], {"value": 1.0, "n": 1})
        self.assertEqual(g["on_target"]["flick"], {"value": 1.0, "n": 1})
        self.assertEqual(g["response"]["0.5-1 s"], {"value": 0.0, "n": 1})

    def test_named_player(self):
        me = self.row("Me")
        self.assertEqual(me["kind"], "player")
        self.assertEqual(me["bursts"], 7)
        self.assertEqual(me["open_win"]["accurate"]["n"] + me["open_win"]["over"]["n"], 3)
        self.assertEqual(me["duels"], 5)
        players = {p["steamid"]: p for p in self.stats["rifle"]["players"] if p["group"] == "G"}
        self.assertEqual(players[ME]["focus"], "Me")
        self.assertEqual(players[ME]["duels"], 5)
        self.assertAlmostEqual(players[ME]["duel_win"], 2 / 5)

    def test_recovering_and_punched(self):
        bursts = [
            burst(source="fb", punched="1"),
            burst(source="fb", punched="0"),
            burst(source="fb", borderline="1"),
            burst(verdict="recovering", source="fb", hit="1"),
            burst(verdict="moving", band="fast", source="fb", punched="1"),
            burst(verdict="at_limit", band="at_limit"),
        ]
        g = next(r for r in shot_report.aggregate(bursts, [], ["G"], [])["rifle"]["rows"] if r["label"] == "G")
        self.assertEqual(g["states"]["accurate"]["n"], 3)
        self.assertEqual(g["states"]["recovering"]["n"], 1)
        self.assertEqual(g["states"]["borderline"]["n"], 0)
        self.assertEqual(g["accuracy"], {"value": 0.6, "n": 5})
        self.assertAlmostEqual(g["over_share"], round(1 / 6, 4))
        self.assertAlmostEqual(g["recovering_share"], round(1 / 6, 4))
        self.assertEqual(g["hit_rate"]["recovering"], {"value": 1.0, "n": 1})
        self.assertEqual(g["punched"], {"n": 1, "of": 3, "share": round(1 / 3, 4)})
        self.assertIn("recovering", g["open_win"])

    def test_render_keeps_the_json_inside_its_script(self):
        page = shot_report.render("<title>{{TITLE}}</title><script>{{DATA}}</script>",
                                  {"title": "a <b> & c", "names": ["</script><script>alert(1)</script>"]})
        self.assertIn("<title>a &lt;b&gt; &amp; c</title>", page)
        self.assertEqual(page.count("</script>"), 1)
        data = page[page.index("<script>") + 8:page.rindex("</script>")]
        self.assertEqual(json.loads(data)["names"][0], "</script><script>alert(1)</script>")


    def test_a_name_cant_open_a_comment_in_the_script(self):
        # "<!--" then "<script" makes the browser skip the script's own end tag.
        page = shot_report.render("<script>{{DATA}}</script>", {"title": "t", "names": ["<!--<script>"]})
        data = page[page.index("<script>") + 8:page.rindex("</script>")]
        self.assertNotIn("<", data)
        self.assertEqual(json.loads(data)["names"][0], "<!--<script>")


class Tables(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.demo = self.folder / "a" / "match.dem"
        for name in ("a", "b"):
            (self.folder / name).mkdir()
            (self.folder / name / "match.dem").write_bytes(b"demo")
        binary = self.folder / "shotreport.exe"
        binary.write_bytes(b"tool")
        patch = mock.patch.object(shot_report, "GO_BINARY", binary)
        patch.start()
        self.addCleanup(patch.stop)

    def write_meta(self, **meta):
        meta = {"format_version": 7, "demo": str(self.demo), "speed_only": False, **meta}
        (self.folder / "match.meta.json").write_text(json.dumps(meta), encoding="utf-8")

    def test_tables_of_another_demo_or_reading_are_stale(self):
        self.write_meta()
        self.assertFalse(shot_report.stale(self.demo, self.folder, 7, False))
        self.assertTrue(shot_report.stale(self.demo, self.folder, 8, False))
        self.assertTrue(shot_report.stale(self.demo, self.folder, 7, True))
        self.assertTrue(shot_report.stale(self.folder / "b" / "match.dem", self.folder, 7, False))

    def test_two_demos_with_one_name_are_refused(self):
        manifest = self.folder / "report.json"
        groups = [{"label": "G", "demos": ["a/match.dem", "b/match.dem"]}]
        manifest.write_text(json.dumps({"groups": groups}), encoding="utf-8")
        with self.assertRaisesRegex(SystemExit, "match.dem"):
            shot_report.load_manifest(manifest)

    def test_a_name_in_a_csv_isnt_a_formula(self):
        path = self.folder / "rows.csv"
        shot_report.write_rows(path, [{"name": "=1+1", "early": "-12.5", "speed": -3.0, "other": "@me", "plain": "a=b"}])
        self.assertEqual(path.read_text(encoding="utf-8").splitlines()[1], "'=1+1,-12.5,-3.0,'@me,a=b")


if __name__ == "__main__":
    unittest.main()

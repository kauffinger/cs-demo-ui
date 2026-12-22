import csv
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TOOL = Path(__file__).resolve().parent / "check_player_clock.py"
STEAMID = "76561198000000001"
LEAD = 3
REFERENCE = ["steamid", "tick", "vx", "vy", "x", "y", "buttons", "airborne", "velocity_modifier"]
LOG = ["demo_tick", "paused", "skipping", "alive", "steamid", "speed", "keys_tick", "player_tick", "panel_tick",
       "panel_speed", "panel_buttons", "panel_on_ground", "panel_modifier", "panel_burst_tick", "x", "y"]


def speed_at(tick):
    return 5.0 + tick * 37 % 240


def buttons_at(tick):
    return 8 if tick * 13 % 97 < 60 else 1024


def modifier_at(tick):
    return 0.5 if 1100 <= tick < 1120 else 1.0


class CheckPlayerClockTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.reference = Path(folder.name) / "ref.csv"
        self.log = Path(folder.name) / "log.csv"
        self.write(self.reference, REFERENCE, [
            {"steamid": STEAMID, "tick": t, "vx": speed_at(t), "vy": 0, "x": t, "y": 0, "buttons": buttons_at(t),
             "airborne": int(t % 50 == 0), "velocity_modifier": modifier_at(t)} for t in range(900, 1500)])

    def write(self, path, header, rows):
        with open(path, "w", newline="", encoding="utf-8") as f:
            writer = csv.DictWriter(f, header)
            writer.writeheader()
            writer.writerows(rows)

    def rows(self, **changes):
        rows = []
        for tick in range(1000, 1400):
            ahead = tick + LEAD
            row = {"demo_tick": tick, "paused": 0, "skipping": 0, "alive": 1, "steamid": STEAMID,
                   "speed": speed_at(tick), "keys_tick": tick, "player_tick": ahead, "panel_tick": ahead,
                   "panel_speed": speed_at(ahead), "panel_buttons": buttons_at(ahead),
                   "panel_on_ground": int(ahead % 50 != 0), "panel_modifier": modifier_at(ahead),
                   "panel_burst_tick": -1, "x": ahead, "y": 0}
            row.update({name: change(row) for name, change in changes.items()})
            rows.append(row)
        return rows

    def check(self, *options, **changes):
        self.write(self.log, LOG, self.rows(**changes))
        done = subprocess.run([sys.executable, "-I", str(TOOL), str(self.reference), str(self.log), *options],
                              capture_output=True, text=True, encoding="utf-8")
        return done.returncode, done.stdout + done.stderr

    def test_matching_values_pass(self):
        code, output = self.check()
        self.assertEqual(code, 0, output)
        self.assertIn("PASS", output)

    def test_wrong_values_fail(self):
        wrong = {
            "speed": {"panel_speed": lambda r: r["panel_speed"] + 1},
            "keys": {"panel_buttons": lambda r: r["panel_buttons"] ^ 8},
            "ground": {"panel_on_ground": lambda r: 1 - r["panel_on_ground"]},
            "slowed": {"panel_modifier": lambda r: 1.0},
        }
        for name, change in wrong.items():
            with self.subTest(name):
                code, output = self.check(**change)
                self.assertEqual(code, 1, output)
                self.assertRegex(output, rf"FAIL +.*\b{name}\b")

    def test_ground_never_read_fails(self):
        code, output = self.check(panel_on_ground=lambda r: -1)
        self.assertEqual(code, 1, output)
        self.assertRegex(output, r"FAIL +.*ground read")

    def test_a_reference_cut_short_fails(self):
        with open(self.reference, encoding="utf-8") as f:
            lines = f.readlines()[:301]
        self.reference.write_text("".join(lines), encoding="utf-8")
        code, output = self.check()
        self.assertEqual(code, 1, output)

    def test_a_panel_that_never_follows_fails_unless_it_may(self):
        never = {"panel_tick": lambda r: -1}
        self.assertEqual(self.check(**never)[0], 1)
        self.assertEqual(self.check("--may-not-follow", **never)[0], 0)


if __name__ == "__main__":
    unittest.main()

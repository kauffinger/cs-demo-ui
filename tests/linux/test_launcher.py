#!/usr/bin/env python3
"""hud-launcher end to end, against a stand-in CS2, Steam and Steam runtime in a scratch folder.

  python3 tests/linux/test_launcher.py <dist folder> <built stand_in.c>

tools/build.sh runs it in the build container, where no real Steam or CS2 is in sight. It refuses to run where one is.
"""
import hashlib
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

DIST = STAND_IN = None
STEAM_ID = 76561197960265729

GAMEINFO = (
    '"GameInfo"\r\n{\r\n\tFileSystem\r\n\t{\r\n\t\tSearchPaths\r\n\t\t{\r\n'
    "\t\t\tGame\tcsgo\r\n\t\t\tGame\tcore\r\n\t\t}\r\n\t}\r\n}\r\n"
)


def history_name(demo, reader):
    """launcher/core/history_cache.cpp's HistoryFileName, for a path of plain characters."""
    info = demo.stat()
    seconds, nanoseconds = divmod(info.st_mtime_ns, 10**9)
    modified = seconds * 10**7 + nanoseconds // 100
    data = bytearray()
    for character in str(demo).lower():
        data += bytes([ord(character) & 0xff, ord(character) >> 8])
    data += info.st_size.to_bytes(8, "little") + modified.to_bytes(8, "little")
    data += hashlib.sha256(reader.read_bytes()).hexdigest().encode()
    value = 0xcbf29ce484222325
    for byte in data:
        value = ((value ^ byte) * 0x100000001b3) % 2**64
    safe = "".join(c if c.isalnum() and c.isascii() or c in "-_." else "_" for c in demo.stem)[:60]
    return f"{safe}-{value:016x}.hudhist"


def script(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(("#!/bin/sh\n" + text).encode())
    path.chmod(0o755)


def running(name):
    found = []
    for entry in Path("/proc").iterdir():
        try:
            if entry.name.isdigit() and (entry / "comm").read_text().strip() == name and (entry / "cmdline").read_bytes():
                found.append(int(entry.name))
        except OSError:
            pass
    return found


class Launcher(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp(prefix="launcher test "))
        self.started = []
        self.dist = self.root / "dist"
        shutil.copytree(DIST, self.dist)

        self.home = self.root / "home"
        steam = self.home / ".local/share/Steam"
        script(steam / "steamapps/common/SteamLinuxRuntime_sniper/_v2-entry-point",
               '[ -n "$STAND_IN_NO_GAME" ] && exit 0\nwhile [ "$1" != -- ]; do shift; done\nshift\nexec "$@"\n')
        (steam / "config").mkdir(parents=True)
        (steam / "config/loginusers.vdf").write_text(f'"users"\n{{\n"{STEAM_ID}"\n{{\n"AutoLogin" "1"\n}}\n}}\n')
        self.steam = steam

        self.game = self.root / "Counter-Strike Global Offensive"
        self.csgo = self.game / "game/csgo"
        self.bin = self.game / "game/bin/linuxsteamrt64"
        self.csgo.mkdir(parents=True)
        self.bin.mkdir(parents=True)
        self.gameinfo = self.csgo / "gameinfo.gi"
        self.gameinfo.write_bytes(GAMEINFO.encode())
        self.plugin = self.csgo / "cs_demo_ui"
        self.exe = self.bin / "cs2"
        shutil.copy(STAND_IN, self.exe)
        script(self.game / "game/cs2.sh", 'exec "$(dirname "$0")/bin/linuxsteamrt64/cs2" "$@"\n')

        self.demo = self.root / "demos/my match.dem"
        self.demo.parent.mkdir()
        self.demo.write_bytes(b"PBDEMS2\0" + bytes(4096))

        # The launcher reads the whole demo first and refuses a demo it can't read. This one isn't a real demo, so the
        # file the reader would write is already there, as when the demo was read before.
        self.history = self.root / "data/cs-demo-ui/history"
        self.history.mkdir(parents=True)
        self.history_file = self.history / history_name(self.demo, self.dist / "hud-history")
        self.history_file.write_bytes(b"read before")

        self.record = self.root / "record.txt"
        self.quit = self.root / "quit"
        self.environment = {
            "PATH": os.environ["PATH"],
            "HOME": str(self.home),
            "XDG_DATA_HOME": str(self.root / "data"),
            "STAND_IN_RECORD": str(self.record),
            "STAND_IN_QUIT": str(self.quit),
        }
        shutil.copy(STAND_IN, self.root / "steam")
        self.steam_process = self.start([str(self.root / "steam")])
        self.wait_for(lambda: running("steam"), "the stand-in Steam")

    def tearDown(self):
        self.quit.touch()
        for process in self.started:
            if process.poll() is None:
                process.kill()
            process.wait()
            if process.stdin:
                process.stdin.close()
        for name in ("cs2", "steam"):
            for pid in running(name):
                os.kill(pid, signal.SIGKILL)
        self.wait_for(lambda: not running("cs2") and not running("steam"), "the stand-ins to end")
        shutil.rmtree(self.root)

    def start(self, arguments, **more):
        # Into a file: a CS2 left running would hold a pipe open.
        output = self.root / f"output-{len(self.started)}.txt"
        with open(output, "w") as file:
            process = subprocess.Popen(arguments, env=self.environment, stdout=file, stderr=subprocess.STDOUT,
                                       text=True, **more)
        process.output = output
        self.started.append(process)
        return process

    def launcher(self, *arguments, **more):
        return self.start([str(self.dist / "hud-launcher"), "--game", str(self.game), *arguments], **more)

    def finish(self, process):
        process.wait(timeout=60)
        return process.returncode, process.output.read_text()

    def run_launcher(self, *arguments):
        return self.finish(self.launcher(*arguments))

    def wait_for(self, condition, what):
        deadline = time.monotonic() + 20
        while not condition():
            self.assertLess(time.monotonic(), deadline, "timed out waiting for " + what)
            time.sleep(0.05)

    def playing(self, *arguments, **more):
        """A session whose stand-in CS2 is running."""
        process = self.launcher(str(self.demo), *arguments, **more)
        self.wait_for(lambda: self.record.exists() or process.poll() is not None, "CS2 to start")
        if not self.record.exists():
            self.fail(self.finish(process)[1])
        return process

    def close_game(self, process):
        # The launcher looks for CS2 once a second; let it see this one.
        time.sleep(2)
        self.quit.touch()
        return self.finish(process)

    def recorded(self, kind):
        lines = self.record.read_text().splitlines()
        return [line[len(kind) + 1:] for line in lines if line.startswith(kind + " ")]

    def environment_of_game(self):
        return dict(line.split("=", 1) for line in self.recorded("env") if "=" in line)

    def assert_game_untouched(self):
        self.assertEqual(self.gameinfo.read_bytes(), GAMEINFO.encode())
        self.assertFalse(self.plugin.exists())
        self.assertEqual(list((self.root / "data/cs-demo-ui/sessions").glob("*.journal")), [])

    def assert_refused(self, result, words):
        code, output = result
        self.assertEqual(code, 1, output)
        self.assertIn(words, output)
        self.assertFalse(self.record.exists(), "CS2 was started")

    # --- A session ---------------------------------------------------------

    def test_installs_for_the_session_and_removes_after_it(self):
        process = self.playing("--", "-sw")
        lines = self.gameinfo.read_bytes().split(b"\r\n")
        added = [line for line in lines if b"cs_demo_ui" in line]
        self.assertEqual(len(added), 1)
        self.assertEqual(lines.index(added[0]) + 1, lines.index(b"\t\t\tGame\tcsgo"), "before Game csgo")
        for name, installed in (("libserver.so", "bin/linuxsteamrt64"), ("libcsdm_vulkan_layer.so", "vulkan")):
            self.assertEqual((self.plugin / installed / name).read_bytes(), (self.dist / name).read_bytes(), name)
        self.assertIn(str(self.plugin), (self.plugin / "vulkan/implicit_layer.d/csdm_overlay.json").read_text())

        arguments = self.recorded("arg")[1:]
        self.assertEqual(arguments[:2], ["-insecure", "-novid"])
        self.assertEqual(arguments[-3:], ["+playdemo", str(self.demo), "-sw"])
        environment = self.environment_of_game()
        self.assertEqual(environment["ENABLE_CSDM_OVERLAY"], "1")
        self.assertEqual(environment["VK_ADD_IMPLICIT_LAYER_PATH"], str(self.plugin / "vulkan/implicit_layer.d"))
        self.assertEqual(environment["XDG_DATA_DIRS"].split(":")[0], str(self.plugin))
        self.assertEqual(environment["HUD_FOLLOW_PLAYER"], str(STEAM_ID))
        self.assertEqual(environment["SteamAppId"], "730")

        code, output = self.close_game(process)
        self.assertEqual(code, 0, output)
        self.assertIn("CS2 is back to normal.", output)
        self.assert_game_untouched()

    def test_player_off_follows_nobody(self):
        process = self.playing("--player", "off")
        self.assertNotIn("HUD_FOLLOW_PLAYER", self.environment_of_game())
        self.assertEqual(self.close_game(process)[0], 0)

    def test_moves_recordings_out_of_the_game(self):
        process = self.playing()
        (self.plugin / "movie").mkdir()
        (self.plugin / "movie/clip.tga").write_text("frame")
        code, output = self.close_game(process)
        self.assertEqual(code, 0, output)
        self.assertEqual((self.home / "Videos/cs-demo-ui/clip.tga").read_text(), "frame")
        self.assert_game_untouched()

    def test_starts_the_whole_demo_read_for_a_demo_not_read_before(self):
        self.history_file.unlink()
        code, output = self.run_launcher(str(self.demo))
        self.assertEqual(code, 1, output)
        self.assertIn("Error: the whole demo couldn't be read, so CS2 was closed.", output)
        self.assertIn("CS2 is back to normal.", output)
        self.assert_game_untouched()

    def test_refuses_a_demo_it_cant_read_before_installing(self):
        (self.dist / "hud-history").unlink()
        self.assert_refused(self.run_launcher(str(self.demo)), "The panel needs it for TrueView, hits and steps.")
        self.assert_game_untouched()

    def test_turns_trueview_on_whenever_the_demo_was_read(self):
        process = self.playing()
        arguments = self.recorded("arg")
        self.assertEqual(arguments[arguments.index("+cl_demo_predict") + 1], "2")
        self.assertEqual(self.environment_of_game()["HUD_HISTORY_FILE"], str(self.history_file))
        self.assertEqual(self.close_game(process)[0], 0)

    # --- Steam's launch options --------------------------------------------

    def set_launch_options(self, options):
        config = self.steam / "userdata" / str(STEAM_ID - 76561197960265728) / "config"
        config.mkdir(parents=True)
        value = options.replace("\\", "\\\\").replace('"', '\\"')
        text = f'"LaunchOptions" "{value}"'
        for key in ("730", "apps", "Steam", "Valve", "Software", "UserLocalConfigStore"):
            text = f'"{key}"\n{{\n{text}\n}}'
        (config / "localconfig.vdf").write_text(text + "\n")

    def test_applies_launch_options_around_the_game(self):
        wrapper = self.root / "wrap.sh"
        seen = self.root / "wrapper.txt"
        script(wrapper, f'echo "layer=${{ENABLE_CSDM_OVERLAY:-unset}}" >"{seen}"\nexec "$@"\n')
        self.set_launch_options(f'MY_OPTION=1 "{wrapper}" %command% -threads 7')
        process = self.playing()
        self.assertEqual(self.recorded("arg")[-2:], ["-threads", "7"])
        self.assertEqual(self.environment_of_game()["MY_OPTION"], "1")
        self.assertEqual(seen.read_text(), "layer=unset\n", "the wrapper must not load the Vulkan layer")
        self.assertEqual(self.close_game(process)[0], 0)

    def test_launch_options_without_command_are_game_arguments(self):
        self.set_launch_options("-nojoy +fps_max 0")
        process = self.playing()
        self.assertEqual(self.recorded("arg")[-3:], ["-nojoy", "+fps_max", "0"])
        self.assertEqual(self.close_game(process)[0], 0)

    def test_launch_options_can_be_left_out(self):
        self.set_launch_options("-nojoy")
        process = self.playing("--no-steam-options")
        self.assertNotIn("-nojoy", self.recorded("arg"))
        self.assertEqual(self.close_game(process)[0], 0)

    # --- Refusals ----------------------------------------------------------

    def test_refuses_without_steam(self):
        self.steam_process.kill()
        self.steam_process.wait()
        self.assert_refused(self.run_launcher(str(self.demo)), "Steam isn't running")
        self.assert_game_untouched()

    def test_refuses_while_cs2_runs(self):
        self.environment.pop("STAND_IN_RECORD")
        self.start([str(self.exe)])
        self.wait_for(lambda: running("cs2"), "CS2")
        self.assert_refused(self.run_launcher(str(self.demo)), "CS2 is already open")
        self.assert_game_untouched()

    def test_refuses_with_demo_managers_plugin_installed(self):
        content = GAMEINFO.replace("Game\tcsgo\r\n", "Game\tcsgo/csdm\r\n\t\t\tGame\tcsgo\r\n")
        self.gameinfo.write_bytes(content.encode())
        self.assert_refused(self.run_launcher(str(self.demo)), "CS Demo Manager")
        self.assertEqual(self.gameinfo.read_bytes(), content.encode())

    def test_refuses_what_is_not_a_cs2_demo(self):
        self.assert_refused(self.run_launcher(str(self.root / "missing.dem")), "demo not found")
        other = self.root / "other.dem"
        # A Source 1 header: the game's folder follows the magic, two numbers and three 260-byte names.
        for folder, words in ((b"csgo", "CS:GO demo"), (b"tf", "another Source game")):
            other.write_bytes(b"HL2DEMO\0" + bytes(8 + 3 * 260) + folder.ljust(260, b"\0"))
            self.assert_refused(self.run_launcher(str(other)), words)
        other.write_bytes(b"not a demo")
        self.assert_refused(self.run_launcher(str(other)), "isn't a CS2 or CS:GO demo")
        self.assert_game_untouched()

    def test_refuses_a_changed_plugin(self):
        with open(self.dist / "libserver.so", "ab") as file:
            file.write(b"x")
        self.assert_refused(self.run_launcher(str(self.demo)), "another cs-demo-ui version, or was changed")
        self.assert_game_untouched()

    def test_refuses_a_second_session(self):
        first = self.playing()
        code, output = self.run_launcher("--restore")
        self.assertEqual(code, 1, output)
        self.assertIn("another cs-demo-ui", output)
        self.assertIn(b"cs_demo_ui", self.gameinfo.read_bytes())
        self.assertEqual(self.close_game(first)[0], 0)

    def test_cs2_that_never_starts(self):
        self.environment["STAND_IN_NO_GAME"] = "1"
        code, output = self.run_launcher(str(self.demo))
        self.assertEqual(code, 1, output)
        self.assertIn("CS2 didn't start", output)
        self.assert_game_untouched()

    # --- Safety and cleanup ------------------------------------------------

    def test_ends_cs2_started_without_insecure(self):
        process = self.playing()
        self.environment.pop("STAND_IN_RECORD")
        other = self.start([str(self.exe), "-novid"])
        code, output = self.finish(process)
        self.assertIn("to keep your account safe", output)
        self.assertEqual(other.wait(timeout=10), -signal.SIGKILL)
        self.assertEqual(code, 0, output)
        self.assert_game_untouched()

    def test_a_signal_leaves_cs2_running_without_the_line(self):
        process = self.playing()
        process.send_signal(signal.SIGTERM)
        code, output = self.finish(process)
        self.assertEqual(code, 2, output)
        self.assertEqual(self.gameinfo.read_bytes(), GAMEINFO.encode())
        self.assertTrue(self.plugin.exists(), "CS2 still has the plugin loaded")
        self.assertTrue(running("cs2"))

    def test_the_window_can_stop_a_session(self):
        process = self.playing("--events", stdin=subprocess.PIPE)
        process.stdin.write("stop\n")
        process.stdin.flush()
        process.wait(timeout=30)
        self.assertEqual(self.gameinfo.read_bytes(), GAMEINFO.encode())

    def test_cleans_up_after_a_killed_launcher(self):
        process = self.playing()
        process.kill()
        process.wait()
        self.quit.touch()
        self.wait_for(lambda: not running("cs2"), "CS2 to close")
        self.assertIn(b"cs_demo_ui", self.gameinfo.read_bytes())
        code, output = self.run_launcher("--restore")
        self.assertEqual(code, 0, output)
        self.assert_game_untouched()


if __name__ == "__main__":
    DIST, STAND_IN = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
    if running("steam") or running("cs2"):
        sys.exit("Steam or CS2 is running here: these tests start and end programs of those names")
    unittest.main(argv=sys.argv[:1])

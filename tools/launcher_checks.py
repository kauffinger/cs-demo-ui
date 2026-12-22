"""Runs the built hud-launcher.exe against stand-ins for CS2, FACEIT and Steam in a scratch folder: no game is started.

    python -I tools\\launcher_checks.py [-v] [name...]

HUD_LAUNCHER names another hud-launcher.exe. CS2 must be closed.
"""

import ctypes
import os
import queue
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from ctypes import wintypes
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LAUNCHER = Path(os.environ.get("HUD_LAUNCHER") or ROOT / "out" / "launcher-Release" / "hud-launcher.exe")
HISTORY_FIXTURE = ROOT / "tests" / "fixtures" / "history.hudhist"
CSC = Path(os.environ["SystemRoot"]) / "Microsoft.NET" / "Framework64" / "v4.0.30319" / "csc.exe"

# A window that logs its start and a close it was asked for. A kill leaves no "closed" line.
STAND_IN = r"""
using System;
using System.Diagnostics;
using System.IO;
using System.Windows.Forms;

static class StandIn {
    static void Note(string text) {
        File.AppendAllText(Application.ExecutablePath + ".log",
                           text + " " + Process.GetCurrentProcess().Id + " " + Environment.CommandLine + "\n");
    }

    [STAThread]
    static void Main() {
        Note("started");
        Form form = new Form();
        form.WindowState = FormWindowState.Minimized;
        form.FormClosing += delegate { Note("closed"); };
        Application.Run(form);
    }
}
"""

GAMEINFO = ('"GameInfo"\r\n{\r\n\tFileSystem\r\n\t{\r\n\t\tSearchPaths\r\n\t\t{\r\n\t\t\tGame\tcsgo\r\n'
            '\t\t\tGame\tcore\r\n\t\t}\r\n\t}\r\n}\r\n').encode()
# A CS2 demo by its first bytes only: hud-history.exe can't read it.
UNREADABLE_DEMO = b"PBDEMS2\0" + bytes(range(256)) * 16


def pids_of(name):
    listed = subprocess.run(["tasklist", "/FI", f"IMAGENAME eq {name}", "/NH", "/FO", "CSV"], capture_output=True,
                            text=True, check=True).stdout
    return [int(pid) for pid in re.findall(rf'(?im)^"{re.escape(name)}","(\d+)"', listed)]


def image_path(pid):
    kernel = ctypes.WinDLL("kernel32")
    kernel.OpenProcess.restype = wintypes.HANDLE
    process = kernel.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
    if not process:
        return None
    path = ctypes.create_unicode_buffer(32768)
    size = wintypes.DWORD(len(path))
    found = kernel.QueryFullProcessImageNameW(wintypes.HANDLE(process), 0, path, ctypes.byref(size))
    kernel.CloseHandle(wintypes.HANDLE(process))
    return Path(path.value) if found else None


def history_file_name(demo, reader_sha256):
    """HistoryFileName in launcher/core/history_cache.cpp."""
    value = 0xcbf29ce484222325
    stat = demo.stat()
    written = stat.st_mtime_ns // 100 + 116444736000000000
    data = str(demo).lower().encode("utf-16-le") + stat.st_size.to_bytes(8, "little") + written.to_bytes(8, "little")
    for byte in data + reader_sha256.lower().encode():
        value = ((value ^ byte) * 0x100000001b3) & 0xffffffffffffffff
    return f"{re.sub(r'[^A-Za-z0-9._-]', '_', demo.stem)[:60]}-{value:016x}.hudhist"


class Launcher:
    def __init__(self, arguments, environment):
        self.process = subprocess.Popen([str(LAUNCHER), "--events", *arguments], stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, env=environment, creationflags=subprocess.CREATE_NO_WINDOW)
        self.lines = []
        self.incoming = queue.Queue()
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        for line in self.process.stdout:
            self.incoming.put(line.decode("utf-8", "replace").rstrip("\r\n"))
        self.incoming.put(None)

    def wait_for(self, kind, seconds=30, text=""):
        """The first line of that kind not returned yet, or None."""
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            try:
                line = self.incoming.get(timeout=max(0.01, deadline - time.monotonic()))
            except queue.Empty:
                return None
            if line is None:
                return None
            self.lines.append(line)
            if line.startswith(kind + "\t") and text in line:
                return line
        return None

    def finish(self, seconds=60):
        self.wait_for("\0", seconds)
        return self.process.wait(10)

    def said(self, kind):
        return [line.split("\t", 1)[1] for line in self.lines if line.startswith(kind + "\t")]


class LauncherChecks(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if pids_of("cs2.exe"):
            raise unittest.SkipTest("CS2 is open")
        cls.shared = Path(tempfile.mkdtemp(prefix="hud-launcher-checks-"))
        cls.addClassCleanup(shutil.rmtree, cls.shared, ignore_errors=True)
        source = cls.shared / "stand_in.cs"
        source.write_text(STAND_IN, encoding="utf-8")
        cls.stand_in = cls.shared / "stand_in.exe"
        subprocess.run([str(CSC), "/nologo", "/target:winexe", f"/out:{cls.stand_in}", str(source)], check=True)
        if not pids_of("steam.exe"):
            steam = cls.shared / "steam.exe"
            shutil.copy(cls.stand_in, steam)
            process = subprocess.Popen([str(steam)])
            cls.addClassCleanup(lambda: (process.kill(), process.wait()))
        version = subprocess.run([str(LAUNCHER), "--version"], capture_output=True, text=True, check=True).stdout
        cls.reader_sha256 = re.search(r"hud-history\.exe with SHA-256 (\w+)", version).group(1)

    def setUp(self):
        self.base = Path(tempfile.mkdtemp(prefix="hud-launcher-check-"))
        self.addCleanup(shutil.rmtree, self.base, ignore_errors=True)
        self.game = self.base / "cs2 copy"
        self.exe = self.game / "game" / "bin" / "win64" / "cs2.exe"
        self.gameinfo = self.game / "game" / "csgo" / "gameinfo.gi"
        self.exe.parent.mkdir(parents=True)
        self.gameinfo.parent.mkdir(parents=True)
        shutil.copy(self.stand_in, self.exe)
        self.gameinfo.write_bytes(GAMEINFO)
        self.demo = self.base / "match.dem"
        self.demo.write_bytes(UNREADABLE_DEMO)
        self.use_data_folder(self.base / "LocalAppData")

    def use_data_folder(self, folder):
        self.data = folder / "cs-demo-ui"
        (self.data / "history").mkdir(parents=True)
        self.environment = dict(os.environ, LOCALAPPDATA=str(folder))

    def cached_history(self):
        return self.data / "history" / history_file_name(self.demo, self.reader_sha256)

    def start(self, path, *arguments):
        process = subprocess.Popen([str(path), *arguments])
        self.addCleanup(lambda: (process.poll() is None and process.kill(), process.wait()))
        return process

    def launch(self, *arguments, wait=True):
        options = ["--wait"] if wait else []
        launcher = Launcher([*options, "--game", str(self.game), *arguments, str(self.demo)], self.environment)

        def clean_up():
            if launcher.process.poll() is None:
                launcher.process.kill()
            launcher.process.wait()
            launcher.process.stdout.close()
            self.close_stand_ins("/F")
            launcher.process.stdin.close()

        self.addCleanup(clean_up)
        return launcher

    def close_stand_ins(self, *options):
        """Only this check's own cs2.exe, never a real one."""
        for pid in pids_of("cs2.exe"):
            if image_path(pid) == self.exe:
                subprocess.run(["taskkill", *options, "/PID", str(pid)], capture_output=True)

    def notes(self):
        log = Path(str(self.exe) + ".log")
        return log.read_text(encoding="utf-8").splitlines() if log.exists() else []

    def wait_for_window(self, count):
        deadline = time.monotonic() + 20
        while len([note for note in self.notes() if note.startswith("started")]) < count:
            self.assertLess(time.monotonic(), deadline, "the stand-in didn't start")
            time.sleep(0.1)
        time.sleep(1)

    def assert_game_folder_clean(self):
        self.assertEqual(self.gameinfo.read_bytes(), GAMEINFO)
        self.assertFalse((self.gameinfo.parent / "cs_demo_ui").exists())

    def test_cs2_started_during_the_wait_is_not_closed(self):
        shutil.copy(HISTORY_FIXTURE, self.cached_history())
        faceit = self.base / "faceitservice.exe"
        shutil.copy(self.stand_in, faceit)
        blocker = self.start(faceit)
        launcher = self.launch()
        self.assertIsNotNone(launcher.wait_for("wait", text="FACEIT"), launcher.lines)
        match = self.start(self.exe)
        blocker.kill()
        blocker.wait()
        installed = launcher.wait_for("installed", 8)
        launcher.wait_for("closed", 4)
        self.assertIsNone(match.poll(), f"the launcher closed the player's own CS2: {launcher.lines}")
        self.assertIsNone(installed, f"the HUD was added while CS2 was open: {launcher.lines}")
        self.assertTrue(any("CS2 is already open" in text for text in launcher.said("wait")), launcher.lines)
        self.assert_game_folder_clean()

        match.kill()
        match.wait()
        self.assertIsNotNone(launcher.wait_for("running"), launcher.lines)

    def test_a_game_started_without_insecure_is_reported(self):
        shutil.copy(HISTORY_FIXTURE, self.cached_history())
        launcher = self.launch()
        self.assertIsNotNone(launcher.wait_for("running"), launcher.lines)
        self.start(self.exe)
        code = launcher.finish()
        self.assertTrue(any("outside cs-demo-ui" in text for text in launcher.said("refused")), launcher.lines)
        self.assertNotEqual(code, 0)
        self.assert_game_folder_clean()

    def test_a_failed_read_asks_cs2_to_close(self):
        launcher = self.launch()
        self.assertIsNotNone(launcher.wait_for("running"), launcher.lines)
        code = launcher.finish()
        self.assertNotEqual(code, 0)
        self.assertTrue(launcher.said("refused"), launcher.lines)
        self.assertEqual([note.split()[0] for note in self.notes()], ["started", "closed"],
                         "CS2 was killed, so the plugin couldn't put its convars back")
        self.assert_game_folder_clean()

    def test_a_damaged_history_file_is_read_again(self):
        self.cached_history().write_bytes(bytes(HISTORY_FIXTURE.stat().st_size))
        launcher = self.launch()
        self.assertIsNotNone(launcher.wait_for("running"), launcher.lines)
        self.assertEqual(launcher.said("history-ready"), [], launcher.lines)
        self.assertEqual(len(launcher.said("history-reading")), 1, launcher.lines)

    def test_a_missing_demo_is_refused_without_closing_cs2_first(self):
        self.demo.unlink()
        self.start(self.exe)
        launcher = self.launch()
        refused = launcher.wait_for("refused", 5)
        self.assertIsNotNone(refused, launcher.lines)
        self.assertIn("demo not found", refused)

    def test_a_players_own_playable_file_stays(self):
        self.use_data_folder(self.base / "Übung")
        shutil.copy(HISTORY_FIXTURE, self.cached_history())
        own = self.demo.with_name("match.playable.dem")
        own.write_bytes(b"the player's own file")
        for turn in range(2):
            launcher = self.launch()
            self.assertIsNotNone(launcher.wait_for("running"), launcher.lines)
            self.wait_for_window(turn + 1)
            self.close_stand_ins()
            launcher.finish()
        self.assertTrue(own.exists(), "the next start deleted it")
        self.assertEqual(own.read_bytes(), b"the player's own file")


class StartupInfo(ctypes.Structure):
    _fields_ = [("cb", wintypes.DWORD), ("reserved", wintypes.LPWSTR), ("desktop", wintypes.LPWSTR),
                ("title", wintypes.LPWSTR), ("sizes", wintypes.DWORD * 7), ("flags", wintypes.DWORD),
                ("show_window", wintypes.WORD), ("reserved_size", wintypes.WORD), ("reserved_bytes", ctypes.c_void_p),
                ("std_handles", wintypes.HANDLE * 3)]


class ProcessInformation(ctypes.Structure):
    _fields_ = [("process", wintypes.HANDLE), ("thread", wintypes.HANDLE), ("ids", wintypes.DWORD * 2)]


class SidAndAttributes(ctypes.Structure):
    _fields_ = [("sid", ctypes.c_void_p), ("attributes", wintypes.DWORD)]


def without_administrator_rights():
    """Runs this script again as the same user, not elevated, for its exit code: the launcher refuses administrators, and
    GitHub's runner is one."""
    advapi = ctypes.WinDLL("advapi32", use_last_error=True)
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.GetStdHandle.restype = wintypes.HANDLE
    kernel.GetCurrentProcess.restype = wintypes.HANDLE

    def check(ok):
        if not ok:
            raise ctypes.WinError(ctypes.get_last_error())

    # LUA_TOKEN: a SaferComputeTokenFromLevel token has no administrator rights either, but still counts as elevated.
    own, token = wintypes.HANDLE(), wintypes.HANDLE()
    check(advapi.OpenProcessToken(wintypes.HANDLE(kernel.GetCurrentProcess()), 0x8B, ctypes.byref(own)))
    check(advapi.CreateRestrictedToken(own, 0x4, 0, None, 0, None, 0, None, ctypes.byref(token)))

    # What the new process makes would otherwise belong to the administrators, out of its own reach.
    size = wintypes.DWORD()
    advapi.GetTokenInformation(token, 1, None, 0, ctypes.byref(size))  # TokenUser
    user = ctypes.create_string_buffer(size.value)
    check(advapi.GetTokenInformation(token, 1, user, size, ctypes.byref(size)))
    user_sid = ctypes.c_void_p(SidAndAttributes.from_buffer(user).sid)
    check(advapi.SetTokenInformation(token, 4, ctypes.byref(user_sid), ctypes.sizeof(user_sid)))  # TokenOwner
    sid_text = wintypes.LPWSTR()
    check(advapi.ConvertSidToStringSidW(user_sid, ctypes.byref(sid_text)))
    descriptor, dacl = ctypes.c_void_p(), ctypes.c_void_p()
    present, defaulted = wintypes.BOOL(), wintypes.BOOL()
    check(advapi.ConvertStringSecurityDescriptorToSecurityDescriptorW(
        f"D:(A;;GA;;;SY)(A;;GA;;;{sid_text.value})", 1, ctypes.byref(descriptor), None))
    check(advapi.GetSecurityDescriptorDacl(descriptor, ctypes.byref(present), ctypes.byref(dacl),
                                           ctypes.byref(defaulted)))
    check(advapi.SetTokenInformation(token, 6, ctypes.byref(dacl), ctypes.sizeof(dacl)))  # TokenDefaultDacl

    medium = ctypes.c_void_p()
    check(advapi.ConvertStringSidToSidW("S-1-16-8192", ctypes.byref(medium)))
    label = SidAndAttributes(medium, 0x20)  # SE_GROUP_INTEGRITY
    check(advapi.SetTokenInformation(token, 25, ctypes.byref(label), ctypes.sizeof(label)))  # TokenIntegrityLevel

    startup = StartupInfo(cb=ctypes.sizeof(StartupInfo), flags=0x100)  # STARTF_USESTDHANDLES
    for i, handle in enumerate((-10, -11, -12)):
        startup.std_handles[i] = kernel.GetStdHandle(handle)
        kernel.SetHandleInformation(wintypes.HANDLE(startup.std_handles[i]), 1, 1)
    command = subprocess.list2cmdline([sys.executable, "-I", str(Path(__file__).resolve()), *sys.argv[1:]])
    started = ProcessInformation()
    check(advapi.CreateProcessAsUserW(token, None, ctypes.create_unicode_buffer(command), None, None, True, 0, None, None,
                                      ctypes.byref(startup), ctypes.byref(started)))
    kernel.WaitForSingleObject(wintypes.HANDLE(started.process), 0xFFFFFFFF)
    code = wintypes.DWORD()
    check(kernel.GetExitCodeProcess(wintypes.HANDLE(started.process), ctypes.byref(code)))
    return code.value


if __name__ == "__main__":
    if ctypes.windll.shell32.IsUserAnAdmin():
        sys.exit(without_administrator_rights())
    sys.stdout.reconfigure(encoding="utf-8")
    unittest.main()

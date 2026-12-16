"""Offline checks. These never start Wine or the game."""
import contextlib
import io
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from mac import launch


def row(pid, path, mode="native"):
    return (f'5950.998:{pid}:0120:trace:loaddll:build_module Loaded L"{path}" '
            f'at 10000000: {mode}\n')


GAME = row("011c", r"Y:\\Games\\RA3\\Data\\RA3_1.12.game")
CRT = r"C:\\windows\\winsxs\\x86_microsoft.vc80.crt_8.0.50727.6229\\MSVCR80.dll"


class TestLaunch(unittest.TestCase):
    def test_overrides(self):
        with patch.object(launch, "windows_path", side_effect=str):
            args = launch.game_args("out.log")
        self.assertEqual(args[args.index("--dll") + 1], "msvcr80=n")
        self.assertEqual(args[args.index("--bottle") + 1], "MAIN")
        self.assertEqual(args[args.index("--workdir") + 1], str(launch.GAME))
        self.assertEqual(args[-3:], [str(launch.LAUNCHER), "-runver", "1.12"])

    def test_ignore_launcher_and_unrelated_processes(self):
        trace = launch.LoadTrace(lambda s: None)
        with patch.object(launch, "microsoft_file", return_value=True):
            for line in (row("0001", CRT), GAME, row("0002", CRT), row("011c", CRT, "builtin")):
                trace.feed(line)
            self.assertFalse(trace.success())
            self.assertTrue(trace.problem)

    def test_wrong_hash(self):
        trace = launch.LoadTrace(lambda s: None)
        with patch.object(launch, "microsoft_file", return_value=False):
            trace.feed(GAME)
            trace.feed(row("011c", CRT))
        self.assertFalse(trace.success())

    def test_multiple_games(self):
        trace = launch.LoadTrace(lambda s: None)
        with patch.object(launch, "microsoft_file", return_value=True):
            trace.feed(GAME)
            trace.feed(row("011c", CRT))
            self.assertTrue(trace.success())
            trace.feed(GAME.replace("011c:", "011d:"))
        self.assertFalse(trace.success())

    def test_path_and_hash(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            testdll = root / "drive_c/MSVCR80.dll"
            testdll.parent.mkdir()
            testdll.write_bytes(b"test")
            with patch.object(launch, "PREFIX", root), patch.object(launch, "EXPECTED", launch.sha256(testdll)):
                self.assertTrue(launch.microsoft_file(launch.PureWindowsPath(r"C:\MSVCR80.dll")))
                testdll.write_bytes(b"other")
                self.assertFalse(launch.microsoft_file(launch.PureWindowsPath(r"C:\MSVCR80.dll")))

    def test_launch_and_filtered_report(self):
        def fake_cx(args, cwd):
            self.assertEqual(cwd, launch.GAME)
            log = Path(args[args.index("--cx-log") + 1])
            log.write_text("not part of the result\n" + GAME + row("011c", CRT))
            return type("Exit", (), {"poll": lambda self: 0})()
        with tempfile.TemporaryDirectory() as tmp, patch.object(launch, "ROOT", Path(tmp)), \
                patch.object(launch, "windows_path", side_effect=str), \
                patch.object(launch.subprocess, "Popen", side_effect=fake_cx), \
                patch.object(launch, "microsoft_file", return_value=True), \
                contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(launch.launch(), 0)
            report = (Path(tmp) / "logs/latest.txt").read_text()
            self.assertIn("已验证", report)
            self.assertNotIn("not part", report)


if __name__ == "__main__":
    unittest.main()

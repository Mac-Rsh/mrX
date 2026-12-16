"""Tests for simple CI progress and heartbeat output."""

from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
from threading import Event
import tempfile
import unittest
from unittest.mock import patch

from ci import display


class DisplayTests(unittest.TestCase):
    def test_activity_tracks_real_writes_and_partial_lines(self):
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory) / "arm.log"
            activity = display.Activity(log, 100.0)
            activity.sample(105.0)
            self.assertEqual(activity.describe(105.0), "no output yet (5.0s)")
            log.write_bytes(b"[ci] Progress: Compil")
            activity.sample(106.0)
            with log.open("ab") as stream:
                stream.write(b"ing 5/10\n")
            activity.sample(107.0)
            self.assertEqual(activity.phase, "Compiling 5/10")
            activity.sample(117.0)
            self.assertEqual(activity.describe(117.0), "last log 10.0s ago")
            with log.open("ab") as stream:
                stream.write(b"[ci] $ gcc @link.rsp\n")
            activity.sample(118.0)
            self.assertEqual(activity.phase, "Linking")
            self.assertEqual(activity.describe(118.0), "last log 0.0s ago")

    def test_phase_recognition(self):
        for line, phase in (
            ("=== [1/4] Host CLI unit tests ===", "Python tests"),
            ("=== [2/4] Prepare target 'win64' ===", "Generating configuration"),
            ("=== [4/4] Run full mrX C test suite ===", "C tests"),
            ("Fetching SDK: https://github.com/STMicroelectronics/STM32CubeF1.git",
             "Fetching STM32CubeF1"),
            ("Checking out SDK: https://github.com/STMicroelectronics/stm32f1xx_hal_driver.git",
             "Checking out stm32f1xx_hal_driver"),
            ("[ci] Compiling 105 translation units with 4 jobs...",
             "Compiling 0/105"),
            ("[consumer-ci] $ cmake --build out", "CMake build"),
            ("[consumer-ci] $ cmake --build out --target consumer_startup",
             "Startup verification"),
            ("[10/58] Building C object x", "CMake build 10/58"),
        ):
            self.assertEqual(display.log_phase(line), phase)
        self.assertIsNone(display.log_phase("ordinary compiler output"))

    def test_heartbeat_throttled_and_no_ansi(self):
        with tempfile.TemporaryDirectory() as directory:
            activity = display.Activity(Path(directory) / "missing.log", 100.0)
            with redirect_stdout(StringIO()) as output:
                display.report_activity({"arm": activity}, now=109.0)
                self.assertEqual(output.getvalue(), "")
                display.report_activity({"arm": activity}, now=110.0)
                display.report_activity({"arm": activity}, now=111.0)
                display.report_activity({}, now=120.0)
            self.assertIn("-- arm: Preparing workspace (still running, 10.0s",
                          output.getvalue())
            self.assertIn("no output yet (10.0s)", output.getvalue())
            self.assertEqual(output.getvalue().count("-- arm:"), 1)
            self.assertNotIn("\x1b", output.getvalue())

    def test_preflight_heartbeat_stops(self):
        seen = Event()
        lines = []

        def record(line, **kwargs):
            lines.append(line)
            seen.set()

        with patch("builtins.print", side_effect=record):
            with display.preflight_heartbeat(lambda: "Checking win32", interval=0.01):
                self.assertTrue(seen.wait(2))
            count = len(lines)
        self.assertGreaterEqual(count, 1)
        self.assertIn("-- Checking win32 (still running,", lines[0])

    def test_each_job_gets_its_own_heartbeat(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "missing.log"
            jobs = {"first": display.Activity(path, 100.0),
                    "second": display.Activity(path, 105.0)}
            with redirect_stdout(StringIO()) as output:
                display.report_activity(jobs, now=110.0)
                display.report_activity(jobs, now=115.0)
                display.report_activity(jobs, now=120.0)
            lines = output.getvalue().splitlines()
            self.assertEqual(len(lines), 3)
            self.assertTrue(lines[0].startswith("-- first:"))
            self.assertTrue(lines[1].startswith("-- second:"))
            self.assertTrue(lines[2].startswith("-- first:"))

    def test_stage_changes_reset_heartbeat_and_counters_are_throttled(self):
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory) / "f103.log"
            activity = display.Activity(log, 100.0)
            jobs = {"f103": activity}

            def append(line, now):
                with log.open("a", encoding="utf-8") as stream:
                    stream.write(line + "\n")
                display.report_activity(jobs, now=now)

            with redirect_stdout(StringIO()) as output:
                append("Fetching SDK: https://example.invalid/STM32CubeF1.git", 101.0)
                display.report_activity(jobs, now=109.0)
                append("SDK: https://example.invalid/STM32CubeF1.git at abc", 110.0)
                display.report_activity(jobs, now=111.0)
                append("Checking out SDK: https://example.invalid/STM32CubeF1.git", 112.0)
                append("Fetching SDK: https://example.invalid/stm32f1xx_hal_driver.git", 113.0)
                append("[ci] Progress: Compiling 1/105", 114.0)
                append("[ci] Progress: Compiling 30/105", 115.0)
                append("[ci] Progress: Compiling 60/105", 124.0)
                append("[ci] $ gcc @link.rsp", 125.0)
            lines = output.getvalue().splitlines()
            self.assertEqual(len(lines), 7)
            self.assertIn("Fetching STM32CubeF1 (1.0s)", lines[0])
            self.assertIn("Fetching STM32CubeF1 (still running", lines[1])
            self.assertIn("Checking out STM32CubeF1", lines[2])
            self.assertIn("Fetching stm32f1xx_hal_driver", lines[3])
            self.assertIn("Compiling 1/105", lines[4])
            self.assertIn("Compiling 60/105", lines[5])
            self.assertIn("Linking", lines[6])
            self.assertNotIn("30/105", output.getvalue())

    def test_heartbeat_reports_latest_phase(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "arm.log"
            path.write_text("[ci] Progress: Compiling 30/104\n",
                            encoding="utf-8")
            activity = display.Activity(path, 100.0)
            with redirect_stdout(StringIO()) as output:
                display.report_activity({"arm": activity}, now=110.0)
            self.assertIn("-- arm: Compiling 30/104 (10.0s", output.getvalue())


if __name__ == "__main__":
    unittest.main()

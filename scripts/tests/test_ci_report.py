"""Regression tests for compact CI reports and complete job logs."""

from contextlib import redirect_stderr, redirect_stdout
from io import StringIO
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from ci import report, scheduler, toolchain


class CIReportTests(unittest.TestCase):
    def test_metrics_and_failure_excerpt_preserve_original_log(self):
        text = (
            "[       \x1b[32mOK\x1b[0m ] fifo.test\n"
            "[  PASSED  ] 910 tests\n[  FAILED  ] 0 tests\n"
            "lines: 82.5% (825 out of 1000)\n"
            "src/main.c:123: error: missing symbol\n"
            + "Delete: platform/file.c\n" * 50
        )
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory) / "test.log"
            log.write_bytes(text.encode("utf-8"))
            result = report.summarize_log(log)
            self.assertEqual(result.detail, "910 C tests passed, coverage 82.5%")
            self.assertEqual(result.excerpt, ())
            result = report.summarize_log(log, failed=True)
            self.assertIn("src/main.c:123: error: missing symbol", result.excerpt)
            self.assertNotIn("[  FAILED  ] 0 tests", result.excerpt[:1])
            self.assertFalse(any(line.startswith("Delete:") for line in result.excerpt))
            self.assertLessEqual(len(result.excerpt), 20)
            self.assertEqual(log.read_bytes(), text.encode("utf-8"))

    def test_traceback_is_not_copied_when_actionable_errors_exist(self):
        raw = (
            "fatal: connection reset\n"
            "Traceback (most recent call last):\n"
            '  File "runner.py", line 10, in run\n'
            "    execute()\n"
            "    ^^^^^^^^^\n"
            "[ci] ERROR: fetch failed\n"
        )
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory) / "job.log"
            log.write_text(raw, encoding="utf-8")
            excerpt = report.summarize_log(log, failed=True).excerpt
            self.assertEqual(excerpt, ("fatal: connection reset", "[ci] ERROR: fetch failed"))
            self.assertEqual(report.diagnostic_text(excerpt[-1]), "ERROR: fetch failed")
            self.assertEqual(log.read_text(encoding="utf-8"), raw)

    def test_suite_output_error_has_single_public_prefix(self):
        with (patch.object(scheduler, "run_suite",
                           side_effect=SystemExit("[ci] ERROR: unsafe output")),
              redirect_stderr(StringIO()) as output):
            self.assertEqual(scheduler.main(Path("."), []), 1)
        self.assertEqual(output.getvalue(), "-- ERROR: unsafe output\n")

    def test_unwritable_job_log_still_reports_completion(self):
        job = scheduler.Job("bad", None, ("bad",))
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            real_open = Path.open

            def open_file(path, *args, **kwargs):
                if path.name == "bad.log":
                    raise PermissionError("denied")
                return real_open(path, *args, **kwargs)

            with (patch.object(scheduler, "matrix", return_value=[job]),
                  patch.object(scheduler, "prepare", return_value=({"bad": None}, {}, {})),
                  patch.object(Path, "open", open_file),
                  redirect_stdout(StringIO()) as output):
                self.assertEqual(scheduler.main(root, []), 1)
            self.assertIn("[1/1] FAIL bad", output.getvalue())
            self.assertIn("Cannot write bad.log", output.getvalue())
            self.assertIn("FAIL: 1", output.getvalue())
            self.assertNotIn("[ci]", output.getvalue())

    def test_python_and_vendor_metrics(self):
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory) / "job.log"
            for text, expected in (
                ("Ran 103 tests in 32.1s\nTOTAL 9000 2000 78%\n",
                 "103 Python tests, coverage 78%"),
                ("14/14 STM32 platform objects compiled\n", "14/14 objects compiled"),
                ("[consumer] startup ok: init_seq=12\n", "startup verified"),
            ):
                log.write_text(text, encoding="utf-8")
                self.assertEqual(report.summarize_log(log).detail, expected)
        self.assertEqual(report.duration(61.8), "1m 01s")

    def test_sdk_cache_counts_and_concise_failure(self):
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory) / "f103.log"
            log.write_text(
                "[ci] Progress: Using cached SDK Cube\n"
                "[ci] Progress: Using cached SDK HAL\n"
                "[ci] Progress: SDK cache miss: Device\n"
                "[ci] SDK git fetch: fatal: connection reset\n"
                "[ci] ERROR: f103 SDK: git fetch failed: connection reset\n",
                encoding="utf-8")
            result = report.summarize_log(log, failed=True)
            self.assertEqual(result.detail, "SDK cache 2/3 hits")
            self.assertEqual(result.excerpt, (
                "[ci] ERROR: f103 SDK: git fetch failed: connection reset",))
            scripts = log.with_name("scripts.log")
            scripts.write_bytes(log.read_bytes())
            self.assertEqual(report.summarize_log(scripts).detail, "")

    def test_parallel_report_and_verbose_keep_raw_logs(self):
        jobs = [scheduler.Job("good", "arm-none-eabi", ("good",)),
                scheduler.Job("bad", "arm-none-eabi", ("bad",))]
        tc = toolchain.Toolchain("compiler", None, "arm-none-eabi", {"PATH": ""})
        good = "ordinary compile line\n[  PASSED  ] 12 tests\n"
        bad = "[ci] ERROR: src/main.c:9: error: broken\nDelete: file.c\n"
        for verbose in (False, True):
            with tempfile.TemporaryDirectory() as directory:
                root = Path(directory)

                def run_job(command, **kwargs):
                    body = good if command[-1] == "good" else bad
                    kwargs["stdout"].write(body.encode("utf-8"))
                    return subprocess.CompletedProcess(
                        command, 0 if body == good else 1)

                ready = {job.name: tc for job in jobs}
                options = ["--parallel", "2"] + (["--verbose"] if verbose else [])
                with (patch.object(scheduler, "matrix", return_value=jobs),
                      patch.object(scheduler, "prepare", return_value=(ready, {}, {})),
                      patch.object(scheduler, "cached_env", return_value={}),
                      patch.object(scheduler, "command_for",
                                   side_effect=lambda job, args, cc=None: [job.name]),
                      patch.object(scheduler.subprocess, "run", side_effect=run_job),
                      redirect_stdout(StringIO()) as output):
                    self.assertEqual(scheduler.main(root, options), 1)
                message = output.getvalue()
                self.assertEqual(message.count("-- Found compiler: compiler"),
                                 int(verbose))
                self.assertIn("-- Running good", message)
                self.assertRegex(message, r"\[[12]/2\] PASS good")
                self.assertRegex(message, r"\[[12]/2\] FAIL bad")
                self.assertNotIn("=== CI summary ===", message)
                self.assertIn("12 C tests passed", message)
                self.assertIn("error: broken", message)
                self.assertIn("PASS: 1  FAIL: 1", message)
                self.assertEqual("ordinary compile line" in message, verbose)
                self.assertEqual("Delete: file.c" in message, verbose)
                self.assertEqual("[ci] ERROR:" in message, verbose)
                output_dir, = (root / "build/ci/suites").iterdir()
                self.assertEqual((output_dir / "good.log").read_bytes(),
                                 good.encode("utf-8"))
                self.assertEqual((output_dir / "bad.log").read_bytes(),
                                 bad.encode("utf-8"))
                summary = (output_dir / "summary.txt").read_text(encoding="utf-8")
                self.assertIn("PASS: 1  FAIL: 1", summary)
                self.assertIn("src/main.c:9: error: broken", summary)


if __name__ == "__main__":
    unittest.main()

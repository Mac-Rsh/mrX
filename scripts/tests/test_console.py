#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""Regression tests for CLI console output."""

from io import StringIO
from pathlib import Path
import os
import subprocess
import sys
import unittest
from unittest.mock import patch

SCRIPTS_DIR = Path(__file__).resolve().parents[1]
if str(SCRIPTS_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPTS_DIR))

from framework.console import Console
from framework.diagnostics import Diagnostic, DiagnosticLevel


class ConsoleTests(unittest.TestCase):
    """Verify that log output preserves complete text."""

    def test_console_preserves_long_text(self) -> None:
        message = "Build: " + "a" * 160 + "/mr_hardgen.h [literal]"
        for method, prefix, error in (
            ("write", "", False),
            ("info", "INFO ", False),
            ("success", "OK ", False),
            ("warning", "WARNING ", False),
            ("error", "ERROR ", True),
        ):
            with self.subTest(method=method):
                stdout, stderr = StringIO(), StringIO()
                with patch.dict(os.environ, {"COLUMNS": "40"}):
                    console = Console(stdout, stderr, color=False)
                    getattr(console, method)(message)
                expected = prefix + message + "\n"
                self.assertEqual(stdout.getvalue(), "" if error else expected)
                self.assertEqual(stderr.getvalue(), expected if error else "")

    def test_diagnostic_details_and_write_end(self) -> None:
        message = "a" * 160 + "/mr_hardgen.h"
        hint = "b" * 160 + "/binding.toml"
        detail = "c" * 160 + "/board.hts"
        stdout, stderr = StringIO(), StringIO()
        with patch.dict(os.environ, {"COLUMNS": "40"}):
            console = Console(stdout, stderr, color=False)
            console.write(message, end="")
            console.write("\n" + hint)
            console.write(message, error=True, end=": ")
            console.diagnostic(Diagnostic(
                level=DiagnosticLevel.ERROR,
                code="TEST",
                message=message,
                hint=hint,
                details=(detail,),
            ))

        self.assertEqual(stdout.getvalue(), f"{message}\n{hint}\n")
        self.assertEqual(
            stderr.getvalue(),
            f"{message}: ERROR[TEST]: {message}\n"
            f"  Hint: {hint}\n"
            f"  Note: {detail}\n",
        )

    def test_redirected_cli_output_preserves_long_text(self) -> None:
        message = "Build: " + "a" * 160 + "/mr_hardgen.h"
        result = subprocess.run(
            [sys.executable, "scripts", "echo", message],
            cwd=SCRIPTS_DIR.parent, stdin=subprocess.DEVNULL,
            capture_output=True, text=True, timeout=10,
            env={**os.environ, "COLUMNS": "40", "NO_COLOR": "1"},
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, message + "\n")
        self.assertEqual(result.stderr, "")

    def test_colored_stderr_and_plain_stdout_can_switch_to_no_color(self) -> None:
        class Terminal(StringIO):
            def isatty(self) -> bool:
                return True

        stdout, stderr = StringIO(), Terminal()
        with patch.dict(os.environ, {"TERM": "xterm", "NO_COLOR": ""}):
            console = Console(stdout, stderr)
            console.warning("plain")
            diagnostic = Diagnostic(level=DiagnosticLevel.ERROR, code="TEST", message="message")
            console.diagnostic(diagnostic)
            self.assertEqual(stdout.getvalue(), "WARNING plain\n")
            self.assertIn("\x1b[", stderr.getvalue())
            console.set_color(False)
            console.diagnostic(diagnostic)
            self.assertEqual(stderr.getvalue().splitlines()[-1], "ERROR[TEST]: message")


if __name__ == "__main__":
    unittest.main()

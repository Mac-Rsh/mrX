#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
Human-readable terminal output backed by Rich.

Business commands must depend on this interface, not on Rich directly.

@copyright (c) 2024-2026, MacRsh

@license SPDX-License-Identifier: Apache-2.0
"""

from collections.abc import Iterable, Sequence
from typing import TYPE_CHECKING, TextIO
import os
import re
import sys

from .diagnostics import Diagnostic, DiagnosticLevel

if TYPE_CHECKING:
    from rich.console import Console as RichConsole

_CONTROL_CHARS = re.compile(r"[\x00-\x09\x0b-\x1f]")
_LEVEL_STYLES = {
    DiagnosticLevel.INFO: "cyan",
    DiagnosticLevel.WARNING: "yellow",
    DiagnosticLevel.ERROR: "red",
}


class Console:
    """Render consistent human-readable output to stdout and stderr."""

    def __init__(
            self,
            stdout: TextIO = sys.stdout,
            stderr: TextIO = sys.stderr,
            color: bool | None = None,
    ) -> None:
        """Create a console using the requested output streams."""
        self.stdout = stdout
        self.stderr = stderr
        self._color_override = color
        self._consoles: dict[bool, RichConsole] = {}

    def set_color(self, enabled: bool) -> None:
        """Enable or disable color for subsequent output."""
        self._color_override = enabled
        self._consoles.clear()

    def write(self, message: str = "", error: bool = False,
              end: str = "\n") -> None:
        """Write unclassified output to the selected stream."""
        # Plain build logs need no rendering. Let Rich handle tabs and controls.
        text = message + end
        if _CONTROL_CHARS.search(text):
            self._rich(error).print(message, end=end, markup=False, highlight=False)
            return
        stream = self.stderr if error else self.stdout
        stream.write(text)
        stream.flush()

    def info(self, message: str) -> None:
        """Write an informational message."""
        self._write_level(DiagnosticLevel.INFO, message, error=False)

    def success(self, message: str) -> None:
        """Write a successful completion message."""
        self._write_prefixed("OK", f" {message}", "green", error=False)

    def warning(self, message: str) -> None:
        """Write a warning message."""
        self._write_level(DiagnosticLevel.WARNING, message, error=False)

    def error(self, message: str) -> None:
        """Write an error message."""
        self._write_level(DiagnosticLevel.ERROR, message, error=True)

    def diagnostic(self, diagnostic: Diagnostic) -> None:
        """Render one structured diagnostic and its optional guidance."""
        error = diagnostic.level is DiagnosticLevel.ERROR
        label = f"{diagnostic.level.value.upper()}[{diagnostic.code}]"
        self._write_prefixed(label, f": {diagnostic.message}",
                             _LEVEL_STYLES[diagnostic.level], error)
        if diagnostic.hint:
            self.write(f"  Hint: {diagnostic.hint}", error=error)
        for detail in diagnostic.details:
            self.write(f"  Note: {detail}", error=error)

    def diagnostics(self, diagnostics: Iterable[Diagnostic]) -> None:
        """Render a sequence of structured diagnostics."""
        for diagnostic in diagnostics:
            self.diagnostic(diagnostic)

    def table(self, headers: Sequence[str],
              rows: Iterable[Sequence[str]]) -> None:
        """Render a table that respects terminal width and Unicode width."""
        if not headers:
            return
        from rich import box
        from rich.table import Table

        table = Table(
            box=box.SIMPLE,
            header_style="bold" if self._color_enabled() else "",
            show_edge=False,
            pad_edge=False,
            expand=True,
            highlight=False,
        )
        for header in headers:
            table.add_column(str(header), overflow="fold", no_wrap=False)
        for cells in rows:
            row = tuple(map(str, cells))
            if len(row) != len(headers):
                raise ValueError("Table row width does not match its header")
            table.add_row(*row)
        self._rich().print(table)

    def clear(self) -> None:
        """Clear the stdout terminal when attached to a TTY."""
        self._rich().clear()

    def _write_level(self, level: DiagnosticLevel, message: str,
                     error: bool) -> None:
        """Write one prefixed level message."""
        self._write_prefixed(level.value.upper(), f" {message}",
                             _LEVEL_STYLES[level], error)

    def _write_prefixed(self, label: str, message: str, style: str,
                        error: bool) -> None:
        """Style only the label, using the destination stream's color policy."""
        stream = self.stderr if error else self.stdout
        if not self._color_enabled(stream):
            self.write(label + message, error=error)
            return
        from rich.text import Text

        text = Text()
        text.append(label, style=style)
        text.append(message)
        self._rich(error).print(text, highlight=False)

    def _color_enabled(self, stream: TextIO | None = None) -> bool:
        """Check whether colored output is enabled for the target stream."""
        if self._color_override is not None:
            return self._color_override
        if os.environ.get("NO_COLOR", "") != "":
            return False
        target = self.stdout if stream is None else stream
        return bool(getattr(target, "isatty", lambda: False)())

    def _rich(self, error: bool = False) -> "RichConsole":
        """Initialize a renderer only when formatted output is needed."""
        if error in self._consoles:
            return self._consoles[error]
        from rich.console import Console as RichConsole

        stream = self.stderr if error else self.stdout
        no_color = not self._color_enabled(stream)
        console = RichConsole(
            file=stream,
            no_color=no_color,
            color_system=None if no_color else "auto",
            highlight=False,
            # Keep text intact; tables control overflow per column.
            soft_wrap=True,
            emoji=False,
        )
        self._consoles[error] = console
        return console

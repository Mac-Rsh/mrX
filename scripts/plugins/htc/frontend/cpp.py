#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
HTC C Preprocessor Adapter - External C preprocessor integration.

Runs `gcc -E` / `clang -E` / `cpp` on `.hts/.htsi` sources and maps generated
linemarkers back to original source locations when available.

@copyright (c) 2024-2026, MacRsh

@license SPDX-License-Identifier: Apache-2.0
"""

from dataclasses import dataclass
from pathlib import Path
from tempfile import TemporaryDirectory
import os
import re
import shutil
import subprocess

from ..common import Diagnostics, ErrorCode, SourceFile
from .directives import DirectiveParser, IncludeDirective, source_lines
from .resolver import SourceResolver


def _source_marker(path: Path) -> str:
    """Use the original file for CPP diagnostics and __FILE__."""
    escaped = str(path).replace("\\", "\\\\").replace('"', '\\"')
    return f'#line 1 "{escaped}"\n'


class _CppSources:
    """Present literal DTS includes to CPP as one translation unit."""

    def __init__(self, directory: Path, resolver: SourceResolver) -> None:
        self.directory = directory
        self.resolver = resolver
        self.staged: dict[Path, Path] = {}
        self.contents: dict[Path, str] = {}
        self.unchanged: set[Path] = set()

    def prepare(self, path: Path, text: str) -> str:
        """Convert DTS includes and preserve quote lookup and line numbers."""
        prepared = []
        next_line = 1
        for line_number, line, directive in source_lines(text):
            if line_number != next_line:
                prepared.append(f"#line {line_number}\n")
            if directive is not None:
                line = self._include(path, line, directive)
            prepared.append(line.rstrip("\n") + "\n")
            next_line = line_number + 1
        return "".join(prepared)

    def _include(self, source: Path, line: str, directive: IncludeDirective) -> str:
        native = line.lstrip().startswith("/include/")
        if native and not self.resolver.is_relative_include(directive.path):
            return "#error /include/ requires a relative path without '..'\n"
        target = self.resolver.resolve_include(directive.path, source.parent,
                                               directive.kind)
        if target is None:
            # CPP only reports #error for branches that are actually active.
            return f'#error DTS include not found: "{directive.path}"\n' if native else line
        if self._needs_staging(target):
            target = self._stage(target)
        elif directive.kind != DirectiveParser.INCLUDE_KIND_QUOTE:
            return line
        return f'#include "{target.as_posix()}"\n'

    def _read(self, path: Path) -> str:
        if path not in self.contents:
            try:
                self.contents[path] = path.read_text(encoding="utf-8")
            except (OSError, UnicodeError):
                # CPP will diagnose a directly included file if it is active.
                self.contents[path] = ""
        return self.contents[path]

    def _needs_staging(self, path: Path) -> bool:
        """Leave ordinary C includes in place unless their DTS subtree needs rewriting."""
        seen: set[Path] = set()
        pending = [path]
        while pending:
            source = pending.pop()
            if source in seen or source in self.unchanged:
                continue
            if source in self.staged:
                return True
            seen.add(source)
            for _, line, directive in source_lines(self._read(source)):
                if directive is None:
                    continue
                if line.lstrip().startswith("/include/"):
                    return True
                target = self.resolver.resolve_include(
                    directive.path, source.parent, directive.kind)
                if target is not None:
                    pending.append(target)
        self.unchanged.update(seen)
        return False

    def _stage(self, path: Path) -> Path:
        if path not in self.staged:
            staged = self.directory / f"{len(self.staged)}{path.suffix}"
            # Register before traversing includes so C guards can handle cycles.
            self.staged[path] = staged
            text = _source_marker(path) + self.prepare(path, self._read(path))
            staged.write_text(text, encoding="utf-8")
        return self.staged[path]


@dataclass(frozen=True, slots=True)
class CppOptions:
    """Options for one external preprocessor invocation."""

    include_dirs: tuple[str, ...] = ()


@dataclass(slots=True)
class PreprocessedUnit:
    """Text and source mapping produced by the preprocessor stage."""

    text: str
    source_file: SourceFile


class CppPreprocessor:
    """Run an external C preprocessor and return preprocessed text."""

    _CPP_CANDIDATES = ("gcc", "clang", "cpp")
    _DTS_V1_PATTERN = re.compile(r"^\s*/\s*dts-v1\s*/\s*;\s*$")
    _LINE_MARKER_PATTERN = re.compile(
        r'^\s*#\s+(\d+)\s+"([^"]+)"(?:\s+(.*))?$')

    def __init__(self, diagnostics: Diagnostics) -> None:
        """Initialize the adapter with a shared diagnostic sink."""
        self.diagnostics = diagnostics

    def preprocess(
            self,
            entry_file: str,
            options: CppOptions | None = None,
    ) -> PreprocessedUnit | None:
        """Preprocess one entry file with an external C preprocessor.

        Arguments:
            entry_file: Resolved input `.hts` or `.htsi` file path.
            options: Optional preprocessor options.

        Returns:
            A `PreprocessedUnit` when preprocessing succeeds, `None` otherwise.
        """
        options = options or CppOptions()
        entry_path = Path(entry_file).resolve()
        if not entry_path.is_file():
            self.diagnostics.error(
                ErrorCode.FILE_NOT_FOUND,
                f"file not found: '{entry_file}'",
            )
            return None

        candidates = [path for name in self._CPP_CANDIDATES
                      if (path := shutil.which(name)) is not None]
        if not candidates:
            return None

        try:
            raw_source_text = entry_path.read_text(encoding="utf-8")
        except (OSError, UnicodeError) as exc:
            self.diagnostics.error(
                ErrorCode.FILE_READ_ERROR,
                f"failed to read file '{entry_path}': {exc}",
            )
            return None

        self.diagnostics.register_source(str(entry_path), raw_source_text)
        resolver = SourceResolver([str(entry_path.parent), *options.include_dirs],
                                  self.diagnostics)
        try:
            with TemporaryDirectory(prefix="htc-cpp-") as directory:
                sources = _CppSources(Path(directory), resolver)
                text = sources.prepare(entry_path, raw_source_text)
                payload = _source_marker(entry_path) + text
                source_paths = {self._path_key(str(staged)): str(original)
                                for original, staged in sources.staged.items()}
                output = self._run_cpp(candidates, entry_path.parent, options,
                                       payload, sources.staged)
        except OSError as exc:
            self.diagnostics.error(
                ErrorCode.FILE_WRITE_ERROR, f"failed to stage DTS includes: {exc}")
            return None
        if output is None:
            return None
        text, line_map = self._parse_linemarkers(output, str(entry_path), source_paths)
        if not text.strip():
            self.diagnostics.error(
                ErrorCode.INCLUDE_ERROR,
                "C preprocessor produced empty output",
            )
            return None

        # Cache original text of all included files for accurate previews
        for mapped_file, _ in line_map:
            if mapped_file not in self.diagnostics.sources:
                try:
                    self.diagnostics.register_source(
                        mapped_file,
                        Path(mapped_file).read_text(encoding="utf-8"),
                    )
                except (OSError, UnicodeError):
                    pass

        return PreprocessedUnit(
            text=text,
            source_file=SourceFile(path=str(entry_path), text=text,
                                   line_map=line_map),
        )

    def _run_cpp(self, candidates: list[str], entry_dir: Path,
                 options: CppOptions, stdin_payload: str,
                 staged: dict[Path, Path]) -> str | None:
        """Try another preprocessor if the current executable silently fails."""
        failures = []
        for cpp in candidates:
            try:
                result = subprocess.run(
                    self._build_command(cpp, entry_dir, options),
                    input=stdin_payload, capture_output=True,
                    encoding="utf-8", errors="replace", check=False,
                )
            except OSError as exc:
                failures.append(f"{cpp}: {exc}")
                continue
            if result.returncode == 0:
                return result.stdout
            if result.stderr.strip() or result.stdout.strip():
                message = result.stderr.strip() or result.stdout.strip()
                for original, temporary in staged.items():
                    message = message.replace(temporary.as_posix(), str(original))
                    message = message.replace(str(temporary), str(original))
                self.diagnostics.error(
                    ErrorCode.INCLUDE_ERROR, "C preprocessor failed",
                ).add_note(message)
                return None
            failures.append(f"{cpp}: exit status {result.returncode}, no output")
        diagnostic = self.diagnostics.error(ErrorCode.INCLUDE_ERROR,
                                            "no external C preprocessor could run")
        for failure in failures:
            diagnostic.add_note(failure)
        return None

    @staticmethod
    def _build_command(cpp: str, entry_dir: Path,
                       options: CppOptions) -> list[str]:
        """Build the external preprocessor command line reading from stdin."""
        command = [
            cpp,
            "-E",
            "-x",
            "assembler-with-cpp",
            "-undef",
            "-D__DTS__",
            f"-I{entry_dir}",
            "-",
        ]
        for include_dir in options.include_dirs:
            command.insert(-1, f"-I{include_dir}")
        return command

    @staticmethod
    def _parse_linemarkers(text: str,
                           fallback_path: str,
                           source_paths: dict[str, str]) -> tuple[
        str, list[tuple[str, int]]]:
        """Strip GNU cpp linemarkers and build an output line map."""
        clean_lines: list[str] = []
        line_map: list[tuple[str, int]] = []
        current_file = fallback_path
        current_line = 1
        fallback_key = CppPreprocessor._path_key(fallback_path)
        seen_paths = {fallback_key}
        # Each frame represents one active CPP include.  The emit flag lets a
        # repeated include suppress its complete expansion, including nested
        # includes, until CPP returns to the including file.
        include_frames: list[bool] = [True]

        for line in text.splitlines():
            marker = CppPreprocessor._LINE_MARKER_PATTERN.match(line)
            if marker is not None:
                current_line = int(marker.group(1))
                raw_file = CppPreprocessor._unescape_linemarker_path(
                    marker.group(2))
                if raw_file in {"<stdin>", "<built-in>", "<command-line>",
                                "<command line>"}:
                    current_file = fallback_path
                else:
                    key = CppPreprocessor._path_key(raw_file)
                    current_file = source_paths.get(key, raw_file)
                flags = set((marker.group(3) or "").split())
                if "1" in flags:
                    path_key = CppPreprocessor._path_key(current_file)
                    emit_file = include_frames[-1] \
                                and path_key not in seen_paths
                    if emit_file:
                        seen_paths.add(path_key)
                    include_frames.append(emit_file)
                elif "2" in flags and len(include_frames) > 1:
                    include_frames.pop()
                continue
            # Included sources may be valid standalone HTC documents and carry
            # their own version tag; CPP flattens those tags into the entry
            # document, where only the entry source tag is meaningful
            is_included_version_tag = \
                CppPreprocessor._DTS_V1_PATTERN.fullmatch(line) is not None \
                and CppPreprocessor._path_key(current_file) != fallback_key
            if include_frames[-1]:
                clean_lines.append("" if is_included_version_tag else line)
                line_map.append((current_file, current_line))
            current_line += 1

        return "\n".join(clean_lines) + "\n", line_map

    @staticmethod
    def _unescape_linemarker_path(path: str) -> str:
        """Unescape C string escapes inside GNU cpp linemarker filenames."""
        return path.replace('\\"', '"').replace("\\\\", "\\")

    @staticmethod
    def _path_key(path: str) -> str:
        """Return a normalized key for comparing physical source paths."""
        return os.path.normcase(str(Path(path).resolve()))

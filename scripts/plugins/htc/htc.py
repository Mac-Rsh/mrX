#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
HTC command - Compile `.hts`/`.htsi` source files into C header output.

Runs the HTC preprocessing, lexing, parsing, semantic validation, and backend
macro emission pipeline for one input source file.

@copyright (c) 2024-2026, MacRsh

@license SPDX-License-Identifier: Apache-2.0
"""

from argparse import ArgumentParser, Namespace
from pathlib import Path
from tempfile import NamedTemporaryFile
import os

from framework.command import Command, CommandResult, CommandSpec
from framework.completion import DIRECTORY_COMPLETION, FILE_COMPLETION
from framework.completion import attach_path_completion
from framework.context import CommandContext
from .common import Diagnostics, ErrorCode
from .compiler import CompileOptions, HTCCompiler


class HTCCommand(Command):
    """Built-in command for compiling `.hts`/`.htsi` files."""

    DEFAULT_OUTPUT_PATH = "./include/mrX/mr_hardgen.h"

    spec = CommandSpec(
        name="htc",
        description="Compile an HTS or DTS source file into a C header",
    )

    def configure(self, parser: ArgumentParser) -> None:
        """Declare HTC command arguments."""
        attach_path_completion(parser.add_argument(
            "-i",
            "--input",
            required=True,
            help="Input .hts, .htsi, .dts, or .dtsi file path",
        ), FILE_COMPLETION)
        attach_path_completion(parser.add_argument(
            "-o",
            "--output",
            default=None,
            help=f"Output '.h' file path (default: {self.DEFAULT_OUTPUT_PATH})",
        ), FILE_COMPLETION)
        attach_path_completion(parser.add_argument(
            "-I",
            dest="include_dirs",
            action="append",
            default=[],
            help="Additional include search path (repeatable)",
        ), DIRECTORY_COMPLETION)
        parser.add_argument(
            "--no-cpp",
            action="store_true",
            help=("Use the built-in preprocessor instead of an external "
                  "C preprocessor"),
        )
        parser.add_argument(
            "--strict",
            action="store_true",
            help="Warn on known HTC syntax extensions to DTS",
        )
        parser.add_argument(
            "--emit-disabled-nodes",
            action="store_true",
            help="Generate query macros for disabled nodes without creating instances",
        )
        attach_path_completion(parser.add_argument(
            "-B",
            "--bindings",
            dest="binding_dirs",
            action="append",
            default=[],
            help=("Additional binding search directory or .binding.toml file "
                  "(repeatable)"),
        ), DIRECTORY_COMPLETION)
        parser.add_argument(
            "--no-default-bindings",
            action="store_true",
            help="Skip automatic loading of built-in drivers/ and arch/ bindings",
        )
        parser.add_argument(
            "--require-binding",
            action="store_true",
            help="Fail if an enabled node with compatible has no matching binding",
        )
        parser.add_argument(
            "--strict-bindings",
            action="store_true",
            help="Fail on undeclared properties when a binding matches",
        )

    def execute(self, context: CommandContext,
                arguments: Namespace) -> CommandResult:
        """Execute the HTC compilation workflow."""
        input_path = context.resolve_path(arguments.input)
        if not input_path.exists():
            return CommandResult.failure(
                f"Input file not found: {arguments.input}")

        output_path = context.resolve_optional_path(
            arguments.output, self.DEFAULT_OUTPUT_PATH)
        include_dirs = tuple(
            str(context.resolve_path(path))
            for path in (arguments.include_dirs or ())
        )

        binding_dirs: list[Path] = []
        if not arguments.no_default_bindings:
            for default_dir in ("drivers", "arch"):
                candidate = context.project_root / default_dir
                if candidate.is_dir():
                    binding_dirs.append(candidate)
        for raw_binding in (arguments.binding_dirs or ()):
            resolved_binding = context.resolve_path(raw_binding)
            if not resolved_binding.exists():
                return CommandResult.failure(
                    f"Binding path not found: {raw_binding}")
            binding_dirs.append(resolved_binding)

        context.console.write(f"Parsing: {input_path}")
        result = HTCCompiler().compile(
            CompileOptions(
                input_path,
                output_path,
                include_dirs=include_dirs,
                use_cpp=not arguments.no_cpp,
                strict=bool(arguments.strict),
                emit_disabled_nodes=arguments.emit_disabled_nodes,
                binding_dirs=tuple(binding_dirs),
                require_binding=bool(arguments.require_binding),
                strict_bindings=bool(arguments.strict_bindings),
            ))
        if result.ok and result.header_text is not None:
            if self._write_output(output_path, result.header_text,
                                  result.diagnostics):
                self._print_diagnostics(context, result.diagnostics)
                context.console.write(f"Build: {output_path}")
                return CommandResult.success()

        self._print_diagnostics(context, result.diagnostics)
        return CommandResult(exit_code=1)

    @staticmethod
    def _print_diagnostics(context: CommandContext,
                           diagnostics: Diagnostics) -> None:
        """Write collected compiler diagnostics when any are available."""
        if diagnostics.diagnostics:
            context.console.write(diagnostics.format_all())

    @staticmethod
    def _write_output(
            output_path: Path,
            header_text: str,
            diagnostics: Diagnostics,
    ) -> bool:
        """Write compiled header text only when content actually changed."""
        try:
            if output_path.is_file():
                try:
                    if output_path.read_text(encoding="utf-8") == header_text:
                        return True
                except OSError:
                    pass
            output_path.parent.mkdir(parents=True, exist_ok=True)
            with NamedTemporaryFile("w", encoding="utf-8", delete=False,
                                    dir=output_path.parent,
                                    prefix=f".{output_path.name}.",
                                    suffix=".tmp") as tmp_file:
                tmp_path = Path(tmp_file.name)
                tmp_file.write(header_text)
            try:
                os.replace(tmp_path, output_path)
            except OSError:
                tmp_path.unlink(missing_ok=True)
                raise
        except OSError as exc:
            diagnostics.error(
                ErrorCode.FILE_WRITE_ERROR,
                f"failed to write output file: '{output_path}'",
            ).add_note(str(exc))
            return False
        return True

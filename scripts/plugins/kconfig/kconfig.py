#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
Kconfig command - Process Kconfig files and generate a C header.

@copyright (c) 2024-2026, MacRsh

@license SPDX-License-Identifier: Apache-2.0
"""

from argparse import ArgumentParser, Namespace
from pathlib import Path
import subprocess
import sys

from framework.command import Command, CommandResult, CommandSpec
from framework.completion import FILE_COMPLETION, attach_path_completion
from framework.context import CommandContext


class KconfigCommand(Command):
    """Built-in command for processing Kconfig configuration files."""

    DEFAULT_KCONFIG_PATH = "Kconfig"
    DEFAULT_CONFIG_PATH = ".config"
    DEFAULT_OUTPUT_PATH = "./include/mrX/mr_config.h"

    spec = CommandSpec(
        name="kconfig",
        description="Process Kconfig and generate a C header",
        version="1.1.0",
    )

    def configure(self, parser: ArgumentParser) -> None:
        """Declare Kconfig command arguments."""
        attach_path_completion(parser.add_argument(
            "-k",
            "--kconfig",
            default=None,
            help=f"Kconfig file path (default: {self.DEFAULT_KCONFIG_PATH})",
        ), FILE_COMPLETION)
        attach_path_completion(parser.add_argument(
            "-c",
            "--config",
            default=None,
            help=f".config file path (default: {self.DEFAULT_CONFIG_PATH})",
        ), FILE_COMPLETION)
        attach_path_completion(parser.add_argument(
            "-o",
            "--output",
            default=None,
            help=("Output header file path "
                  f"(default: {self.DEFAULT_OUTPUT_PATH})"),
        ), FILE_COMPLETION)
        attach_path_completion(parser.add_argument(
            "-r",
            "--requires",
            action="append",
            default=[],
            help="Module requirement TOML file path (can be repeated)",
        ), FILE_COMPLETION)
        parser.add_argument(
            "--no-ui",
            action="store_true",
            help="Disable menuconfig UI",
        )
        parser.add_argument(
            "--defaults",
            action="store_true",
            help="Create a new config and header from Kconfig defaults without opening the UI",
        )

    def execute(self, context: CommandContext,
                arguments: Namespace) -> CommandResult:
        """Run menuconfig if requested, then normalize and export the config."""
        kconfig_path = context.resolve_optional_path(
            arguments.kconfig, self.DEFAULT_KCONFIG_PATH)
        config_path = context.resolve_optional_path(
            arguments.config, self.DEFAULT_CONFIG_PATH)
        output_path = context.resolve_optional_path(
            arguments.output, self.DEFAULT_OUTPUT_PATH)
        requires_paths = list(dict.fromkeys(
            context.resolve_path(path) for path in arguments.requires
        ))
        if not kconfig_path.is_file():
            return CommandResult.failure(f"Kconfig file not found: {kconfig_path}")
        if len({kconfig_path, config_path, output_path}) != 3:
            return CommandResult.failure(
                "Kconfig, config, and output must be different files")
        for req_path in requires_paths:
            if not req_path.is_file():
                return CommandResult.failure(
                    f"Requirement file not found: {req_path}")
            if req_path in (config_path, output_path):
                return CommandResult.failure(
                    f"Requirement file cannot be overwritten: {req_path}")
        if arguments.defaults and config_path.exists():
            return CommandResult.failure(
                f"Config already exists: {config_path}. Use --no-ui to export it "
                "or pass a new path with --config.")

        # Kconfiglib reads cwd and environment when resolving `source` and
        # expanding variables. Use the same process settings for both stages.
        environment = dict(context.environment, KCONFIG_CONFIG=str(config_path))
        export_script = str(Path(__file__).with_name("export.py"))
        command = [sys.executable, export_script,
                   str(kconfig_path), str(config_path), str(output_path)]
        for req_path in requires_paths:
            command.extend(["--requires", str(req_path)])

        interactive = not (arguments.no_ui or arguments.defaults)
        if interactive:
            if requires_paths:
                prep_error = self._run_export(
                    [*command, "--prepare-only"],
                    context.project_root, environment,
                )
                if prep_error is not None:
                    return CommandResult.failure(prep_error)
            try:
                subprocess.run(
                    [sys.executable, "-m", "menuconfig", str(kconfig_path)],
                    check=True, cwd=context.project_root, env=environment,
                )
            except (OSError, subprocess.CalledProcessError) as exc:
                return CommandResult.failure(f"Showing menuconfig failed: {exc}")

        if not arguments.defaults and not config_path.is_file():
            return CommandResult.failure(
                f"Config file not found: {config_path}. Use --defaults to create it "
                "or save a configuration in menuconfig.")

        if arguments.defaults:
            command.append("--defaults")
        if interactive and requires_paths:
            command.append("--validate-only")

        export_error = self._run_export(command, context.project_root, environment)
        if export_error is not None:
            return CommandResult.failure(export_error)

        context.console.write(f"Build: {output_path}")
        return CommandResult.success()

    @staticmethod
    def _run_export(command: list[str], cwd: Path,
                    environment: dict[str, str]) -> str | None:
        try:
            subprocess.run(
                command,
                check=True, cwd=cwd, env=environment,
                stderr=subprocess.PIPE, text=True, errors="replace",
            )
        except subprocess.CalledProcessError as exc:
            return (exc.stderr.strip()
                    or f"Kconfig export exited with code {exc.returncode}")
        except OSError as exc:
            return f"Failed to start Kconfig export: {exc}"
        return None

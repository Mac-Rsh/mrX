#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
Application composition, plugin loading, and top-level dispatch.

@copyright (c) 2024-2026, MacRsh

@license SPDX-License-Identifier: Apache-2.0
"""

from collections.abc import Sequence
from pathlib import Path
from typing import TextIO
import sys

from .builtins import CdCommand, ClearCommand, ExitCommand, HelpCommand
from .builtins import HistoryCommand, ListCommand, PwdCommand, QuitCommand
from .builtins import print_general_help
from .console import Console
from .context import CommandContext, SessionState, current_environment
from .context import detect_project_root, read_project_version
from .diagnostics import Diagnostic, DiagnosticLevel
from .parser import CommandParser
from .plugin import ApplicationServices, load_plugin_catalog
from .registry import CommandRegistry
from .runner import CommandRunner

PROGRAM = "python scripts"


class Application:
    """Coordinate mode selection, plugin loading, and command dispatch."""

    def __init__(
            self,
            name: str,
            version: str,
            project_root: Path,
            registry: CommandRegistry,
            parser: CommandParser,
            runner: CommandRunner,
            console: Console,
            session: SessionState,
            startup_diagnostics: Sequence[Diagnostic] = (),
    ) -> None:
        """Create a fully composed command application."""
        self.name = name
        self.version = version
        self.project_root = project_root
        self.registry = registry
        self.parser = parser
        self.runner = runner
        self.console = console
        self.session = session
        self.startup_diagnostics = tuple(startup_diagnostics)

    def run(
            self,
            arguments: Sequence[str],
            input_stream: TextIO = sys.stdin,
    ) -> int:
        """Run one CLI invocation and return its process exit code."""
        return self._run_parsed(*self._parse_global_options(arguments), input_stream)

    def _run_parsed(self, argv: list[str], verbose: bool, no_color: bool,
                    input_stream: TextIO) -> int:
        """Select a mode after consuming global options."""
        if no_color:
            self.console.set_color(False)
        if self._show_global_action(argv, self.console):
            return 0

        if self.startup_diagnostics:
            self.console.diagnostics(self.startup_diagnostics)

        if not argv or argv == ["shell"]:
            if self._is_interactive(input_stream):
                return self._run_shell(verbose)
            print_general_help(self.console, self.registry, PROGRAM)
            return 0

        return self._dispatch(argv, self.console, verbose, interactive=False)

    def execute(
            self,
            arguments: Sequence[str],
            verbose: bool = False,
            interactive: bool = False,
    ) -> int:
        """Resolve, parse, and execute one command invocation."""
        argv, extra_verbose, no_color = self._parse_global_options(arguments)
        if not argv:
            return 0

        console = self.console
        if no_color:
            if interactive:
                console = Console(
                    stdout=self.console.stdout,
                    stderr=self.console.stderr,
                    color=False,
                )
            else:
                self.console.set_color(False)

        if self._show_global_action(argv, console, interactive=interactive):
            return 0
        return self._dispatch(argv, console, verbose or extra_verbose,
                              interactive=interactive)

    def _dispatch(
            self, argv: list[str], console: Console, verbose: bool,
            *, interactive: bool,
    ) -> int:
        """Resolve and run a command after processing global options."""
        resolved = self.registry.resolve(argv)
        if resolved is None:
            console.diagnostic(Diagnostic(
                level=DiagnosticLevel.ERROR,
                code="COMMAND_NOT_FOUND",
                message=f"Unknown command: {argv[0]}",
                hint="Run 'help' or 'list' to see available commands",
            ))
            return 2
        node, remaining = resolved

        outcome = self.parser.parse(node, remaining)
        if outcome.exit_code is not None:
            for message, error in outcome.output:
                console.write(message, error=error, end="")
            return outcome.exit_code
        if outcome.arguments is None:
            console.diagnostic(Diagnostic(
                level=DiagnosticLevel.ERROR,
                code="PARSER_STATE_INVALID",
                message="Command parser returned no arguments",
            ))
            return 1

        context = CommandContext(
            project_root=self.project_root,
            session=self.session,
            environment=current_environment(),
            console=console,
            verbose=verbose,
            interactive=interactive,
        )
        return self.runner.run(node, context, outcome.arguments)

    def _run_shell(self, verbose: bool) -> int:
        """Create the prompt session and run the interactive loop."""
        from .completion import RegistryCompleter
        from .history import create_file_history
        from .shell import InteractiveShell

        completer = RegistryCompleter(
            self.registry, self.parser, self.session)
        shell = InteractiveShell(
            application=self,
            session=self.session,
            console=self.console,
            history=create_file_history(),
            completer=completer,
        )
        return shell.run(
            lambda arguments: self.execute(
                arguments, verbose=verbose, interactive=True)
        )

    @staticmethod
    def _parse_global_options(
            arguments: Sequence[str],
    ) -> tuple[list[str], bool, bool]:
        """Consume framework options that precede the command path."""
        verbose = False
        no_color = False
        for index, option in enumerate(arguments):
            if option == "--no-color":
                no_color = True
            elif option == "--verbose":
                verbose = True
            else:
                return list(arguments[index:]), verbose, no_color
        return [], verbose, no_color

    def _show_global_action(
            self, argv: list[str], console: Console, *, interactive: bool = False,
    ) -> bool:
        """Handle top-level help and version before command resolution."""
        if not argv:
            return False
        if argv[0] in {"--help", "-h"}:
            print_general_help(console, self.registry, PROGRAM,
                               interactive=interactive)
            return True
        if argv[0] == "--version":
            console.write(f"{self.name} {self.version}")
            return True
        return False

    def _is_interactive(self, input_stream: TextIO) -> bool:
        """Check whether both input and output are attached to a TTY."""
        input_is_tty = bool(getattr(input_stream, "isatty", lambda: False)())
        output_is_tty = bool(
            getattr(self.console.stdout, "isatty", lambda: False)())
        return input_is_tty and output_is_tty


def run_cli(arguments: Sequence[str]) -> int:
    """Load only the plugins needed for this one-shot invocation."""
    argv, verbose, no_color = Application._parse_global_options(arguments)
    application = create_application(command=argv[0] if argv else None)
    return application._run_parsed(argv, verbose, no_color, sys.stdin)


def create_application(*, command: str | None = None) -> Application:
    """Compose the full application unless scoped to one CLI command."""
    from plugins.catalog import plugins_for_command

    project_root = detect_project_root()
    console = Console()
    registry = CommandRegistry()
    parser = CommandParser(PROGRAM)
    session = SessionState(cwd=Path.cwd())
    diagnostics: list[Diagnostic] = []
    services = ApplicationServices(
        project_root=project_root,
        environment=current_environment(),
        console=console,
    )

    registry.register(HelpCommand(registry, parser, PROGRAM))
    registry.register(ListCommand(registry))
    registry.register(CdCommand(session))
    registry.register(PwdCommand())
    registry.register(ClearCommand())
    registry.register(HistoryCommand())
    registry.register(ExitCommand())
    registry.register(QuitCommand())

    catalog = load_plugin_catalog(services, plugins_for_command(command))
    diagnostics.extend(catalog.diagnostics)
    for plugin in catalog.plugins:
        try:
            registry.register_plugin(plugin)
        except Exception as exc:
            diagnostics.append(Diagnostic(
                level=DiagnosticLevel.ERROR,
                code="COMMAND_REGISTRATION_FAILED",
                message=f"Failed to register plugin '{plugin.name}': {exc}",
            ))

    return Application(
        name="mrX",
        version=read_project_version(project_root),
        project_root=project_root,
        registry=registry,
        parser=parser,
        runner=CommandRunner(),
        console=console,
        session=session,
        startup_diagnostics=diagnostics,
    )

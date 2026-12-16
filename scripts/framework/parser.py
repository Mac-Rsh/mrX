#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
Shared argparse integration for registered commands.

Parsers never call `sys.exit()`. Help and syntax errors are captured and
converted into process exit codes by the application.

@copyright (c) 2024-2026, MacRsh

@license SPDX-License-Identifier: Apache-2.0
"""

from argparse import Action, ArgumentParser, Namespace
from argparse import RawDescriptionHelpFormatter
from dataclasses import dataclass
from typing import TextIO
import sys

from .registry import CommandNode


class ParserExit(Exception):
    """Internal non-process exit raised by argparse actions."""

    def __init__(self, status: int,
                 output: tuple[tuple[str, bool], ...]) -> None:
        """Store the exit status and output of the parser that stopped."""
        super().__init__(status)
        self.status = status
        self.output = output


@dataclass(slots=True, frozen=True)
class ParseOutcome:
    """Successful arguments or captured parser output and an exit code."""

    arguments: Namespace | None
    exit_code: int | None = None
    output: tuple[tuple[str, bool], ...] = ()


class CommandArgumentParser(ArgumentParser):
    """Capture help and argument errors without exiting the process."""

    def __init__(self, *args, **kwargs) -> None:
        self._output: list[tuple[str, bool]] = []
        super().__init__(*args, **kwargs)

    def _print_message(
            self, message: str | None, file: TextIO | None = None,
    ) -> None:
        if message:
            self._output.append((message, file is sys.stderr))

    def exit(self, status: int = 0, message: str | None = None) -> None:
        if message:
            self._output.append((message, status != 0))
        output = tuple(self._output)
        self._output.clear()
        raise ParserExit(status, output)

    def error(self, message: str) -> None:
        self._print_message(self.format_usage(), sys.stderr)
        self.exit(2, f"{self.prog}: error: {message}\n")


def make_parser(prog: str, description: str = "") -> CommandArgumentParser:
    """Create a command parser with a stable help formatter."""
    return CommandArgumentParser(
        prog=prog,
        description=description,
        formatter_class=RawDescriptionHelpFormatter,
    )


class CommandParser:
    """Build and run argument parsers from registered command definitions."""

    def __init__(self, program: str) -> None:
        """Create a parser factory for one CLI program name."""
        self.program = program

    def build(self, node: CommandNode) -> ArgumentParser:
        """Build a non-exiting parser from one command definition."""
        parser = node.command.create_parser(self.program_for(node))
        visible_children = sorted(
            (child for child in node.children.values()
             if not child.command.spec.hidden),
            key=lambda child: child.command.spec.name,
        )
        if visible_children:
            width = max(len(child.command.spec.name)
                        for child in visible_children)
            lines = ["subcommands:"]
            for child in visible_children:
                spec = child.command.spec
                lines.append(
                    f"  {spec.name.ljust(width)}  {spec.description}")
            subcommand_text = "\n".join(lines)
            parser.epilog = (
                f"{subcommand_text}\n\n{parser.epilog}"
                if parser.epilog else subcommand_text
            )
        return parser

    def parse(self, node: CommandNode, arguments: list[str]) -> ParseOutcome:
        """Parse arguments for one resolved command node."""
        parser = self.build(node)
        try:
            namespace = parser.parse_args(arguments)
        except ParserExit as exc:
            return ParseOutcome(
                arguments=None,
                exit_code=exc.status,
                output=exc.output,
            )
        return ParseOutcome(arguments=namespace)

    def format_help(self, node: CommandNode) -> str:
        """Render generated help for one command node."""
        return self.build(node).format_help()

    def program_for(self, node: CommandNode) -> str:
        """Return the copy-paste program name for one command path."""
        return " ".join((self.program, *node.path))


def option_actions(parser: ArgumentParser) -> list[Action]:
    """Return option actions declared on one parser."""
    return [action for action in parser._actions if action.option_strings]


def positional_actions(parser: ArgumentParser) -> list[Action]:
    """Return positional actions declared on one parser."""
    actions: list[Action] = []
    for action in parser._actions:
        if action.option_strings:
            continue
        actions.append(action)
    return actions


def action_takes_value(action: Action) -> bool:
    """Return whether an option action consumes a following argument."""
    if action.nargs == 0:
        return False
    name = type(action).__name__
    if name in {
        "_StoreTrueAction",
        "_StoreFalseAction",
        "_CountAction",
        "_HelpAction",
        "_VersionAction",
    }:
        return False
    return bool(action.option_strings)


def action_is_repeatable(action: Action) -> bool:
    """Return whether an option may be supplied more than once."""
    name = type(action).__name__
    if name in {
        "_AppendAction",
        "_AppendConstAction",
        "_CountAction",
        "_ExtendAction",
    }:
        return True
    return action.nargs in {"*", "+"}

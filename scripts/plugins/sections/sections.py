#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
Sections command - Insert managed linker section collection rules or emit
standalone GNU ld INSERT AFTER/BEFORE fragments.

Loads one or more TOML section description files, merges and groups entries by
output section, then updates managed blocks inside a GNU ld linker script or
generates an independent fragment script.

@copyright (c) 2024-2026, MacRsh

@license SPDX-License-Identifier: Apache-2.0
"""

from argparse import ArgumentParser, Namespace
from collections.abc import Iterator
from dataclasses import dataclass
from difflib import unified_diff
from pathlib import Path
import re
from shutil import copymode
from tempfile import NamedTemporaryFile
import tomllib

from framework.completion import FILE_COMPLETION, attach_path_completion
from framework.command import Command, CommandResult, CommandSpec
from framework.context import CommandContext

_ALLOWED_SECTION_KEYS = frozenset({
    "name",
    "input",
    "output",
    "keep",
    "sort",
    "comment",
    "align",
    "start_symbol",
    "end_symbol",
    "region",
    "load_region",
    "type",
})
_ALLOWED_SECTION_TYPES = frozenset({"NOLOAD", "DSECT", "COPY", "INFO", "OVERLAY"})
_SYMBOL_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")
_OUTPUT_RE = re.compile(r'^[^\s{}():;="]+$')
_ALIGN_LINE_RE = re.compile(r"^\.\s*=\s*ALIGN\(\d+\)\s*;$")
_PROVIDE_LINE_RE = re.compile(
    r"^PROVIDE\(\s*[A-Za-z_][A-Za-z0-9_]*\s*=\s*\.\s*\)\s*;$"
)
_RULE_LINE_RE = re.compile(r"^(?:\*\(.+\)|KEEP\(\*\(.+\)\))$")


@dataclass(slots=True, frozen=True)
class SectionEntry:
    """One validated linker section rule entry."""

    name: str
    input: str
    output: str
    keep: bool
    sort: bool
    comment: str = ""
    align: int | None = None
    start_symbol: str = ""
    end_symbol: str = ""
    region: str = ""
    load_region: str = ""
    section_type: str = ""

    def has_extra_directives(self) -> bool:
        """Return whether the entry emits ALIGN or PROVIDE directives."""
        return bool(self.align is not None or self.start_symbol or self.end_symbol)


@dataclass(slots=True, frozen=True)
class BlockSpan:
    """Resolved brace block span inside the linker script text."""

    start: int
    open_brace: int
    close_brace: int


class SectionsCommand(Command):
    """Built-in command for updating linker section collection rules."""

    DEFAULT_CONFIG_PATH = "sections.toml"
    INDENT = "    "
    TAG_PREFIX = "@mrX: "
    SECTIONS_NAME = "SECTIONS"
    SECTIONS_ERROR = (
        f"Failed to find `{SECTIONS_NAME} {{ ... }}` in linker script"
    )
    NON_CODE = re.compile(
        r'/\*[\s\S]*?(?:\*/|\Z)|//[^\r\n]*|#[^\r\n]*|"(?:\\[\s\S]|[^"\\])*(?:"|\Z)'
    )

    spec = CommandSpec(
        name="sections",
        description="Insert managed linker section rules or emit INSERT fragments",
        version="1.1.0",
    )

    def configure(self, parser: ArgumentParser) -> None:
        """Declare sections command arguments."""
        attach_path_completion(parser.add_argument(
            "-i",
            "--input",
            default=None,
            help="Target linker script '.ld' file path (inject mode)",
        ), FILE_COMPLETION)
        attach_path_completion(parser.add_argument(
            "-o",
            "--output",
            default=None,
            help=("Write to a separate file (default: update --input in inject "
                  "mode; required with --insert-after/--insert-before)"),
        ), FILE_COMPLETION)
        attach_path_completion(parser.add_argument(
            "-c",
            "--config",
            action="append",
            default=None,
            help=("Section TOML file path (can be repeated; "
                  f"default: {self.DEFAULT_CONFIG_PATH})"),
        ), FILE_COMPLETION)
        insert_group = parser.add_mutually_exclusive_group()
        insert_group.add_argument(
            "--insert-after",
            default=None,
            metavar="SECTION",
            help="Emit a standalone linker fragment with `INSERT AFTER SECTION;`",
        )
        insert_group.add_argument(
            "--insert-before",
            default=None,
            metavar="SECTION",
            help="Emit a standalone linker fragment with `INSERT BEFORE SECTION;`",
        )
        parser.add_argument(
            "--dry-run",
            action="store_true",
            help="Show the linker script diff without writing files",
        )
        parser.add_argument(
            "--check",
            action="store_true",
            help="Verify target output is up to date without writing files",
        )

    def execute(self, context: CommandContext,
                arguments: Namespace) -> CommandResult:
        """Execute the linker section update or fragment generation workflow."""
        if arguments.config:
            config_paths = [context.resolve_path(path) for path in arguments.config]
        else:
            config_paths = [
                context.resolve_path(self.DEFAULT_CONFIG_PATH, project=True)
            ]

        for config_path in config_paths:
            if not config_path.is_file():
                return CommandResult.failure(
                    f"Section config file not found: {config_path}"
                )

        insert_clause = self._resolve_insert_clause(arguments)
        if isinstance(insert_clause, CommandResult):
            return insert_clause

        try:
            sections = self._load_sections_many(config_paths)
        except (OSError, ValueError) as exc:
            return CommandResult.failure(str(exc))

        if insert_clause is not None:
            return self._execute_fragment_mode(
                context, arguments, config_paths, sections, insert_clause
            )
        return self._execute_inject_mode(
            context, arguments, config_paths, sections
        )

    def _resolve_insert_clause(
        self, arguments: Namespace
    ) -> tuple[str, str] | CommandResult | None:
        if arguments.insert_after is not None:
            anchor = arguments.insert_after.strip()
            direction = "AFTER"
        elif arguments.insert_before is not None:
            anchor = arguments.insert_before.strip()
            direction = "BEFORE"
        else:
            return None

        if not self._is_valid_output_section(anchor):
            return CommandResult.failure(
                f"Invalid insert anchor section: {anchor!r}"
            )
        if arguments.input is not None:
            return CommandResult.failure(
                "--input cannot be used with --insert-after or --insert-before"
            )
        if arguments.output is None:
            return CommandResult.failure(
                "--output is required with --insert-after or --insert-before"
            )
        return (direction, anchor)

    def _execute_fragment_mode(
        self,
        context: CommandContext,
        arguments: Namespace,
        config_paths: list[Path],
        sections: list[SectionEntry],
        insert_clause: tuple[str, str],
    ) -> CommandResult:
        output_path = context.resolve_path(arguments.output)
        if output_path in config_paths:
            return CommandResult.failure(
                "The output cannot overwrite a section config"
            )

        try:
            direction, anchor = insert_clause
            rendered_text = self._render_fragment(sections, direction, anchor)
            rendered_bytes = rendered_text.encode("utf-8")
            existing_bytes = (
                output_path.read_bytes() if output_path.is_file() else None
            )
            existing_text = (
                existing_bytes.decode("utf-8") if existing_bytes is not None else ""
            )

            if arguments.dry_run:
                self._print_diff(
                    context, output_path, output_path, existing_text, rendered_text
                )
                return CommandResult.success()

            if arguments.check:
                if existing_bytes == rendered_bytes:
                    context.console.write(f"Up to date: {output_path}")
                    return CommandResult.success()
                self._print_diff(
                    context, output_path, output_path, existing_text, rendered_text
                )
                return CommandResult.failure(
                    f"Linker fragment is out of date: {output_path}"
                )

            if existing_bytes == rendered_bytes:
                context.console.write(f"Up to date: {output_path}")
                return CommandResult.success()

            self._write_output(output_path, rendered_bytes, None)
        except (OSError, UnicodeDecodeError, ValueError) as exc:
            return CommandResult.failure(str(exc))

        context.console.write(f"Build: {output_path}")
        return CommandResult.success()

    def _execute_inject_mode(
        self,
        context: CommandContext,
        arguments: Namespace,
        config_paths: list[Path],
        sections: list[SectionEntry],
    ) -> CommandResult:
        if arguments.input is None:
            return CommandResult.failure(
                "--input is required unless --insert-after or --insert-before is used"
            )

        input_path = context.resolve_path(arguments.input)
        if not input_path.is_file():
            return CommandResult.failure(
                f"Linker script file not found: {arguments.input}"
            )

        output_path = context.resolve_optional_path(arguments.output, input_path)
        if output_path in config_paths:
            return CommandResult.failure(
                "The output cannot overwrite a section config"
            )

        try:
            original = input_path.read_bytes()
            linker_text = original.decode("utf-8")
            updated_text = self._update_linker_script(linker_text, sections)
            updated_bytes = updated_text.encode("utf-8")

            if arguments.dry_run:
                self._print_diff(
                    context, input_path, output_path, linker_text, updated_text
                )
                return CommandResult.success()

            if output_path == input_path:
                target_bytes = original
            else:
                target_bytes = output_path.read_bytes() if output_path.is_file() else None
            if target_bytes == updated_bytes:
                context.console.write(f"Up to date: {output_path}")
                return CommandResult.success()

            if arguments.check:
                target_text = (
                    target_bytes.decode("utf-8") if target_bytes is not None else ""
                )
                self._print_diff(
                    context, output_path, output_path, target_text, updated_text
                )
                return CommandResult.failure(
                    f"Linker script is out of date: {output_path}"
                )

            self._write_output(output_path, updated_bytes, input_path)
        except (OSError, UnicodeDecodeError, ValueError) as exc:
            return CommandResult.failure(str(exc))

        context.console.write(f"Build: {output_path}")
        return CommandResult.success()

    @staticmethod
    def _print_diff(context: CommandContext, source: Path, output: Path,
                    original: str, updated: str) -> None:
        if original == updated:
            context.console.write(f"No section changes: {source}")
            return
        diff = unified_diff(original.splitlines(), updated.splitlines(),
                            fromfile=str(source), tofile=str(output), lineterm="")
        for line in diff:
            context.console.write(line)

    @staticmethod
    def _write_output(path: Path, content: bytes, source: Path | None) -> None:
        """Stage the complete output beside its destination before replacing it."""
        path.parent.mkdir(parents=True, exist_ok=True)
        with NamedTemporaryFile(dir=path.parent, delete=False) as handle:
            staged = Path(handle.name)
        try:
            staged.write_bytes(content)
            mode_source = path if path.exists() else source
            if mode_source is not None and mode_source.exists():
                copymode(mode_source, staged)
            staged.replace(path)
        finally:
            staged.unlink(missing_ok=True)

    @classmethod
    def _load_sections_many(
        cls, config_paths: list[Path]
    ) -> list[SectionEntry]:
        """Load, merge, and conflict-check one or more section TOML files."""
        merged: list[SectionEntry] = []
        seen_by_name: dict[str, tuple[SectionEntry, Path]] = {}
        seen_symbols: dict[str, tuple[str, Path]] = {}

        for config_path in config_paths:
            entries = cls._load_sections(config_path)
            for entry in entries:
                existing = seen_by_name.get(entry.name)
                if existing is not None:
                    prev_entry, prev_path = existing
                    if prev_entry == entry:
                        continue
                    raise ValueError(
                        f"Conflicting section '{entry.name}' between "
                        f"{prev_path} and {config_path}"
                    )

                for sym in (entry.start_symbol, entry.end_symbol):
                    if not sym:
                        continue
                    sym_owner = seen_symbols.get(sym)
                    if sym_owner is not None:
                        prev_name, prev_path = sym_owner
                        raise ValueError(
                            f"Duplicate section symbol '{sym}' in section "
                            f"'{entry.name}' ({config_path}); already declared "
                            f"by '{prev_name}' ({prev_path})"
                        )
                    seen_symbols[sym] = (entry.name, config_path)

                seen_by_name[entry.name] = (entry, config_path)
                merged.append(entry)

        return merged

    @classmethod
    def _load_sections(cls, config_path: Path) -> list[SectionEntry]:
        """Load and validate one section TOML file."""
        try:
            with config_path.open("rb") as file:
                data = tomllib.load(file)
        except tomllib.TOMLDecodeError as exc:
            raise ValueError(
                f"Invalid section TOML file: {config_path} ({exc})") from exc

        section_items = data.get("section")
        if not isinstance(section_items, list):
            raise ValueError(f"Missing table: [[section]] ({config_path})")

        sections: list[SectionEntry] = []
        for index, item in enumerate(section_items, start=1):
            sections.append(cls._build_section_entry(config_path, index, item))

        if not sections:
            raise ValueError(f"Empty section config: {config_path}")

        return sections

    @classmethod
    def _build_section_entry(cls, config_path: Path, index: int,
                             item: object) -> SectionEntry:
        """Validate one `[[section]]` entry."""
        if not isinstance(item, dict):
            raise ValueError(
                f"Invalid [[section]] entry #{index}: {config_path}")

        unknown = sorted(set(item.keys()) - _ALLOWED_SECTION_KEYS)
        if unknown:
            raise ValueError(
                f"Unknown field(s) {', '.join(unknown)} in "
                f"section[{index}] ({config_path})"
            )

        name = cls._require_text_field(config_path, index, item, "name")
        input_name = cls._require_text_field(config_path, index, item, "input")
        output = cls._require_text_field(config_path, index, item, "output")
        keep = cls._require_bool_field(config_path, index, item, "keep")
        sort = cls._require_bool_field(config_path, index, item, "sort")
        comment = cls._optional_text_field(config_path, index, item, "comment")
        align = cls._optional_align_field(config_path, index, item)
        start_symbol = cls._optional_symbol_field(
            config_path, index, item, "start_symbol"
        )
        end_symbol = cls._optional_symbol_field(
            config_path, index, item, "end_symbol"
        )
        region = cls._optional_symbol_field(config_path, index, item, "region")
        load_region = cls._optional_symbol_field(
            config_path, index, item, "load_region"
        )
        section_type = cls._optional_section_type_field(config_path, index, item)

        if start_symbol and end_symbol and start_symbol == end_symbol:
            raise ValueError(
                f"start_symbol and end_symbol must differ: "
                f"section[{index}] ({config_path})"
            )
        if any(delimiter in (comment or name) for delimiter in ("\n", "\r", "*/")):
            raise ValueError(
                f"Invalid section tag: section[{index}] ({config_path})")
        if not cls._is_valid_output_section(output):
            raise ValueError(
                f"Invalid output section: section[{index}].output ({config_path})")
        if any(delimiter in input_name
               for delimiter in ("\n", "\r", "{", "}", "/*", "*/")):
            raise ValueError(
                f"Invalid input pattern: section[{index}].input ({config_path})")

        return SectionEntry(
            name=name,
            input=input_name,
            output=output,
            keep=keep,
            sort=sort,
            comment=comment,
            align=align,
            start_symbol=start_symbol,
            end_symbol=end_symbol,
            region=region,
            load_region=load_region,
            section_type=section_type,
        )

    @staticmethod
    def _is_valid_output_section(output: str) -> bool:
        return bool(
            _OUTPUT_RE.fullmatch(output)
            and not any(delim in output for delim in ("/*", "//", "#"))
        )

    @staticmethod
    def _require_text_field(config_path: Path, index: int, item: dict,
                            key: str) -> str:
        """Read one required non-empty string field from a section entry."""
        value = item.get(key)
        if not isinstance(value, str) or not value.strip():
            raise ValueError(
                f"Missing field: section[{index}].{key} ({config_path})")
        return value.strip()

    @staticmethod
    def _optional_text_field(config_path: Path, index: int, item: dict,
                             key: str) -> str:
        """Read one optional string field from a section entry."""
        value = item.get(key, "")
        if not isinstance(value, str):
            raise ValueError(
                f"Invalid field: section[{index}].{key} ({config_path})")
        return value.strip()

    @staticmethod
    def _require_bool_field(config_path: Path, index: int, item: dict,
                            key: str) -> bool:
        """Read one required boolean field from a section entry."""
        value = item.get(key)
        if not isinstance(value, bool):
            raise ValueError(
                f"Invalid field: section[{index}].{key} ({config_path})")
        return value

    @staticmethod
    def _optional_align_field(config_path: Path, index: int,
                              item: dict) -> int | None:
        """Read an optional positive power-of-two alignment."""
        if "align" not in item:
            return None
        value = item["align"]
        if (not isinstance(value, int) or isinstance(value, bool)
                or value <= 0 or (value & (value - 1)) != 0):
            raise ValueError(
                f"Invalid field: section[{index}].align must be a positive "
                f"power of two ({config_path})"
            )
        return value

    @staticmethod
    def _optional_symbol_field(config_path: Path, index: int, item: dict,
                               key: str) -> str:
        """Read an optional linker symbol identifier."""
        value = item.get(key, "")
        if not isinstance(value, str):
            raise ValueError(
                f"Invalid field: section[{index}].{key} ({config_path})")
        stripped = value.strip()
        if stripped and not _SYMBOL_RE.fullmatch(stripped):
            raise ValueError(
                f"Invalid linker symbol '{stripped}': "
                f"section[{index}].{key} ({config_path})"
            )
        return stripped

    @staticmethod
    def _optional_section_type_field(config_path: Path, index: int,
                                     item: dict) -> str:
        """Read an optional GNU ld output section type (e.g. NOLOAD)."""
        value = item.get("type", "")
        if not isinstance(value, str):
            raise ValueError(
                f"Invalid field: section[{index}].type ({config_path})")
        stripped = value.strip().upper()
        if stripped and stripped not in _ALLOWED_SECTION_TYPES:
            allowed = ", ".join(sorted(_ALLOWED_SECTION_TYPES))
            raise ValueError(
                f"Invalid section type '{value.strip()}': "
                f"section[{index}].type must be one of {allowed} ({config_path})"
            )
        return stripped

    @classmethod
    def _resolve_output_attrs(
        cls, output: str, items: list[SectionEntry]
    ) -> tuple[str, str, str]:
        """Resolve and consistency-check output-level type/region/load_region."""
        section_type = ""
        region = ""
        load_region = ""
        for item in items:
            if item.section_type:
                if section_type and section_type != item.section_type:
                    raise ValueError(
                        f"Conflicting section types for output '{output}': "
                        f"'{section_type}' vs '{item.section_type}'"
                    )
                section_type = item.section_type
            if item.region:
                if region and region != item.region:
                    raise ValueError(
                        f"Conflicting memory regions for output '{output}': "
                        f"'{region}' vs '{item.region}'"
                    )
                region = item.region
            if item.load_region:
                if load_region and load_region != item.load_region:
                    raise ValueError(
                        f"Conflicting load regions for output '{output}': "
                        f"'{load_region}' vs '{item.load_region}'"
                    )
                load_region = item.load_region
        return section_type, region, load_region

    @classmethod
    def _render_output_block(
        cls, output: str, items: list[SectionEntry],
        output_indent: str, newline: str
    ) -> str:
        """Render a complete GNU ld output section block."""
        section_type, region, load_region = cls._resolve_output_attrs(
            output, items
        )
        body_indent = output_indent + cls.INDENT
        managed_block = cls._render_managed_block(items, body_indent, newline)
        header = (
            f"{output_indent}{output} ({section_type}) :"
            if section_type
            else f"{output_indent}{output} :"
        )
        footer_parts = [f"{output_indent}}}"]
        if region:
            footer_parts.append(f"> {region}")
        if load_region:
            footer_parts.append(f"AT> {load_region}")
        footer = " ".join(footer_parts)
        return newline.join((
            header,
            f"{output_indent}{{",
            managed_block,
            footer,
        ))

    @classmethod
    def _render_fragment(
        cls, sections: list[SectionEntry], direction: str, anchor: str
    ) -> str:
        """Render a standalone GNU ld INSERT AFTER/BEFORE fragment script."""
        newline = "\n"
        grouped = cls._group_sections(sections)
        output_blocks = [
            cls._render_output_block(output, items, cls.INDENT, newline)
            for output, items in grouped.items()
        ]
        body = (newline * 2).join(output_blocks)
        return (
            "/* Generated by mrX sections. */\n\n"
            "SECTIONS\n"
            "{\n"
            f"{body}\n"
            "}\n"
            f"INSERT {direction} {anchor};\n"
        )

    @classmethod
    def _update_linker_script(cls, linker_text: str,
                              sections: list[SectionEntry]) -> str:
        """Update the managed blocks inside one linker script text."""
        grouped = cls._group_sections(sections)
        code = cls._mask_non_code(linker_text)
        blocks = cls._find_sections_blocks(code)
        if not blocks:
            raise ValueError(cls.SECTIONS_ERROR)

        # Only legacy scripts need a second scan after removing old markers.
        if "/* mrX sections " in linker_text:
            for output in grouped:
                legacy = cls._find_managed_block(linker_text, output, blocks)
                if legacy is None:
                    continue
                start, end = legacy
                linker_text = linker_text[:start] + linker_text[end:]
                code = cls._mask_non_code(linker_text)
                blocks = cls._find_sections_blocks(code)
                if not blocks:
                    raise ValueError(cls.SECTIONS_ERROR)

        # Work in source order against immutable offsets, then assemble once.
        newline = cls._newline(linker_text)
        seen: set[str] = set()
        bodies = []
        for block in blocks:
            cursor = block.open_brace + 1
            parts = []
            for output, span in cls._find_output_blocks(linker_text, code, block, grouped):
                if output in seen or span.open_brace < cursor:
                    raise ValueError(f"Ambiguous output section in linker script: {output}")
                seen.add(output)
                parts.append(linker_text[cursor:span.open_brace + 1])
                parts.append(cls._updated_output_body(
                    linker_text, span, grouped[output], newline))
                cursor = span.close_brace
            parts.append(linker_text[cursor:block.close_brace])
            bodies.append("".join(parts))

        indent = cls._line_indent(linker_text, blocks[0].start)
        missing = [
            cls._render_output_block(output, items, indent + cls.INDENT, newline)
            for output, items in grouped.items() if output not in seen
        ]
        if missing:
            bodies[0] = cls._insert_before_close(
                bodies[0], (newline * 2).join(missing), indent, newline)

        parts = []
        cursor = 0
        for block, body in zip(blocks, bodies):
            parts.extend((linker_text[cursor:block.open_brace + 1], body))
            cursor = block.close_brace
        parts.append(linker_text[cursor:])
        return "".join(parts)

    @staticmethod
    def _group_sections(
            sections: list[SectionEntry]) -> dict[str, list[SectionEntry]]:
        """Group section entries by output section while preserving order."""
        grouped: dict[str, list[SectionEntry]] = {}
        for item in sections:
            grouped.setdefault(item.output, []).append(item)
        return grouped

    @classmethod
    def _updated_output_body(cls, linker_text: str, output_span: BlockSpan,
                             items: list[SectionEntry], newline: str) -> str:
        """Render just the body, preserving the existing header and footer."""
        section_indent = cls._line_indent(linker_text, output_span.start)
        body_start = output_span.open_brace + 1
        body_end = output_span.close_brace
        body = linker_text[body_start:body_end]
        managed_entries = cls._find_generated_entries(body)
        if managed_entries:
            parts = []
            cursor = 0
            for start, end in managed_entries:
                parts.append(body[cursor:start])
                cursor = end
            parts.append(body[cursor:])
            body = "".join(parts)

        # An identical hand-written rule already satisfies a plain declaration.
        manual_rules = {line.strip() for line in cls._mask_non_code(body).splitlines()}
        items = [
            item for item in items
            if item.has_extra_directives() or cls._build_rule(item) not in manual_rules
        ]
        new_body = body
        if items:
            managed_block = cls._render_managed_block(
                items, section_indent + cls.INDENT, newline
            )
            if managed_entries:
                at = managed_entries[0][0]
                new_body = body[:at] + managed_block + newline + body[at:]
            else:
                new_body = cls._insert_before_close(body, managed_block,
                                                    section_indent, newline)

        return new_body

    @classmethod
    def _insert_before_close(cls, body: str, block: str,
                             indent: str, newline: str) -> str:
        """Insert complete lines without moving a closing brace's existing indent."""
        line_start = cls._line_start(body, len(body))
        if line_start and not body[line_start:].strip():
            prefix, suffix = body[:line_start], body[line_start:]
            separator = newline if prefix.strip() else ""
        else:
            prefix, suffix, separator = body, indent, newline
        return f"{prefix}{separator}{block}{newline}{suffix}"

    @staticmethod
    def _newline(text: str) -> str:
        match = re.search(r"\r?\n", text)
        return match.group() if match is not None else "\n"

    @classmethod
    def _render_managed_block(cls, items: list[SectionEntry],
                              indent: str, newline: str) -> str:
        """Render one managed block for one output section."""
        lines: list[str] = []
        for item in items:
            lines.append(f"{indent}{cls._build_tag_comment(item)}")
            if item.align is not None:
                lines.append(f"{indent}. = ALIGN({item.align});")
            if item.start_symbol:
                lines.append(f"{indent}PROVIDE({item.start_symbol} = .);")
            lines.append(f"{indent}{cls._build_rule(item)}")
            if item.end_symbol:
                lines.append(f"{indent}PROVIDE({item.end_symbol} = .);")
        return newline.join(lines)

    @classmethod
    def _find_generated_entries(cls, body: str) -> list[tuple[int, int]]:
        """Return spans of standalone ownership comments and their generated rules."""
        entries: list[tuple[int, int]] = []
        for comment in cls.NON_CODE.finditer(body):
            tag = comment.group()
            if not tag.startswith(f"/* {cls.TAG_PREFIX.rstrip()}") or "\n" in tag:
                continue
            start = cls._line_start(body, comment.start())
            cursor = cls._line_end(body, comment.end())
            if body[start:comment.start()].strip() or body[comment.end():cursor].strip():
                continue

            # Optional ALIGN line
            line_text, next_cursor = cls._next_nonempty_line(body, cursor)
            if line_text is None:
                continue
            if _ALIGN_LINE_RE.fullmatch(line_text):
                cursor = next_cursor
                line_text, next_cursor = cls._next_nonempty_line(body, cursor)
                if line_text is None:
                    continue

            # Optional start_symbol PROVIDE line
            if _PROVIDE_LINE_RE.fullmatch(line_text):
                cursor = next_cursor
                line_text, next_cursor = cls._next_nonempty_line(body, cursor)
                if line_text is None:
                    continue

            # Required section collection rule line
            if not _RULE_LINE_RE.fullmatch(line_text):
                continue
            entry_end = next_cursor

            # Optional end_symbol PROVIDE line
            trailing_text, trailing_end = cls._next_nonempty_line(body, entry_end)
            if trailing_text is not None and _PROVIDE_LINE_RE.fullmatch(trailing_text):
                entry_end = trailing_end

            entries.append((start, entry_end))
        return entries

    @classmethod
    def _next_nonempty_line(
        cls, body: str, cursor: int
    ) -> tuple[str | None, int]:
        """Skip blank lines and return (stripped_line, end_offset)."""
        while cursor < len(body):
            line_end = cls._line_end(body, cursor)
            stripped = body[cursor:line_end].strip()
            if stripped:
                return stripped, line_end
            cursor = line_end
        return None, cursor

    @classmethod
    def _build_tag_comment(cls, item: SectionEntry) -> str:
        """Build one tagged ownership comment for a generated section entry."""
        if item.comment:
            return f"/* {cls.TAG_PREFIX}{item.comment} */"
        return f"/* {cls.TAG_PREFIX}{item.name} */"

    @staticmethod
    def _build_rule(item: SectionEntry) -> str:
        """Build one linker collection rule from one section entry."""
        if item.sort:
            rule = f"*(SORT({item.input}))"
        else:
            rule = f"*({item.input})"

        if item.keep:
            rule = f"KEEP({rule})"
        return rule

    @classmethod
    def _find_managed_block(cls, linker_text: str,
                            output: str, blocks: list[BlockSpan]) -> tuple[int, int] | None:
        """Find an older marker pair on standalone comment lines in SECTIONS."""
        begin_marker = f"/* mrX sections begin: {output} */"
        end_marker = f"/* mrX sections end: {output} */"
        markers = []
        for match in cls.NON_CODE.finditer(linker_text):
            if match.group() not in (begin_marker, end_marker):
                continue
            start = cls._line_start(linker_text, match.start())
            end = cls._line_end(linker_text, match.end())
            if linker_text[start:match.start()].strip() or linker_text[match.end():end].strip():
                continue
            for block in blocks:
                if block.open_brace < start < end <= block.close_brace:
                    markers.append((match.group(), start, end, block))
                    break
        if not markers:
            return None
        if ([marker[0] for marker in markers] != [begin_marker, end_marker]
                or markers[0][3] != markers[1][3]):
            raise ValueError(f"Unpaired managed block markers: {output}")
        start, end = markers[0][1], markers[1][2]
        depth = 0
        for token in re.findall(r"[{}]", cls._mask_non_code(linker_text[start:end])):
            depth += 1 if token == "{" else -1
            if depth < 0:
                break
        if depth:
            raise ValueError(f"Managed block crosses section boundaries: {output}")
        return start, end

    @classmethod
    def _mask_non_code(cls, text: str) -> str:
        """Hide comments and string contents without shifting byte-independent offsets."""
        def mask(match: re.Match[str]) -> str:
            token = match.group()
            if token.startswith('"') and len(token) > 1 and token.endswith('"'):
                return '"' + re.sub(r"[^\r\n]", "~", token[1:-1]) + '"'
            return re.sub(r"[^\r\n]", " ", token)

        return cls.NON_CODE.sub(mask, text)

    @classmethod
    def _find_sections_blocks(cls, code: str) -> list[BlockSpan]:
        """Find top-level `SECTIONS { ... }` blocks in masked code."""
        blocks = []
        depth = 0
        header = None
        for match in re.finditer(r"\bSECTIONS\s*\{|[{}]", code):
            token = match.group()
            if token == "}":
                depth -= 1
                if depth < 0:
                    raise ValueError("Unmatched closing brace in linker script")
                if depth == 0 and header is not None:
                    blocks.append(BlockSpan(header.start(), header.end() - 1,
                                            match.start()))
                    header = None
            else:
                if depth == 0 and token.startswith("SECTIONS"):
                    header = match
                depth += 1
        if depth:
            raise ValueError("Unclosed brace in linker script")
        return blocks

    @classmethod
    def _find_output_blocks(
        cls, text: str, code: str, sections_span: BlockSpan,
        grouped: dict[str, list[SectionEntry]],
    ) -> Iterator[tuple[str, BlockSpan]]:
        """Match headers at the immediate level of a SECTIONS body."""
        start, end = sections_span.open_brace + 1, sections_span.close_brace
        tokens = re.compile(
            r'(?P<name>(?<![^\s{};])(?:[^\s{}():;="]+|"~*")(?=[\s:(]))|[{}()]'
        )
        depth = 0
        for token in tokens.finditer(code, start, end):
            if token.group("name"):
                if depth:
                    continue
                name = text[token.start():token.end()].strip('"')
                if name in grouped:
                    open_brace = cls._find_output_open_brace(code, token.end(), end)
                    if open_brace is not None:
                        yield name, BlockSpan(token.start(), open_brace,
                                              cls._find_matching_brace(code, open_brace))
            elif token.group() in ("{", "("):
                depth += 1
            else:
                depth -= 1

    @staticmethod
    def _find_output_open_brace(code: str, start: int, end: int) -> int | None:
        """Find the header's colon and opening brace, ignoring expression parentheses."""
        delimiters = re.compile(r"[():;{}]")
        parentheses = 0
        colon_seen = False
        for match in delimiters.finditer(code, start, end):
            token = match.group()
            if token == "(":
                parentheses += 1
            elif token == ")":
                parentheses -= 1
            elif not parentheses:
                if token == "{":
                    return match.start() if colon_seen else None
                if token in (";", "}"):
                    break
                colon_seen = True
        return None

    @staticmethod
    def _find_matching_brace(code: str, open_brace: int) -> int:
        """Find the matching closing brace in masked code."""
        depth = 1
        for match in re.compile(r"[{}]").finditer(code, open_brace + 1):
            depth += 1 if match.group() == "{" else -1
            if depth == 0:
                return match.start()
        raise ValueError("Unclosed brace in linker script")

    @staticmethod
    def _line_indent(text: str, index: int) -> str:
        """Return the leading indentation for the line containing `index`."""
        line_start = SectionsCommand._line_start(text, index)
        line_end = text.find("\n", line_start)
        if line_end < 0:
            line_end = len(text)

        indent = []
        for char in text[line_start:line_end]:
            if char not in (" ", "\t"):
                break
            indent.append(char)
        return "".join(indent)

    @staticmethod
    def _line_start(text: str, index: int) -> int:
        """Return the start offset of the line containing `index`."""
        line_start = text.rfind("\n", 0, index)
        return 0 if line_start < 0 else line_start + 1

    @staticmethod
    def _line_end(text: str, index: int) -> int:
        """Return the end offset of the line containing `index`."""
        line_end = text.find("\n", index)
        return len(text) if line_end < 0 else line_end + 1

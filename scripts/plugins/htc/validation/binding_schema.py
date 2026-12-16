#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
HTC Binding Schema - TOML hardware binding definitions and registry.

Loads Zephyr-inspired `*.binding.toml` schemas from driver/platform directories,
resolves `include` inheritance, and indexes bindings by `compatible` and
optional `on-bus` qualifiers.

@copyright (c) 2024-2026, MacRsh

@license SPDX-License-Identifier: Apache-2.0
"""

from __future__ import annotations

from collections.abc import Iterator
from dataclasses import dataclass, field
from functools import lru_cache
import os
from pathlib import Path
import re
import stat
import tomllib
from typing import Any

from ..common import Diagnostics, ErrorCode

BINDING_FILE_SUFFIX = ".binding.toml"

BUILTIN_NODE_PROPERTIES: frozenset[str] = frozenset({
    "compatible",
    "status",
    "reg",
    "ranges",
    "dma-ranges",
    "model",
    "interrupt-parent",
    "interrupts",
    "interrupts-extended",
    "interrupt-names",
    "#address-cells",
    "#size-cells",
    "phandle",
    "linux,phandle",
    "device_type",
    "label",
})

SCALAR_ELEMENT_TYPES: frozenset[str] = frozenset({
    "int",
    "float",
    "string",
    "ident",
    "ref",
    "any",
})

VALID_PROPERTY_TYPES: frozenset[str] = frozenset({
    "bool",
    "int",
    "float",
    "string",
    "ident",
    "ref",
    "bytes",
    "int-array",
    "float-array",
    "string-array",
    "ident-array",
    "ref-array",
    "tuple",
    "tuple-array",
    "any",
})

_TOP_LEVEL_KEYS: frozenset[str] = frozenset({
    "name",
    "compatible",
    "description",
    "include",
    "bus",
    "on-bus",
    "allow-extra-properties",
    "one-of",
    "any-of",
    "properties",
    "pattern-properties",
    "child-binding",
})

_CHILD_BINDING_KEYS: frozenset[str] = frozenset({
    "description",
    "include",
    "bus",
    "allow-extra-properties",
    "one-of",
    "any-of",
    "properties",
    "pattern-properties",
    "child-binding",
})

_PROPERTY_KEYS: frozenset[str] = frozenset({
    "type",
    "required",
    "description",
    "enum",
    "min",
    "max",
    "length",
    "min-items",
    "max-items",
    "elements",
    "target-compatible",
    "target-bus",
    "requires",
    "conflicts",
    "range-when",
})

_ELEMENT_KEYS: frozenset[str] = frozenset({
    "type",
    "description",
    "enum",
    "min",
    "max",
    "target-compatible",
    "target-bus",
    "optional",
})


@lru_cache(maxsize=128)
def _parse_toml(raw_bytes: bytes) -> dict[str, Any]:
    """Share read-only TOML data by content, never registry state or diagnostics."""
    return tomllib.loads(raw_bytes.decode("utf-8"))


def _binding_files(root: Path, visited: set[Path]) -> Iterator[Path]:
    """Discover bindings in path order, resolving only roots and links."""
    if root.is_file():
        yield root.resolve()
        return
    if not root.is_dir():
        return

    pending = [root.resolve()]
    files: dict[Path, Path] = {}
    while pending:
        directory = pending.pop()
        if directory in visited:
            continue
        visited.add(directory)
        try:
            with os.scandir(directory) as scan:
                entries = list(scan)
        except OSError:
            # Match Path.rglob's handling of inaccessible directories.
            continue
        for entry in entries:
            try:
                if entry.is_dir(follow_symlinks=False):
                    child = Path(entry.path)
                    # Windows junctions can lead back to a visited directory.
                    if os.name == "nt":
                        attrs = entry.stat(follow_symlinks=False).st_file_attributes
                        if attrs & stat.FILE_ATTRIBUTE_REPARSE_POINT:
                            child = child.resolve()
                    pending.append(child)
                elif (os.path.normcase(entry.name).endswith(BINDING_FILE_SUFFIX)
                      and entry.is_file()):
                    path = Path(entry.path)
                    files[path] = path.resolve() if entry.is_symlink() else path
            except OSError:
                continue
    for path in sorted(files):
        yield files[path]


def _is_int(value: Any) -> bool:
    """Return True when value is a real int (excluding bool)."""
    return isinstance(value, int) and not isinstance(value, bool)


def _is_number(value: Any) -> bool:
    """Return True when value is an int or float (excluding bool)."""
    return isinstance(value, (int, float)) and not isinstance(value, bool)


@dataclass(frozen=True)
class ElementSchema:
    """Validation schema for one positional slot in a `tuple`/`tuple-array`."""

    types: tuple[str, ...]
    description: str | None = None
    enum: tuple[int | float | str, ...] | None = None
    min_value: int | float | None = None
    max_value: int | float | None = None
    target_compatible: tuple[str, ...] | None = None
    target_bus: tuple[str, ...] | None = None
    optional: bool = False


@dataclass(frozen=True)
class ConditionalRange:
    """Additional numeric bounds activated by a property on the same node."""

    property_name: str
    min_value: int | float | None = None
    max_value: int | float | None = None


@dataclass(frozen=True)
class PropertySchema:
    """Validation schema for one property (or pattern-property) entry."""

    types: tuple[str, ...] | None = None
    required: bool | None = None
    description: str | None = None
    enum: tuple[int | float | str, ...] | None = None
    min_value: int | float | None = None
    max_value: int | float | None = None
    length: int | None = None
    min_items: int | None = None
    max_items: int | None = None
    elements: tuple[ElementSchema, ...] | None = None
    target_compatible: tuple[str, ...] | None = None
    target_bus: tuple[str, ...] | None = None
    requires: tuple[str, ...] | None = None
    conflicts: tuple[str, ...] | None = None
    range_when: tuple[ConditionalRange, ...] | None = None

    def merge_over(self, base: "PropertySchema") -> "PropertySchema":
        """Overlay explicitly declared fields onto an inherited schema."""
        return PropertySchema(
            types=self.types if self.types is not None else base.types,
            required=(self.required if self.required is not None
                      else base.required),
            description=(self.description if self.description is not None
                         else base.description),
            enum=self.enum if self.enum is not None else base.enum,
            min_value=(self.min_value if self.min_value is not None
                       else base.min_value),
            max_value=(self.max_value if self.max_value is not None
                       else base.max_value),
            length=self.length if self.length is not None else base.length,
            min_items=(self.min_items if self.min_items is not None
                       else base.min_items),
            max_items=(self.max_items if self.max_items is not None
                       else base.max_items),
            elements=(self.elements if self.elements is not None
                      else base.elements),
            target_compatible=(self.target_compatible
                               if self.target_compatible is not None
                               else base.target_compatible),
            target_bus=(self.target_bus if self.target_bus is not None
                        else base.target_bus),
            requires=(self.requires if self.requires is not None
                      else base.requires),
            conflicts=(self.conflicts if self.conflicts is not None
                       else base.conflicts),
            range_when=(self.range_when if self.range_when is not None
                        else base.range_when),
        )


@dataclass(frozen=True)
class PatternPropertySchema:
    """Compiled regex paired with its property schema."""

    pattern_text: str
    pattern: re.Pattern[str]
    schema: PropertySchema


@dataclass(frozen=True)
class BindingSchema:
    """Parsed or resolved binding definition for one hardware node class."""

    source_path: Path
    name: str | None = None
    compatible: tuple[str, ...] = ()
    description: str | None = None
    include: tuple[str, ...] = ()
    bus: tuple[str, ...] = ()
    on_bus: tuple[str, ...] = ()
    allow_extra_properties: bool | None = None
    one_of: tuple[tuple[str, ...], ...] = ()
    any_of: tuple[tuple[str, ...], ...] = ()
    properties: dict[str, PropertySchema] = field(default_factory=dict)
    pattern_properties: dict[str, PatternPropertySchema] = field(
        default_factory=dict)
    child_binding: "str | BindingSchema | None" = None

    @property
    def display_name(self) -> str:
        """Return a readable identifier for diagnostics."""
        if self.compatible:
            compat = ", ".join(self.compatible)
            if self.on_bus:
                return f"{compat} (on-bus: {', '.join(self.on_bus)})"
            return compat
        if self.name:
            return self.name
        return self.source_path.name


class BindingRegistry:
    """Loads, resolves, and indexes `*.binding.toml` files."""

    def __init__(self, diagnostics: Diagnostics) -> None:
        self.diagnostics = diagnostics
        self._raw_bindings: list[BindingSchema] = []
        self._raw_by_name: dict[str, BindingSchema] = {}
        self._raw_by_path: dict[Path, BindingSchema] = {}
        self._raw_by_key: dict[tuple[str, str | None], BindingSchema] = {}
        self._resolved_cache: dict[int, BindingSchema] = {}
        self._by_key: dict[tuple[str, str | None], BindingSchema] = {}
        self._by_name: dict[str, BindingSchema] = {}
        self._on_bus_only_compat: dict[str, set[str]] = {}

    @property
    def binding_count(self) -> int:
        """Return the number of loaded binding files."""
        return len(self._raw_bindings)

    def load_directories(self, directories: tuple[Path, ...] | list[Path]) -> None:
        """Recursively discover and load all `*.binding.toml` files."""
        visited_dirs: set[Path] = set()
        seen_files: set[Path] = set()
        for directory in directories:
            for path in _binding_files(directory, visited_dirs):
                if path in seen_files:
                    continue
                seen_files.add(path)
                binding = self._load_file(path)
                if binding is not None:
                    self._register_raw(binding)

        if self.diagnostics.has_errors():
            return

        # Resolve all bindings (inheritance + post-merge validation)
        for binding in self._raw_bindings:
            resolved = self._resolve_binding(binding, stack=[])
            if resolved is None:
                continue
            if resolved.name:
                self._by_name[resolved.name] = resolved
            if resolved.compatible:
                if resolved.on_bus:
                    for compat in resolved.compatible:
                        for bus_name in resolved.on_bus:
                            self._by_key[(compat, bus_name)] = resolved
                        self._on_bus_only_compat.setdefault(
                            compat, set()).update(resolved.on_bus)
                else:
                    for compat in resolved.compatible:
                        self._by_key[(compat, None)] = resolved

        # Drop compatibles that also have a bus-agnostic fallback from on-bus-only
        for compat in list(self._on_bus_only_compat):
            if (compat, None) in self._by_key:
                del self._on_bus_only_compat[compat]

    def resolve_for_node(
        self,
        compatibles: list[str],
        parent_buses: tuple[str, ...],
    ) -> tuple[BindingSchema | None, str | None, tuple[str, ...]]:
        """Look up the best matching binding for a node.

        Returns ``(binding, matched_compat, required_buses)``. When no binding
        matches because the compatible only exists with an unsatisfied
        ``on-bus`` requirement, ``required_buses`` is non-empty.
        """
        # Prefer bus-specific binding when parent advertises matching bus(es)
        if parent_buses:
            for compat in compatibles:
                for bus_name in parent_buses:
                    found = self._by_key.get((compat, bus_name))
                    if found is not None:
                        return found, compat, ()

        # Fall back to bus-agnostic binding
        for compat in compatibles:
            found = self._by_key.get((compat, None))
            if found is not None:
                return found, compat, ()

        # Check whether the compatible exists only under specific parent buses
        for compat in compatibles:
            buses = self._on_bus_only_compat.get(compat)
            if buses:
                return None, compat, tuple(sorted(buses))

        return None, None, ()

    def resolve_named(self, name: str) -> BindingSchema | None:
        """Resolve a named or compatible-indexed binding (for child-binding)."""
        found = self._by_name.get(name)
        if found is not None:
            return found
        return self._by_key.get((name, None))

    def _register_raw(self, binding: BindingSchema) -> None:
        """Index one raw binding and detect duplicate keys."""
        self._raw_bindings.append(binding)
        self._raw_by_path[binding.source_path] = binding

        if binding.name is not None:
            existing = self._raw_by_name.get(binding.name)
            if existing is not None:
                self.diagnostics.error(
                    ErrorCode.BINDING_DUPLICATE,
                    f"duplicate binding name '{binding.name}' in "
                    f"'{binding.source_path}'",
                ).add_note(f"previously defined in '{existing.source_path}'")
            else:
                self._raw_by_name[binding.name] = binding

        keys: list[tuple[str, str | None]] = []
        if binding.on_bus:
            for compat in binding.compatible:
                for bus_name in binding.on_bus:
                    keys.append((compat, bus_name))
        else:
            for compat in binding.compatible:
                keys.append((compat, None))

        for key in keys:
            existing = self._raw_by_key.get(key)
            if existing is not None:
                compat, bus_name = key
                qual = f" (on-bus: '{bus_name}')" if bus_name else ""
                self.diagnostics.error(
                    ErrorCode.BINDING_DUPLICATE,
                    f"duplicate binding for compatible '{compat}'{qual} in "
                    f"'{binding.source_path}'",
                ).add_note(f"previously defined in '{existing.source_path}'")
            else:
                self._raw_by_key[key] = binding

    def _load_file(self, path: Path) -> BindingSchema | None:
        """Read and parse one `*.binding.toml` file."""
        try:
            raw_bytes = path.read_bytes()
        except OSError as exc:
            self.diagnostics.error(
                ErrorCode.BINDING_LOAD_ERROR,
                f"failed to read binding file '{path}'",
            ).add_note(str(exc))
            return None

        try:
            data = _parse_toml(raw_bytes)
        except (UnicodeDecodeError, tomllib.TOMLDecodeError) as exc:
            self.diagnostics.error(
                ErrorCode.BINDING_LOAD_ERROR,
                f"invalid TOML in binding file '{path}'",
            ).add_note(str(exc))
            return None

        return self._parse_binding_table(data, path, is_child=False)

    def _parse_binding_table(
        self,
        data: dict[str, Any],
        path: Path,
        *,
        is_child: bool,
        context: str = "",
    ) -> BindingSchema | None:
        """Validate and construct a raw `BindingSchema` from a TOML table."""
        prefix = f"binding '{path}'" + (f" ({context})" if context else "")
        allowed_keys = _CHILD_BINDING_KEYS if is_child else _TOP_LEVEL_KEYS
        unknown = sorted(set(data.keys()) - allowed_keys)
        if unknown:
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: unknown field(s): {', '.join(unknown)}",
            )
            return None

        name: str | None = None
        compatible: tuple[str, ...] = ()
        on_bus: tuple[str, ...] = ()
        if not is_child:
            name = self._parse_optional_str(data, "name", prefix)
            compatible = self._parse_str_or_list(data, "compatible", prefix)
            on_bus = self._parse_str_or_list(data, "on-bus", prefix)
            if not compatible and not name:
                self.diagnostics.error(
                    ErrorCode.BINDING_SCHEMA_ERROR,
                    f"{prefix}: binding must define 'compatible' or 'name'",
                )
                return None
            if on_bus and not compatible:
                self.diagnostics.error(
                    ErrorCode.BINDING_SCHEMA_ERROR,
                    f"{prefix}: 'on-bus' requires 'compatible'",
                )
                return None

        description = self._parse_optional_str(data, "description", prefix)
        include = self._parse_str_or_list(data, "include", prefix)
        bus = self._parse_str_or_list(data, "bus", prefix)

        allow_extra: bool | None = None
        if "allow-extra-properties" in data:
            val = data["allow-extra-properties"]
            if not isinstance(val, bool):
                self.diagnostics.error(
                    ErrorCode.BINDING_SCHEMA_ERROR,
                    f"{prefix}: 'allow-extra-properties' must be a boolean",
                )
                return None
            allow_extra = val

        one_of = self._parse_group_list(data, "one-of", prefix)
        any_of = self._parse_group_list(data, "any-of", prefix)

        properties = self._parse_properties_table(
            data.get("properties"), prefix, is_pattern=False)
        pattern_properties = self._parse_pattern_properties_table(
            data.get("pattern-properties"), prefix)

        child_binding: str | BindingSchema | None = None
        if "child-binding" in data:
            raw_child = data["child-binding"]
            if isinstance(raw_child, str) and raw_child.strip():
                child_binding = raw_child.strip()
            elif isinstance(raw_child, dict):
                child_ctx = (f"{context}.child-binding" if context
                             else "child-binding")
                child_binding = self._parse_binding_table(
                    raw_child, path, is_child=True, context=child_ctx)
            else:
                self.diagnostics.error(
                    ErrorCode.BINDING_SCHEMA_ERROR,
                    f"{prefix}: 'child-binding' must be a binding name "
                    "string or inline table",
                )
                return None

        if self.diagnostics.has_errors():
            return None

        return BindingSchema(
            source_path=path,
            name=name,
            compatible=compatible,
            description=description,
            include=include,
            bus=bus,
            on_bus=on_bus,
            allow_extra_properties=allow_extra,
            one_of=one_of,
            any_of=any_of,
            properties=properties,
            pattern_properties=pattern_properties,
            child_binding=child_binding,
        )

    def _parse_optional_str(self, data: dict[str, Any], key: str,
                            prefix: str) -> str | None:
        if key not in data:
            return None
        val = data[key]
        if not isinstance(val, str) or not val.strip():
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: '{key}' must be a non-empty string",
            )
            return None
        return val.strip()

    def _parse_str_or_list(self, data: dict[str, Any], key: str,
                           prefix: str) -> tuple[str, ...]:
        if key not in data:
            return ()
        val = data[key]
        if isinstance(val, str) and val.strip():
            return (val.strip(),)
        if isinstance(val, list) and val and all(
                isinstance(item, str) and item.strip() for item in val):
            return tuple(item.strip() for item in val)
        self.diagnostics.error(
            ErrorCode.BINDING_SCHEMA_ERROR,
            f"{prefix}: '{key}' must be a non-empty string or list of strings",
        )
        return ()

    def _parse_group_list(self, data: dict[str, Any], key: str,
                          prefix: str) -> tuple[tuple[str, ...], ...]:
        if key not in data:
            return ()
        val = data[key]
        if not isinstance(val, list) or not val:
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: '{key}' must be a non-empty list of property name "
                "lists",
            )
            return ()
        groups: list[tuple[str, ...]] = []
        # Accept flat ["a", "b"] as shorthand for [["a", "b"]]
        if all(isinstance(item, str) and item.strip() for item in val):
            if len(val) < 2:
                self.diagnostics.error(
                    ErrorCode.BINDING_SCHEMA_ERROR,
                    f"{prefix}: '{key}' group must contain at least 2 "
                    "property names",
                )
                return ()
            return (tuple(item.strip() for item in val),)

        for group in val:
            if (not isinstance(group, list) or len(group) < 2
                    or not all(isinstance(item, str) and item.strip()
                               for item in group)):
                self.diagnostics.error(
                    ErrorCode.BINDING_SCHEMA_ERROR,
                    f"{prefix}: each entry in '{key}' must be a list of at "
                    "least 2 property names",
                )
                return ()
            groups.append(tuple(item.strip() for item in group))
        return tuple(groups)

    def _parse_properties_table(
        self,
        raw_props: Any,
        prefix: str,
        *,
        is_pattern: bool,
    ) -> dict[str, PropertySchema]:
        if raw_props is None:
            return {}
        section = "pattern-properties" if is_pattern else "properties"
        if not isinstance(raw_props, dict):
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: '{section}' must be a table",
            )
            return {}
        result: dict[str, PropertySchema] = {}
        for prop_name, spec in raw_props.items():
            if not isinstance(spec, dict):
                self.diagnostics.error(
                    ErrorCode.BINDING_SCHEMA_ERROR,
                    f"{prefix}: {section}.'{prop_name}' must be a table",
                )
                continue
            parsed = self._parse_property_schema(
                spec, f"{prefix}: {section}.'{prop_name}'")
            if parsed is not None:
                result[prop_name] = parsed
        return result

    def _parse_pattern_properties_table(
        self,
        raw_patterns: Any,
        prefix: str,
    ) -> dict[str, PatternPropertySchema]:
        raw_schemas = self._parse_properties_table(
            raw_patterns, prefix, is_pattern=True)
        compiled: dict[str, PatternPropertySchema] = {}
        for pattern_text, schema in raw_schemas.items():
            try:
                regex = re.compile(pattern_text)
            except re.error as exc:
                self.diagnostics.error(
                    ErrorCode.BINDING_SCHEMA_ERROR,
                    f"{prefix}: invalid regex in pattern-properties "
                    f"'{pattern_text}': {exc}",
                )
                continue
            compiled[pattern_text] = PatternPropertySchema(
                pattern_text=pattern_text,
                pattern=regex,
                schema=schema,
            )
        return compiled

    def _parse_property_schema(
        self,
        spec: dict[str, Any],
        prefix: str,
    ) -> PropertySchema | None:
        unknown = sorted(set(spec.keys()) - _PROPERTY_KEYS)
        if unknown:
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: unknown property field(s): {', '.join(unknown)}",
            )
            return None

        types: tuple[str, ...] | None = None
        if "type" in spec:
            types = self._parse_type_field(
                spec["type"], VALID_PROPERTY_TYPES, prefix)

        required: bool | None = None
        if "required" in spec:
            if not isinstance(spec["required"], bool):
                self.diagnostics.error(
                    ErrorCode.BINDING_SCHEMA_ERROR,
                    f"{prefix}: 'required' must be a boolean",
                )
                return None
            required = spec["required"]

        description = self._parse_optional_str(spec, "description", prefix)
        enum = self._parse_enum_field(spec, prefix)
        min_val, max_val = self._parse_min_max(spec, prefix)
        length, min_items, max_items = self._parse_length_bounds(spec, prefix)

        elements: tuple[ElementSchema, ...] | None = None
        if "elements" in spec:
            elements = self._parse_elements(spec["elements"], prefix)

        target_compatible = (
            self._parse_str_or_list(spec, "target-compatible", prefix)
            if "target-compatible" in spec else None
        )
        target_bus = (
            self._parse_str_or_list(spec, "target-bus", prefix)
            if "target-bus" in spec else None
        )
        requires = (
            self._parse_str_or_list(spec, "requires", prefix)
            if "requires" in spec else None
        )
        conflicts = (
            self._parse_str_or_list(spec, "conflicts", prefix)
            if "conflicts" in spec else None
        )

        return PropertySchema(
            types=types,
            required=required,
            description=description,
            enum=enum,
            min_value=min_val,
            max_value=max_val,
            length=length,
            min_items=min_items,
            max_items=max_items,
            elements=elements,
            target_compatible=target_compatible,
            target_bus=target_bus,
            requires=requires,
            conflicts=conflicts,
            range_when=self._parse_conditional_ranges(spec, prefix),
        )

    def _parse_conditional_ranges(
        self,
        spec: dict[str, Any],
        prefix: str,
    ) -> tuple[ConditionalRange, ...] | None:
        """Parse property-dependent numeric range constraints."""
        if "range-when" not in spec:
            return None
        raw = spec["range-when"]
        if not isinstance(raw, dict) or not raw:
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: 'range-when' must be a non-empty table",
            )
            return None

        ranges: list[ConditionalRange] = []
        seen: set[str] = set()
        for name, bounds in raw.items():
            rule_prefix = f"{prefix}.range-when.'{name}'"
            normalized = name.replace("_", "-")
            if (not name.strip() or name != name.strip()
                    or normalized in seen):
                self.diagnostics.error(
                    ErrorCode.BINDING_SCHEMA_ERROR,
                    f"{rule_prefix}: invalid or duplicate trigger property",
                )
                continue
            seen.add(normalized)
            if (not isinstance(bounds, dict) or not bounds
                    or set(bounds) - {"min", "max"}):
                self.diagnostics.error(
                    ErrorCode.BINDING_SCHEMA_ERROR,
                    f"{rule_prefix}: expected a table with 'min' and/or 'max'",
                )
                continue
            min_val, max_val = self._parse_min_max(bounds, rule_prefix)
            ranges.append(ConditionalRange(name, min_val, max_val))
        return tuple(ranges)

    def _parse_type_field(
        self,
        raw: Any,
        allowed: frozenset[str],
        prefix: str,
    ) -> tuple[str, ...] | None:
        if isinstance(raw, str):
            items = [raw]
        elif isinstance(raw, list) and raw and all(
                isinstance(item, str) for item in raw):
            items = raw
        else:
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: 'type' must be a type string or non-empty list "
                "of type strings",
            )
            return None

        invalid = [item for item in items if item not in allowed]
        if invalid:
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: unsupported type(s): {', '.join(invalid)}",
            ).add_note(f"allowed types: {', '.join(sorted(allowed))}")
            return None
        return tuple(dict.fromkeys(items))

    def _parse_enum_field(
        self,
        spec: dict[str, Any],
        prefix: str,
    ) -> tuple[int | float | str, ...] | None:
        if "enum" not in spec:
            return None
        raw = spec["enum"]
        if (not isinstance(raw, list) or not raw
                or not all(isinstance(v, str) or _is_number(v) for v in raw)):
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: 'enum' must be a non-empty list of numbers or "
                "strings",
            )
            return None
        return tuple(raw)

    def _parse_min_max(
        self,
        spec: dict[str, Any],
        prefix: str,
    ) -> tuple[int | float | None, int | float | None]:
        min_val: int | float | None = None
        max_val: int | float | None = None
        if "min" in spec:
            if not _is_number(spec["min"]):
                self.diagnostics.error(
                    ErrorCode.BINDING_SCHEMA_ERROR,
                    f"{prefix}: 'min' must be a number",
                )
            else:
                min_val = spec["min"]
        if "max" in spec:
            if not _is_number(spec["max"]):
                self.diagnostics.error(
                    ErrorCode.BINDING_SCHEMA_ERROR,
                    f"{prefix}: 'max' must be a number",
                )
            else:
                max_val = spec["max"]
        if min_val is not None and max_val is not None and min_val > max_val:
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: 'min' ({min_val}) cannot exceed 'max' ({max_val})",
            )
        return min_val, max_val

    def _parse_length_bounds(
        self,
        spec: dict[str, Any],
        prefix: str,
    ) -> tuple[int | None, int | None, int | None]:
        length: int | None = None
        min_items: int | None = None
        max_items: int | None = None
        for key in ("length", "min-items", "max-items"):
            if key not in spec:
                continue
            val = spec[key]
            if not _is_int(val) or val < 0:
                self.diagnostics.error(
                    ErrorCode.BINDING_SCHEMA_ERROR,
                    f"{prefix}: '{key}' must be a non-negative integer",
                )
                continue
            if key == "length":
                length = val
            elif key == "min-items":
                min_items = val
            else:
                max_items = val

        if length is not None and (min_items is not None
                                   or max_items is not None):
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: 'length' cannot be combined with 'min-items' or "
                "'max-items'",
            )
        if (min_items is not None and max_items is not None
                and min_items > max_items):
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: 'min-items' ({min_items}) cannot exceed "
                f"'max-items' ({max_items})",
            )
        return length, min_items, max_items

    def _parse_elements(
        self,
        raw: Any,
        prefix: str,
    ) -> tuple[ElementSchema, ...] | None:
        if not isinstance(raw, list) or not raw:
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: 'elements' must be a non-empty list",
            )
            return None

        parsed: list[ElementSchema] = []
        seen_optional = False
        for index, item in enumerate(raw):
            elem_prefix = f"{prefix}.elements[{index}]"
            elem = self._parse_one_element(item, elem_prefix)
            if elem is None:
                continue
            if elem.optional:
                seen_optional = True
            elif seen_optional:
                self.diagnostics.error(
                    ErrorCode.BINDING_SCHEMA_ERROR,
                    f"{elem_prefix}: required tuple element cannot follow an "
                    "optional element",
                )
                continue
            parsed.append(elem)
        return tuple(parsed) if parsed else None

    def _parse_one_element(
        self,
        item: Any,
        prefix: str,
    ) -> ElementSchema | None:
        if isinstance(item, (str, list)):
            types = self._parse_type_field(item, SCALAR_ELEMENT_TYPES, prefix)
            if types is None:
                return None
            return ElementSchema(types=types)

        if not isinstance(item, dict):
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: tuple element must be a type string, list of "
                "types, or table",
            )
            return None

        unknown = sorted(set(item.keys()) - _ELEMENT_KEYS)
        if unknown:
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: unknown element field(s): {', '.join(unknown)}",
            )
            return None

        if "type" not in item:
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: tuple element table must define 'type'",
            )
            return None

        types = self._parse_type_field(
            item["type"], SCALAR_ELEMENT_TYPES, prefix)
        if types is None:
            return None

        optional = False
        if "optional" in item:
            if not isinstance(item["optional"], bool):
                self.diagnostics.error(
                    ErrorCode.BINDING_SCHEMA_ERROR,
                    f"{prefix}: 'optional' must be a boolean",
                )
                return None
            optional = item["optional"]

        description = self._parse_optional_str(item, "description", prefix)
        enum = self._parse_enum_field(item, prefix)
        min_val, max_val = self._parse_min_max(item, prefix)
        target_compatible = (
            self._parse_str_or_list(item, "target-compatible", prefix)
            if "target-compatible" in item else None
        )
        target_bus = (
            self._parse_str_or_list(item, "target-bus", prefix)
            if "target-bus" in item else None
        )

        if (target_compatible or target_bus) and "ref" not in types:
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: 'target-compatible'/'target-bus' requires type "
                "'ref'",
            )
            return None

        return ElementSchema(
            types=types,
            description=description,
            enum=enum,
            min_value=min_val,
            max_value=max_val,
            target_compatible=target_compatible,
            target_bus=target_bus,
            optional=optional,
        )

    def _find_include_target(self, target: str,
                             origin: Path) -> BindingSchema | None:
        """Resolve an `include` target by name, compatible, or file path."""
        if target in self._raw_by_name:
            return self._raw_by_name[target]
        if (target, None) in self._raw_by_key:
            return self._raw_by_key[(target, None)]

        # Relative file path from the including binding file's directory
        candidate = (origin.parent / target).resolve()
        if candidate in self._raw_by_path:
            return self._raw_by_path[candidate]
        if not target.endswith(BINDING_FILE_SUFFIX):
            candidate_suffix = (
                origin.parent / f"{target}{BINDING_FILE_SUFFIX}").resolve()
            if candidate_suffix in self._raw_by_path:
                return self._raw_by_path[candidate_suffix]

        # Match by filename across loaded bindings
        matches = [
            binding for binding in self._raw_bindings
            if binding.source_path.name == target
        ]
        if len(matches) == 1:
            return matches[0]
        return None

    def _resolve_binding(
        self,
        binding: BindingSchema,
        stack: list[BindingSchema],
    ) -> BindingSchema | None:
        """Resolve includes and validate post-merge schema invariants."""
        cache_key = id(binding)
        cached = self._resolved_cache.get(cache_key)
        if cached is not None:
            return cached

        if any(item is binding for item in stack):
            cycle = " -> ".join(
                item.display_name for item in [*stack, binding])
            self.diagnostics.error(
                ErrorCode.BINDING_INCLUDE_ERROR,
                f"circular binding include detected: {cycle}",
            )
            return None

        next_stack = [*stack, binding]
        merged_props: dict[str, PropertySchema] = {}
        merged_patterns: dict[str, PatternPropertySchema] = {}
        merged_buses: list[str] = []
        merged_one_of: list[tuple[str, ...]] = []
        merged_any_of: list[tuple[str, ...]] = []
        merged_allow_extra: bool | None = None
        merged_child: str | BindingSchema | None = None

        for inc_name in binding.include:
            target = self._find_include_target(inc_name, binding.source_path)
            if target is None:
                self.diagnostics.error(
                    ErrorCode.BINDING_INCLUDE_ERROR,
                    f"binding '{binding.source_path}': included binding "
                    f"'{inc_name}' not found",
                )
                return None
            resolved_inc = self._resolve_binding(target, next_stack)
            if resolved_inc is None:
                return None
            self._merge_into(
                resolved_inc,
                merged_props,
                merged_patterns,
                merged_buses,
                merged_one_of,
                merged_any_of,
            )
            if resolved_inc.allow_extra_properties is not None:
                merged_allow_extra = resolved_inc.allow_extra_properties
            if resolved_inc.child_binding is not None:
                merged_child = resolved_inc.child_binding

        self._merge_into(
            binding,
            merged_props,
            merged_patterns,
            merged_buses,
            merged_one_of,
            merged_any_of,
        )
        if binding.allow_extra_properties is not None:
            merged_allow_extra = binding.allow_extra_properties

        if isinstance(binding.child_binding, BindingSchema):
            resolved_child = self._resolve_binding(
                binding.child_binding, next_stack)
            if resolved_child is None:
                return None
            merged_child = resolved_child
        elif isinstance(binding.child_binding, str):
            merged_child = binding.child_binding

        resolved = BindingSchema(
            source_path=binding.source_path,
            name=binding.name,
            compatible=binding.compatible,
            description=binding.description,
            include=binding.include,
            bus=tuple(dict.fromkeys(merged_buses)),
            on_bus=binding.on_bus,
            allow_extra_properties=merged_allow_extra,
            one_of=tuple(dict.fromkeys(merged_one_of)),
            any_of=tuple(dict.fromkeys(merged_any_of)),
            properties=merged_props,
            pattern_properties=merged_patterns,
            child_binding=merged_child,
        )

        self._validate_resolved_binding(resolved)
        self._resolved_cache[cache_key] = resolved
        return resolved

    @staticmethod
    def _merge_into(
        source: BindingSchema,
        props: dict[str, PropertySchema],
        patterns: dict[str, PatternPropertySchema],
        buses: list[str],
        one_of: list[tuple[str, ...]],
        any_of: list[tuple[str, ...]],
    ) -> None:
        """Merge one binding layer into accumulated collections."""
        buses.extend(source.bus)
        one_of.extend(source.one_of)
        any_of.extend(source.any_of)
        for prop_name, schema in source.properties.items():
            if prop_name in props:
                props[prop_name] = schema.merge_over(props[prop_name])
            else:
                props[prop_name] = schema
        for pat_key, pat_schema in source.pattern_properties.items():
            if pat_key in patterns:
                merged = pat_schema.schema.merge_over(patterns[pat_key].schema)
                patterns[pat_key] = PatternPropertySchema(
                    pattern_text=pat_key,
                    pattern=pat_schema.pattern,
                    schema=merged,
                )
            else:
                patterns[pat_key] = pat_schema

    def _validate_resolved_binding(self, binding: BindingSchema) -> None:
        """Validate schema invariants after inheritance has been merged."""
        prefix = f"binding '{binding.source_path}'"
        declared = {name.replace("_", "-") for name in binding.properties}
        schemas = [
            (f"{prefix}: properties.'{name}'", schema)
            for name, schema in binding.properties.items()
        ] + [
            (f"{prefix}: pattern-properties.'{name}'", pattern.schema)
            for name, pattern in binding.pattern_properties.items()
        ]
        for prop_prefix, schema in schemas:
            self._validate_resolved_property(schema, prop_prefix)
            for rule in schema.range_when or ():
                if rule.property_name.replace("_", "-") not in declared:
                    self.diagnostics.error(
                        ErrorCode.BINDING_SCHEMA_ERROR,
                        f"{prop_prefix}: 'range-when' references undeclared "
                        f"property '{rule.property_name}'",
                    )

    def _validate_resolved_property(
        self,
        schema: PropertySchema,
        prefix: str,
    ) -> None:
        if not schema.types:
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: missing required 'type' field",
            )
            return

        if (schema.range_when is not None
                and not set(schema.types) <= {"int", "float"}):
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: 'range-when' requires numeric scalar types",
            )

        if (("tuple" in schema.types or "tuple-array" in schema.types)
                and not schema.elements):
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: 'tuple'/'tuple-array' requires non-empty "
                "'elements'",
            )

        if schema.elements is not None and not (
                "tuple" in schema.types or "tuple-array" in schema.types):
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: 'elements' is only valid for 'tuple' or "
                "'tuple-array'",
            )

        if (schema.target_compatible or schema.target_bus) and not (
                "ref" in schema.types or "ref-array" in schema.types):
            self.diagnostics.error(
                ErrorCode.BINDING_SCHEMA_ERROR,
                f"{prefix}: 'target-compatible'/'target-bus' is only valid "
                "for 'ref' or 'ref-array' (for tuples, set it on element "
                "entries)",
            )
